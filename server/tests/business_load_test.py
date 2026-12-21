"""50 verified TLS clients: simultaneous plans/submits, mixed LOGIN and deadline maintenance."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack, closing
from functools import partial
import json
from math import ceil
from pathlib import Path
import platform
import sqlite3
from statistics import median
from threading import Barrier
from time import perf_counter

from network_fixture import BINARY, HELLO, PASSWORD, local_tls_server, receive_frame, seed_room_stock
from tls_load_test import TIMEOUT_SECONDS, ProtocolError, measure, register_accounts, report, request


class Client:
    def __init__(self, peer, user=None):
        self.peer, self.user = peer, user
        self.closed = {}

    def event(self, event):
        if event['event'] == 'EXAM_CLOSED':
            exam = event['payload']['exam_id']
            if exam in self.closed:
                raise ProtocolError('Duplicate EXAM_CLOSED')
            self.closed[exam] = (event['payload'], perf_counter())
        if event['event'] == 'ATTEMPT_SUBMITTED' and self.user is not None:
            if event['payload']['result']['user_id'] != self.user['id']:
                raise ProtocolError('Private result sent to another account')

    def request(self, action, request_id, payload=None, on_sent=None):
        return request(self.peer, action, request_id, payload, on_event=self.event, on_sent=on_sent)


def check(condition, message):
    if not condition:
        raise ProtocolError(message)


def stock(database, count):
    topic, group = seed_room_stock(database, 'T16 business load')
    with closing(sqlite3.connect(database)) as db, db:
        db.execute('PRAGMA foreign_keys=ON')
        for _ in range(count - 1):
            other = db.execute('INSERT INTO question_groups DEFAULT VALUES').lastrowid
            question = db.execute('INSERT INTO questions(group_id,position,topic_id,difficulty,prompt_json,correct_option_position) '
                                  'SELECT ?,position,topic_id,difficulty,prompt_json,correct_option_position '
                                  'FROM questions WHERE group_id=?', (other, group)).lastrowid
            db.execute('INSERT INTO question_options(question_id,position,content_json) SELECT ?,position,content_json FROM question_options '
                       'WHERE question_id=(SELECT id FROM questions WHERE group_id=?)', (question, group))
    return topic, group


def config(topic, count):
    return {'exam_format': 'custom', 'selection_mode': 'total', 'topic_id': topic,
            'jlpt_level': None, 'duration_seconds': 300,
            'difficulty_quotas': {'1': count, '2': 0, '3': 0, '4': 0, '5': 0}}


def record(label, samples, rows):
    check(report(label, samples), f'{label} failed')
    times = sorted(sample.milliseconds for sample in samples)
    rows.append({'operation': label, 'samples': len(times), 'errors': 0, 'p50_ms': median(times),
                 'p95_ms': times[ceil(len(times) * .95) - 1], 'max_ms': max(times)})
    return [sample.value for sample in samples]


def burst(server, pool, jobs, observer, label, rows, round_index, seed=None):
    sent = Barrier(len(jobs) + 2, timeout=TIMEOUT_SECONDS)
    def run(client, action, payload, index):
        return measure(partial(client.request, action, f'{label}-{round_index}-{index}', payload,
                               on_sent=sent.wait))
    with server.paused_in_select():
        sentinel = seed() if seed else None
        futures = [pool.submit(run, client, action, payload, index)
                   for index, (client, action, payload) in enumerate(jobs)]
        def observe():
            sample = run(observer, 'PING', {}, 'probe')
            # Keep consuming the observer socket during the jobs, rather than
            # mistaking a late client-side drain for server event latency.
            if not sample.error and sentinel:
                while sentinel[0] not in observer.closed:
                    observer.event(receive_frame(observer.peer))
            return sample
        probe = pool.submit(observe)
        sent.wait()
        resumed = perf_counter()
    results = [future.result() for future in futures]
    values = record(label, results, rows)
    record(f'PING during {label}', [probe.result()], rows)
    # Drain the observer through a response so deadline events queued after PING are observed too.
    observer.request('PING', f'{label}-{round_index}-drain')
    if sentinel:
        exam_id, deadline, user = sentinel
        while exam_id not in observer.closed:
            observer.event(receive_frame(observer.peer))
        with closing(sqlite3.connect(server.database)) as db:
            row = db.execute('SELECT e.closed_at,a.submitted_at,a.submit_reason FROM exams e '
                             'JOIN attempts a ON a.exam_id=e.id WHERE e.id=? AND a.user_id=?',
                             (exam_id, user)).fetchone()
        check(row[0] is not None and row[1:] == (deadline, 'timeout'), 'Deadline was not finalized correctly')
        check(exam_id in observer.closed, 'Observer did not receive deadline event')
        event, received = observer.closed[exam_id]
        check(event['closed_at'] == row[0] and event['reason'] == 'timeout', 'Deadline event differs from DB')
        rows.append({'operation': 'deadline during mixed load', 'late_seconds': row[0] - deadline,
                     'event_after_resume_ms': (received - resumed) * 1000})
        print(f'Deadline: DB late {row[0] - deadline}s | event after resume {(received-resumed)*1000:.2f} ms')
        check(row[0] - deadline <= 3, 'Deadline maintenance delayed more than 3 seconds')
    return values


def seed_deadline(server, user, group, round_index):
    with closing(sqlite3.connect(server.database)) as db, db:
        db.execute('PRAGMA foreign_keys=ON')
        exam = db.execute("INSERT INTO exams(mode,room_code,owner_id,easy_count,duration_seconds,created_at) "
                          "VALUES('room',?, ?,1,1,unixepoch()-2)", (f'LOAD-{round_index}', user)).lastrowid
        db.execute("INSERT INTO exam_sections VALUES(?,1,'custom',1)", (exam,))
        db.execute('INSERT INTO exam_groups SELECT ?,1,1,group_id,payload_json FROM bank_group_payloads WHERE group_id=?',
                   (exam, group))
        db.execute('UPDATE exams SET started_at=unixepoch()-1 WHERE id=?', (exam,))
        deadline = db.execute('SELECT deadline_at FROM exams WHERE id=?', (exam,)).fetchone()[0]
    return exam, deadline, user


def run(server, rounds, questions):
    rows = []
    topic, group = stock(server.database, questions)
    names = [f'business-{index:02}' for index in range(50)]
    register_accounts(server, names)
    with ExitStack() as sockets, ThreadPoolExecutor(max_workers=50) as pool:
        def connect(name, login=True):
            peer = sockets.enter_context(server.connect(timeout=TIMEOUT_SECONDS))
            client = Client(peer)
            client.request('HELLO', 'hello', HELLO)
            if login:
                client.user = client.request('LOGIN', 'login', {'username': name, 'password': PASSWORD})['user']
            return client
        clients = [connect(name) for name in names]
        observer, owners = clients[0], clients[1:]
        for cycle in range(rounds):
            print(f'Business round {cycle+1}/{rounds}: 50 clients, {questions} questions/room', flush=True)
            exams = []
            for index, owner in enumerate(owners):
                room = owner.request('CREATE_ROOM', f'create-{cycle}-{index}', {'config': config(topic, questions)})['room']
                exams.append({'exam_id': room['exam_id']})
            started = burst(server, pool, [(client, 'START_ROOM', exam) for client, exam in zip(owners, exams)],
                            observer, 'START_ROOM', rows, cycle)
            check(all(item['exam']['question_count'] == questions and item['exam']['status'] == 'running' for item in started),
                  'Started plans have wrong sizes or states')
            answers = burst(server, pool, [(client, 'UPDATE_ANSWER', {**exam, 'position': 1, 'selected_option_position': 1})
                                          for client, exam in zip(owners, exams)], observer, 'UPDATE_ANSWER', rows, cycle)
            check(all(answer['answers_revision'] == 1 for answer in answers), 'Wrong answer revisions')
            results = burst(server, pool, [(client, 'SUBMIT_EXAM', exam) for client, exam in zip(owners, exams)],
                            observer, 'SUBMIT_EXAM', rows, cycle)
            check(all(item['result']['correct_count'] == 1 and item['result']['question_count'] == questions
                      and item['result']['submit_reason'] == 'manual' for item in results), 'Wrong submitted results')
            for client in clients:
                client.request('PING', f'flush-{cycle}')
            # 24 room jobs + 25 genuine LOGINs + one observer = 50 connections.
            for client in owners[24:]:
                with client.peer.unwrap():
                    pass
            fresh = [connect(name, login=False) for name in names[25:]]
            mixed = []
            for index, owner in enumerate(owners[:24]):
                room = owner.request('CREATE_ROOM', f'mixed-create-{cycle}-{index}', {'config': config(topic, questions)})['room']
                exam = {'exam_id': room['exam_id']}
                if index < 12:
                    owner.request('START_ROOM', f'mixed-prestart-{cycle}-{index}', exam)
                    owner.request('UPDATE_ANSWER', f'mixed-answer-{cycle}-{index}',
                                  {**exam, 'position': 1, 'selected_option_position': 1})
                mixed.append((owner, 'SUBMIT_EXAM' if index < 12 else 'START_ROOM', exam))
            mixed += [(client, 'LOGIN', {'username': name, 'password': PASSWORD}) for client, name in zip(fresh, names[25:])]
            mixed_results = burst(server, pool, mixed, observer, 'MIXED', rows, cycle,
                                  seed=partial(seed_deadline, server, observer.user['id'], group, cycle))
            for index, result in enumerate(mixed_results[:24]):
                check(result['result']['correct_count'] == 1 if index < 12 else result['exam']['question_count'] == questions,
                      'Mixed room result is incorrect')
            for client, result, name in zip(fresh, mixed_results[24:], names[25:]):
                check(result['user']['username'] == name, 'Mixed LOGIN returned wrong user')
                client.user = result['user']
            owners = owners[:24] + fresh
            clients = [observer] + owners
            for client in clients:
                client.request('PING', f'mixed-flush-{cycle}')
            # Close the 12 newly started rooms before the next independent round.
            for index, (client, _, exam) in enumerate(mixed[12:24]):
                client.request('CLOSE_ROOM', f'mixed-close-{cycle}-{index}', exam)
        return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--server', type=Path, default=BINARY)
    parser.add_argument('--rounds', type=int, default=3)
    parser.add_argument('--questions', type=int, default=60)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    if not 1 <= args.rounds <= 10 or not 1 <= args.questions <= 1000:
        parser.error('rounds must be 1..10 and questions 1..1000')
    try:
        with local_tls_server(args.server.resolve(), max_clients=50) as server:
            rows = run(server, args.rounds, args.questions)
    except (ProtocolError, OSError, ValueError) as error:
        parser.exit(1, f'Business load failed: {error}\n')
    output = {'platform': platform.platform(), 'clients': 50, 'rounds': args.rounds,
              'questions_per_room': args.questions, 'measurements': rows}
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(json.dumps(output, indent=2) + '\n')


if __name__ == '__main__':
    main()
