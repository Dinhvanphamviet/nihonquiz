"""Measure a full 50-client room against the local TLS server."""

import argparse
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack
from functools import partial
from pathlib import Path

from network_fixture import BINARY, HELLO, local_tls_server, receive_frame, seed_room_stock
from tls_load_test import (
    CLIENTS, TIMEOUT_SECONDS, ProtocolError, login, measure, parallel,
    register_accounts, report, request,
)


ROOM_SECONDS = 15
MANUAL_CLIENTS = 40


def check(condition, message):
    if not condition:
        raise ProtocolError(message)


class RoomClient:
    def __init__(self, peer, user, index):
        self.peer = peer
        self.user = user
        self.choice = 1 + index % 2
        self.events = defaultdict(list)

    def on_event(self, event):
        name = event["event"]
        if name in ("EXAM_STARTED", "ATTEMPT_SUBMITTED", "EXAM_CLOSED"):
            self.events[name].append(event["payload"])

    def request(self, action, request_id, payload=None):
        return request(self.peer, action, request_id, payload, on_event=self.on_event)

    def wait_for_close(self):
        while not self.events["EXAM_CLOSED"]:
            event = receive_frame(self.peer)
            check(event.get("type") == "event", "Expected a room event")
            self.on_event(event)
        # Read through the event queue and verify the connection is still usable.
        check(self.request("PING", "after-close") == {}, "Unexpected PING response")

    def one_event(self, name):
        events = self.events[name]
        check(len(events) == 1, f"Expected one {name} per client")
        return events[0]


def batch(pool, label, operation, items):
    samples = parallel(pool, lambda item: measure(partial(operation, item)), items)
    check(report(label, samples), f"{label} had failures")
    return [sample.value for sample in samples]


def results_pages(owner, exam):
    results = {}
    for offset in range(0, CLIENTS, 10):
        page = owner.request("GET_ROOM_RESULTS", f"results-{offset}", {**exam, "limit": 10, "offset": offset})
        check(page["exam_id"] == exam["exam_id"] and page["question_count"] == 1, "Wrong results page")
        check(len(page["items"]) == 10 and page["has_more"] == (offset + 10 < CLIENTS),
              "Wrong results pagination")
        for item in page["items"]:
            check(item["user_id"] not in results, "Duplicate room result")
            results[item["user_id"]] = item
    return results


def verify_results(clients, started, manual, rows):
    exam_id, deadline = started["exam_id"], started["deadline_at"]
    close_times = set()
    for client in clients:
        user = client.user
        start = client.one_event("EXAM_STARTED")
        check(start["exam_id"] == exam_id and start["deadline_at"] == deadline, "Wrong EXAM_STARTED")
        closed = client.one_event("EXAM_CLOSED")
        check(closed["exam_id"] == exam_id and closed["reason"] == "timeout", "Wrong EXAM_CLOSED")
        close_times.add(closed["closed_at"])
        result = client.one_event("ATTEMPT_SUBMITTED")["result"]
        check(result["exam_id"] == exam_id and result["user_id"] == user["id"], "Result went to the wrong client")
        check(result["question_count"] == 1 and result["correct_count"] == int(client.choice == 1),
              "Score does not match saved answer")
        check(rows.get(user["id"]) == {**result, "display_name": user["display_name"]},
              "Result page does not match submitted event")
        if user["id"] in manual:
            check(result == manual[user["id"]] and result["submit_reason"] == "manual"
                  and result["submitted_at"] < deadline, "Manual submission changed after timeout")
        else:
            check(result["submit_reason"] == "timeout" and result["submitted_at"] == deadline,
                  "Timeout submission timestamp does not match deadline")
    check(len(close_times) == 1 and min(close_times) >= deadline, "Invalid or inconsistent closed_at")
    print(f"Verified {len(rows)} results, {len(manual)} manual, {len(rows) - len(manual)} timeout")
    print(f"All {len(clients)} clients received EXAM_CLOSED; closed_at - deadline_at = {min(close_times) - deadline}s")


def run_room(server):
    usernames = [f"room-load-{index:02}" for index in range(CLIENTS)]
    topic, _ = seed_room_stock(server.database, "T16 room load")
    register_accounts(server, usernames)

    with ExitStack() as sockets, ThreadPoolExecutor(max_workers=CLIENTS) as pool:
        handshakes = parallel(pool, lambda _: measure(partial(server.connect, timeout=TIMEOUT_SECONDS)), usernames)
        peers = [sockets.enter_context(sample.value) for sample in handshakes if not sample.error]
        check(report("TCP + verified TLS", handshakes), "TLS connections failed")
        batch(pool, "HELLO", lambda peer: request(peer, "HELLO", "hello", HELLO), peers)
        users = batch(pool, "LOGIN", lambda pair: login(*pair), list(zip(peers, usernames)))
        clients = [RoomClient(peer, user, index) for index, (peer, user) in enumerate(zip(peers, users))]
        owner = clients[0]
        config = {"exam_format": "custom", "selection_mode": "total", "topic_id": topic,
                  "jlpt_level": None, "duration_seconds": ROOM_SECONDS,
                  "difficulty_quotas": {"1": 1, "2": 0, "3": 0, "4": 0, "5": 0}}
        room = owner.request("CREATE_ROOM", "create", {"config": config})["room"]
        exam = {"exam_id": room["exam_id"]}
        join = {"room_code": room["room_code"]}
        joins = batch(pool, "JOIN_ROOM", lambda client: client.request("JOIN_ROOM", "join", join), clients[1:])
        check(all(item["room"]["exam_id"] == exam["exam_id"] for item in joins), "Clients joined a different room")
        room_state = owner.request("GET_ROOM", "waiting", exam)["room"]
        check(room_state["member_count"] == CLIENTS, "Room did not reach 50 members")

        start = measure(partial(owner.request, "START_ROOM", "start", exam))
        check(report("START_ROOM", [start]), "Could not start room")
        started = start.value["exam"]
        check(started["status"] == "running" and started["question_count"] == 1, "Unexpected started exam")
        section = {**exam, "section_position": 1}
        batch(pool, "GET_EXAM_SECTION", lambda client: client.request("GET_EXAM_SECTION", "section", section), clients)

        def answer(client):
            result = client.request("UPDATE_ANSWER", "answer", {**exam, "position": 1,
                                                              "selected_option_position": client.choice})
            check(result["answers_revision"] == 1, "Answer revision did not increment")

        batch(pool, "UPDATE_ANSWER", answer, clients)
        submitted = batch(pool, "SUBMIT_EXAM", lambda client: client.request("SUBMIT_EXAM", "submit", exam)["result"],
                          clients[:MANUAL_CLIENTS])
        manual = {result["user_id"]: result for result in submitted}
        check(len(manual) == MANUAL_CLIENTS and set(manual) == {client.user["id"] for client in clients[:MANUAL_CLIENTS]},
              "Manual submissions do not match the expected clients")
        batch(pool, "Wait for EXAM_CLOSED", RoomClient.wait_for_close, clients)
        verify_results(clients, started, manual, results_pages(owner, exam))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--server", type=Path, default=BINARY)
    args = parser.parse_args()
    print(f"Room load on loopback: {CLIENTS} clients, {ROOM_SECONDS}s exam, {MANUAL_CLIENTS} manual submissions")
    try:
        with local_tls_server(args.server.resolve(), max_clients=CLIENTS) as server:
            run_room(server)
    except ProtocolError as error:
        parser.exit(1, f"Room load failed: {error}\n")


if __name__ == "__main__":
    main()
