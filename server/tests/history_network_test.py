"""History routes through the real parser/router/TLS server; disposable DB only."""

import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path
import sqlite3
import sys
import unittest

from network_fixture import BINARY, HELLO, PASSWORD, local_tls_server, make_frame, receive_frame, seed_room_stock


class HistoryNetworkTests(unittest.TestCase):
    def setUp(self):
        fixture = local_tls_server(BINARY, max_clients=4)
        self.server = fixture.__enter__()
        self.addCleanup(fixture.__exit__, None, None, None)
        self.serial = 0
        self.events = {}
        self.topic, self.group = seed_room_stock(self.server.database, "History TLS")

    def request(self, peer, action, payload=None, failure=None):
        self.serial += 1
        request_id = f"history-{self.serial}"
        peer.sendall(make_frame(request_id, action, payload))
        message = receive_frame(peer)
        while message.get("type") == "event":
            self.events.setdefault(peer, []).append(message)
            message = receive_frame(peer)
        self.assertEqual((message["type"], message["action"], message["request_id"]),
                         ("response", action, request_id))
        self.assertEqual(message["ok"], failure is None, message)
        if failure:
            self.assertEqual(message["error"]["code"], failure)
            return None
        return message["payload"]

    def account(self, peer, username):
        self.request(peer, "HELLO", HELLO)
        user = self.request(peer, "REGISTER", {
            "username": username, "display_name": username, "password": PASSWORD,
        })["user"]
        self.request(peer, "LOGIN", {"username": username, "password": PASSWORD})
        return user

    def sql(self, query, parameters=()):
        with closing(sqlite3.connect(self.server.database)) as db, db:
            db.execute("PRAGMA foreign_keys=ON")
            return db.execute(query, parameters).lastrowid

    def draft(self, owner, code=None, duration=300):
        return self.sql("INSERT INTO exams(mode,room_code,owner_id,easy_count,duration_seconds,created_at) "
                        "VALUES(?,?,?,1,?,unixepoch()-100)",
                        ("room" if code is not None else "practice", code, owner["id"], duration))

    def start_fixture(self, exam_id, duration, seconds_ago=1, member=None):
        with closing(sqlite3.connect(self.server.database)) as db, db:
            db.execute("PRAGMA foreign_keys=ON")
            if member:
                db.execute("INSERT INTO attempts(exam_id,user_id,joined_at) "
                           "SELECT id,?,created_at FROM exams WHERE id=?", (member["id"], exam_id))
            db.execute("INSERT INTO exam_sections VALUES(?,1,'custom',?)", (exam_id, duration))
            db.execute("INSERT INTO exam_snapshots SELECT ?,1,1,entry_id,payload_json "
                       "FROM exam_snapshot_source WHERE entry_id=?", (exam_id, self.group))
            db.execute("UPDATE exams SET started_at=unixepoch()-? WHERE id=?", (seconds_ago, exam_id))

    def test_guards_validation_and_empty_pages(self):
        with self.server.connect() as peer:
            for action in ("LIST_MY_EXAMS", "GET_HISTORY"):
                self.request(peer, action, failure="HANDSHAKE_REQUIRED")
            self.request(peer, "HELLO", HELLO)
            for action in ("LIST_MY_EXAMS", "GET_HISTORY"):
                self.request(peer, action, failure="AUTH_REQUIRED")
            self.request(peer, "REGISTER", {"username": "history_guard", "display_name": "Guard", "password": PASSWORD})
            self.request(peer, "LOGIN", {"username": "history_guard", "password": PASSWORD})
            for action in ("LIST_MY_EXAMS", "GET_HISTORY"):
                self.assertEqual(self.request(peer, action), {"items": [], "limit": 20, "offset": 0, "has_more": False})
                for invalid in ({"limit": None}, {"limit": 0}, {"limit": 101}, {"offset": -1}):
                    self.request(peer, action, invalid, failure="INVALID_PAYLOAD")
            self.request(peer, "LIST_MY_EXAMS", {"status": "unknown"}, failure="INVALID_PAYLOAD")
            self.request(peer, "GET_HISTORY", {"mode": "all"}, failure="INVALID_PAYLOAD")

    def test_personal_pages_admin_isolation_and_null_practice(self):
        with self.server.connect() as owner, self.server.connect() as other:
            user = self.account(owner, "history_owner")
            guest = self.account(other, "history_admin")
            first = self.draft(user, "HIST01")
            second = self.draft(user)
            third = self.draft(user, "HIST03")
            own = self.draft(guest)
            self.sql("UPDATE users SET role='admin' WHERE id=?", (guest["id"],))
            for index, expected in enumerate((third, second, first)):
                page = self.request(owner, "LIST_MY_EXAMS", {"limit": 1, "offset": index, "status": "waiting"})
                self.assertEqual((page["limit"], page["offset"], page["has_more"]), (1, index, index < 2))
                self.assertEqual(page["items"][0]["exam_id"], expected)
                self.assertIsNone(page["items"][0]["started_at"])
                self.assertIsNone(page["items"][0]["deadline_at"])
                self.assertIsNone(page["items"][0]["submitted_at"])
                if expected == second:
                    self.assertIsNone(page["items"][0]["room_code"])
            page = self.request(other, "LIST_MY_EXAMS", {"user_id": user["id"]})
            self.assertEqual([row["exam_id"] for row in page["items"]], [own])
            for action in ("GET_HISTORY", "LIST_MY_EXAMS"):
                self.assertEqual(self.request(owner, action, {"offset": 9007199254740991})["items"], [])
            # An ordinary history read does not need the writer lock.
            with closing(sqlite3.connect(self.server.database)) as writer:
                writer.execute("BEGIN IMMEDIATE")
                self.assertEqual(self.request(owner, "GET_HISTORY")["items"], [])
                writer.rollback()

    def test_early_submit_snapshot_and_practice_history(self):
        with self.server.connect() as owner, self.server.connect() as other:
            user = self.account(owner, "history_submit")
            guest = self.account(other, "history_member")
            config = {"exam_format": "custom", "selection_mode": "total", "topic_id": self.topic,
                      "jlpt_level": None, "duration_seconds": 300,
                      "difficulty_quotas": {"1": 1, "2": 0, "3": 0, "4": 0, "5": 0}}
            room = self.request(owner, "CREATE_ROOM", {"config": config})["room"]
            exam = {"exam_id": room["exam_id"]}
            self.request(other, "JOIN_ROOM", {"room_code": room["room_code"]})
            self.request(owner, "START_ROOM", exam)
            self.request(owner, "UPDATE_ANSWER", {**exam, "position": 1, "selected_option_position": 1})
            saved = self.request(owner, "SUBMIT_EXAM", exam)["result"]
            self.assertEqual(saved["correct_count"], 1)
            running = self.request(owner, "LIST_MY_EXAMS", {"status": "running"})["items"]
            self.assertEqual((running[0]["exam_id"], running[0]["status"]), (exam["exam_id"], "running"))
            self.assertEqual(running[0]["submitted_at"], saved["submitted_at"])
            self.assertEqual(self.request(owner, "GET_HISTORY", {"mode": "room"})["items"], [saved])
            self.assertEqual(self.request(other, "GET_HISTORY")["items"], [])
            practice = self.draft(user)
            self.start_fixture(practice, 300)
            self.sql("UPDATE questions SET correct_option_position=2 WHERE entry_id=?", (self.group,))
            self.sql("UPDATE bank_question_details SET is_active=0 WHERE id=?", (self.group,))
            self.assertEqual(self.request(owner, "GET_HISTORY")["items"], [saved])
            result = self.request(owner, "SUBMIT_EXAM", {"exam_id": practice})["result"]
            self.assertIsNone(result["room_code"])
            self.assertEqual(self.request(owner, "GET_HISTORY", {"mode": "practice"})["items"], [result])
            ordered = self.request(owner, "GET_HISTORY", {"limit": 1})
            self.assertTrue(ordered["has_more"])
            tail = self.request(owner, "GET_HISTORY", {"limit": 1, "offset": 1})
            rows = ordered["items"] + tail["items"]
            self.assertEqual(rows, sorted((saved, result), key=lambda row: (row["submitted_at"], row["exam_id"]), reverse=True))
            self.assertFalse(tail["has_more"])
            self.assertEqual({row["user_id"] for row in rows}, {user["id"]})
            self.assertNotEqual(user["id"], guest["id"])

    def test_timeout_events_once_and_oversized_read_keeps_connection(self):
        with self.server.connect() as owner, self.server.connect() as member:
            user = self.account(owner, "history_due")
            guest = self.account(member, "history_due_member")
            # Legacy room codes have no schema length bound. Ensure the wire-size guard is exercised.
            self.draft(user, "X" * 1048576)
            due = self.draft(user, "HISTDUE", 3)
            self.start_fixture(due, 3, seconds_ago=5, member=guest)
            self.request(owner, "LIST_MY_EXAMS", failure="PAYLOAD_TOO_LARGE")
            for peer, account in ((owner, user), (member, guest)):
                result = self.request(peer, "GET_HISTORY")["items"]
                self.assertEqual(len(result), 1)
                self.assertEqual((result[0]["exam_id"], result[0]["user_id"], result[0]["submit_reason"]),
                                 (due, account["id"], "timeout"))
                self.request(peer, "GET_HISTORY")
                self.request(peer, "PING")  # drain events queued after the response
                counts = Counter(event["event"] for event in self.events.get(peer, []))
                self.assertEqual(counts, Counter(ATTEMPT_SUBMITTED=1, EXAM_CLOSED=1, ROOM_LIST_UPDATED=1))
                submitted = next(event["payload"]["result"] for event in self.events[peer]
                                 if event["event"] == "ATTEMPT_SUBMITTED")
                self.assertEqual(submitted, result[0])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--server", type=Path, default=BINARY)
    args = parser.parse_args()
    BINARY = args.server.resolve()
    unittest.main(argv=[sys.argv[0]], verbosity=2)
