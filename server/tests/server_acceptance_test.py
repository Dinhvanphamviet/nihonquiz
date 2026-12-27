"""Server-only V1 acceptance: safe lifecycle logs, rollback and public exam payloads."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack, closing
import json
import ssl
from pathlib import Path
import sqlite3
import sys
import time
import unittest

from network_fixture import BINARY, HELLO, PASSWORD, local_tls_server, make_frame, receive_frame, seed_room_stock


class ServerAcceptanceTests(unittest.TestCase):
    def setUp(self):
        fixture = local_tls_server(BINARY, max_clients=4)
        self.server = fixture.__enter__()
        self.addCleanup(fixture.__exit__, None, None, None)
        self.serial = 0
        self.events = []

    def sql(self, statement, parameters=()):
        with closing(sqlite3.connect(self.server.database)) as db, db:
            db.execute('PRAGMA foreign_keys=ON')
            return db.execute(statement, parameters).fetchall()

    def request(self, peer, action, payload=None, failure=None):
        self.serial += 1
        request_id = f'acceptance-{self.serial}'
        peer.sendall(make_frame(request_id, action, payload))
        reply = receive_frame(peer)
        while reply.get('type') == 'event':
            self.events.append(reply)
            reply = receive_frame(peer)
        self.assertEqual((reply['type'], reply['action'], reply['request_id']), ('response', action, request_id))
        self.assertEqual(reply['ok'], failure is None, reply)
        if failure:
            self.assertEqual(reply['error']['code'], failure)
        return reply

    def account(self, peer, name):
        self.request(peer, 'HELLO', HELLO)
        self.request(peer, 'REGISTER', {'username': name, 'password': PASSWORD, 'display_name': name})
        return self.request(peer, 'LOGIN', {'username': name, 'password': PASSWORD})['payload']

    def room(self, peer):
        topic, group = seed_room_stock(self.server.database, 'Server acceptance')
        self.sql('UPDATE bank_question_details SET transcript=? WHERE id=?', ('PRIVATE-TRANSCRIPT-CANARY', group))
        config = {'exam_format': 'custom', 'selection_mode': 'total', 'topic_id': topic, 'jlpt_level': None,
                  'duration_seconds': 120, 'difficulty_quotas': {'1': 1, '2': 0, '3': 0, '4': 0, '5': 0}}
        room = self.request(peer, 'CREATE_ROOM', {'config': config})['payload']['room']
        return {'exam_id': room['exam_id']}

    def records(self):
        return [json.loads(line) for line in self.server.log.read_text().splitlines()]

    def test_auth_logs_only_fixed_metadata(self):
        with self.server.connect() as old, self.server.connect() as current:
            account = self.account(old, 'acceptance-auth')
            token = account['session']['resume_token']
            self.request(current, 'HELLO', HELLO)
            self.request(current, 'RESUME_SESSION', {'resume_token': token})
            self.request(current, 'LOGOUT')
            self.request(current, 'LOGIN', {'username': 'acceptance-auth', 'password': 'BAD-PASSWORD-CANARY'},
                         failure='INVALID_CREDENTIALS')
            self.request(current, 'RESUME_SESSION', {'resume_token': token}, failure='INVALID_SESSION')
            self.request(current, 'UNKNOWN_RAW_ACTION_CANARY', failure='UNKNOWN_ACTION')
            self.request(current, 'PING')
            # A replacement event closes the old socket only after its queued reply.
            event = receive_frame(old)
            self.assertEqual((event['type'], event['event']), ('event', 'SESSION_ENDED'))
            with old.unwrap():
                pass
            self.request(current, 'PING')
        records = self.records()
        messages = {record['message'] for record in records}
        self.assertTrue({'session_login', 'session_resume', 'session_logout', 'session_replaced'} <= messages)
        login = next(record for record in records if record['message'] == 'session_login')
        self.assertEqual(login['user_id'], account['user']['id'])
        self.assertIn('connection_id', login)
        self.assertIn('request_id', login)
        password_hash, = self.sql('SELECT password_hash FROM users WHERE id=?', (account['user']['id'],))[0]
        raw = self.server.log.read_text()
        for secret in (PASSWORD, 'BAD-PASSWORD-CANARY', token, password_hash, 'UNKNOWN_RAW_ACTION_CANARY'):
            self.assertNotIn(secret, raw)
        allowed = {'timestamp', 'level', 'kind', 'connection_id', 'connection_generation',
                   'request_id', 'action', 'user_id', 'exam_id', 'message'}
        for record in records:
            self.assertLessEqual(set(record), allowed)

    def test_committed_results_logged_once_and_public_payload_is_clean(self):
        with self.server.connect() as owner:
            account = self.account(owner, 'acceptance-exam')
            exam = self.room(owner)
            self.request(owner, 'START_ROOM', exam)
            section = self.request(owner, 'GET_EXAM_SECTION', {**exam, 'section_position': 1})
            public = json.dumps(section)
            for field in ('correct_option_position', 'transcript', 'storage_key', 'password_hash', 'resume_token'):
                self.assertNotIn(field, public)
            self.assertNotIn('PRIVATE-TRANSCRIPT-CANARY', public)
            self.request(owner, 'UPDATE_ANSWER', {**exam, 'position': 1, 'selected_option_position': 1})
            first = self.request(owner, 'SUBMIT_EXAM', exam)['payload']['result']
            self.assertEqual(first['correct_count'], 1)
            self.assertEqual(self.request(owner, 'SUBMIT_EXAM', exam)['payload']['result'], first)
            self.request(owner, 'CLOSE_ROOM', exam)
            self.request(owner, 'CLOSE_ROOM', exam)
            self.request(owner, 'PING')
        records = self.records()
        for message in ('exam_started', 'attempt_submitted', 'exam_closed'):
            matches = [record for record in records if record['message'] == message]
            self.assertEqual(len(matches), 1, message)
            self.assertEqual(matches[0]['exam_id'], exam['exam_id'])
        submitted = next(record for record in records if record['message'] == 'attempt_submitted')
        self.assertEqual(submitted['user_id'], account['user']['id'])
        self.assertNotIn('PRIVATE-TRANSCRIPT-CANARY', self.server.log.read_text())

    def test_failed_database_write_logs_static_error_without_success_event(self):
        with self.server.connect() as owner:
            self.account(owner, 'acceptance-rollback')
            exam = self.room(owner)
            self.request(owner, 'START_ROOM', exam)
            self.sql("CREATE TRIGGER fail_answer BEFORE INSERT ON answers BEGIN "
                     "SELECT RAISE(ABORT,'PRIVATE-SQL-ERROR-CANARY'); END")
            self.request(owner, 'UPDATE_ANSWER', {**exam, 'position': 1, 'selected_option_position': 1},
                         failure='INTERNAL_ERROR')
            self.assertEqual(self.sql('SELECT answers_revision FROM attempts WHERE exam_id=?', (exam['exam_id'],)), [(0,)])
            self.assertEqual(self.sql('SELECT count(*) FROM answers WHERE exam_id=?', (exam['exam_id'],)), [(0,)])
            self.request(owner, 'PING')
            raw = self.server.log.read_text()
            self.assertNotIn('PRIVATE-SQL-ERROR-CANARY', raw)
            self.assertIn('exam_transaction_failed', raw)
            self.assertFalse(any(event['event'] == 'ATTEMPT_UPDATED' for event in self.events))
            self.assertNotIn('attempt_submitted', raw)
            self.sql('DROP TRIGGER fail_answer')
            self.request(owner, 'UPDATE_ANSWER', {**exam, 'position': 1, 'selected_option_position': 1})
            self.assertEqual(self.sql('SELECT answers_revision FROM attempts WHERE exam_id=?', (exam['exam_id'],)), [(1,)])

    def test_failed_commit_rolls_back_and_logs_no_submission(self):
        with self.server.connect() as owner:
            self.account(owner, 'acceptance-commit')
            exam = self.room(owner)
            self.request(owner, 'START_ROOM', exam)
            self.sql('CREATE TABLE deferred_failure(user_id INTEGER REFERENCES users(id) DEFERRABLE INITIALLY DEFERRED)')
            self.sql('CREATE TRIGGER fail_commit AFTER INSERT ON answers BEGIN '
                     'INSERT INTO deferred_failure VALUES(-1); END')
            self.request(owner, 'UPDATE_ANSWER', {**exam, 'position': 1, 'selected_option_position': 1},
                         failure='INTERNAL_ERROR')
            self.request(owner, 'PING')
            self.assertEqual(self.sql('SELECT answers_revision FROM attempts WHERE exam_id=?', (exam['exam_id'],)), [(0,)])
            self.assertEqual(self.sql('SELECT count(*) FROM answers'), [(0,)])
            self.assertEqual(self.sql('SELECT count(*) FROM deferred_failure'), [(0,)])
            self.assertFalse(any(event['event'] == 'ATTEMPT_UPDATED' for event in self.events))
            self.assertIn('database_commit_failed', self.server.log.read_text())
            self.sql('DROP TRIGGER fail_commit')
            self.request(owner, 'UPDATE_ANSWER', {**exam, 'position': 1, 'selected_option_position': 1})

    def test_coalesced_business_requests_keep_fifo_order(self):
        with self.server.connect() as peer:
            requests = [('fifo-hello', 'HELLO', HELLO),
                        ('fifo-register', 'REGISTER', {'username': 'acceptance-fifo', 'password': PASSWORD,
                                                       'display_name': 'FIFO'}),
                        ('fifo-login', 'LOGIN', {'username': 'acceptance-fifo', 'password': PASSWORD}),
                        ('fifo-profile', 'GET_PROFILE', {}), ('fifo-ping', 'PING', {})]
            peer.sendall(b''.join(make_frame(*item) for item in requests))
            for request_id, action, _ in requests:
                reply = receive_frame(peer)
                self.assertEqual((reply['type'], reply['request_id'], reply['action'], reply['ok']),
                                 ('response', request_id, action, True))

    def test_other_client_ping_is_dispatched_before_queued_logins(self):
        with ExitStack() as sockets:
            observer = sockets.enter_context(self.server.connect())
            self.account(observer, 'acceptance-probe')
            workers = []
            for index in range(3):
                peer = sockets.enter_context(self.server.connect())
                name = f'acceptance-worker-{index}'
                self.account(peer, name)
                self.request(peer, 'LOGOUT')
                workers.append((peer, name))
            with self.server.paused_in_select():
                for index, (peer, name) in enumerate(workers):
                    peer.sendall(make_frame(f'queued-login-{index}', 'LOGIN', {'username': name, 'password': PASSWORD}))
                observer.sendall(make_frame('fast-probe', 'PING'))
            reply = receive_frame(observer)
            self.assertEqual((reply['request_id'], reply['ok']), ('fast-probe', True))
            for index, (peer, _) in enumerate(workers):
                reply = receive_frame(peer)
                self.assertEqual((reply['request_id'], reply['ok']), (f'queued-login-{index}', True))
            ids = [row.get('request_id') for row in self.records() if row['kind'] == 'request']
            for index in range(3):
                self.assertLess(ids.index('fast-probe'), ids.index(f'queued-login-{index}'))

    def test_partial_frame_deadline_survives_earlier_deferred_request(self):
        with self.server.connect() as peer:
            self.account(peer, 'acceptance-partial')
            started = time.monotonic()
            peer.sendall(make_frame('queued-profile', 'GET_PROFILE') + make_frame('unfinished', 'PING')[:1])
            reply = receive_frame(peer)
            self.assertEqual((reply['request_id'], reply['ok']), ('queued-profile', True))
            peer.settimeout(18)
            self.assertEqual(peer.recv(1), b'')
            elapsed = time.monotonic() - started
            self.assertGreaterEqual(elapsed, 14)
            self.assertLess(elapsed, 19)

    def test_inbound_backlog_is_bounded_and_other_client_survives(self):
        with self.server.connect() as peer, self.server.connect() as observer:
            self.account(peer, 'acceptance-backlog')
            self.request(observer, 'HELLO', HELLO)
            peer.settimeout(20)
            frames = b''.join(make_frame(f'backlog-{index}', 'GET_PROFILE') for index in range(70000))
            def flood():
                try:
                    peer.sendall(frames)
                    while peer.recv(65536):
                        pass
                except (BrokenPipeError, ConnectionResetError, ssl.SSLEOFError):
                    pass
            with ThreadPoolExecutor(max_workers=1) as pool:
                task = pool.submit(flood)
                self.request(observer, 'PING')
                task.result(timeout=20)
            self.request(observer, 'PING')
            self.assertIn('connection_queue_full', self.server.log.read_text())
            with self.server.connect() as replacement:
                self.request(replacement, 'HELLO', HELLO)
                self.request(replacement, 'PING')

    def test_disconnect_drops_pending_fifo_and_releases_slot(self):
        with self.server.connect() as observer:
            self.request(observer, 'HELLO', HELLO)
            for index in range(8):
                with self.server.connect() as peer:
                    self.account(peer, f'acceptance-drop-{index}')
                    peer.sendall(b''.join(make_frame(f'drop-{number}', 'GET_PROFILE') for number in range(50)))
                # Two turns allow the complete batch and EOF to be observed.
                self.request(observer, 'PING')
                self.request(observer, 'PING')
            with self.server.connect() as replacement:
                self.request(replacement, 'HELLO', HELLO)
                self.request(replacement, 'PING')

    def test_timeout_lifecycle_log_matches_database(self):
        _, group = seed_room_stock(self.server.database, 'Timeout logging')
        with self.server.connect() as owner:
            user = self.account(owner, 'acceptance-timeout')['user']
            with self.server.paused_in_select():
                with closing(sqlite3.connect(self.server.database)) as db, db:
                    db.execute('PRAGMA foreign_keys=ON')
                    exam = db.execute("INSERT INTO exams(mode,room_code,owner_id,easy_count,duration_seconds,created_at) "
                                      "VALUES('room','LOG-DUE',?,1,1,unixepoch()-2)", (user['id'],)).lastrowid
                    db.execute("INSERT INTO exam_sections VALUES(?,1,'custom',1)", (exam,))
                    db.execute('INSERT INTO exam_snapshots SELECT ?,1,1,entry_id,payload_json FROM exam_snapshot_source '
                               'WHERE entry_id=?', (exam, group))
                    db.execute('UPDATE exams SET started_at=unixepoch()-1 WHERE id=?', (exam,))
                owner.sendall(make_frame('trigger-tick', 'PING'))
            self.assertEqual(receive_frame(owner)['request_id'], 'trigger-tick')
            self.assertEqual(receive_frame(owner)['event'], 'ATTEMPT_SUBMITTED')
            self.assertEqual(receive_frame(owner)['event'], 'EXAM_CLOSED')
            self.assertEqual(receive_frame(owner)['event'], 'ROOM_LIST_UPDATED')
            self.request(owner, 'PING')
            self.assertIsNotNone(self.sql('SELECT closed_at FROM exams WHERE id=?', (exam,))[0][0])
        for name in ('attempt_timeout', 'exam_deadline'):
            matches = [record for record in self.records() if record['message'] == name]
            self.assertEqual(len(matches), 1)
            self.assertEqual(matches[0]['exam_id'], exam)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--server', type=Path, default=BINARY)
    args = parser.parse_args()
    BINARY = args.server.resolve()
    unittest.main(argv=[sys.argv[0]], verbosity=2)
