"""Nguyễn Minh Quân — E2E server thật qua TLS, DB và tài khoản tạm."""
import argparse
from contextlib import ExitStack
from itertools import count
from pathlib import Path
import sys
import time
import unittest

from network_fixture import BINARY, HELLO, PASSWORD, local_tls_server, seed_room_stock
from tls_load_test import request


class ExamE2ETests(unittest.TestCase):
    """Kiểm tra trọn luồng bằng API công khai sau khi dựng kho fixture."""

    def setUp(self):
        self.stack = ExitStack()
        self.addCleanup(self.stack.close)
        self.server = self.stack.enter_context(local_tls_server(BINARY, max_clients=4))
        self.topic, _ = seed_room_stock(self.server.database, "E2E standalone")
        self.serial = count()

    def call(self, peer, action, payload=None):
        return request(peer, action, f"e2e-{next(self.serial)}", payload,
                       on_event=lambda event: None)

    def connect(self):
        peer = self.stack.enter_context(self.server.connect())
        self.call(peer, "HELLO", HELLO)
        return peer

    def account(self, username):
        peer = self.connect()
        credentials = dict(username=username, password=PASSWORD)
        self.call(peer, "REGISTER", {**credentials, "display_name": username})
        return peer, self.call(peer, "LOGIN", credentials)

    def reconnect(self, peer, session):
        peer.close()
        restored = self.connect()
        resumed = self.call(restored, "RESUME_SESSION",
                            {"resume_token": session["session"]["resume_token"]})
        self.assertEqual(resumed["user"]["id"], session["user"]["id"])
        return restored

    def config(self, seconds=120):
        return dict(exam_format="custom", selection_mode="total", jlpt_level=None,
                    topic_id=self.topic, duration_seconds=seconds,
                    difficulty_quotas={"1": 1, "2": 0, "3": 0, "4": 0, "5": 0})

    def save(self, peer, exam, choice):
        saved = self.call(peer, "UPDATE_ANSWER",
                          {**exam, "position": 1, "selected_option_position": choice})
        self.assertEqual(saved["answers_revision"], 1)

    def assert_restored(self, peer, exam, choice):
        state = self.call(peer, "GET_EXAM", exam)["exam"]
        self.assertEqual(state["attempt"]["answer_count"], 1)
        page = self.call(peer, "GET_EXAM_ANSWERS",
                         {**exam, "answers_revision": state["attempt"]["answers_revision"]})
        self.assertEqual(page["items"], [{"position": 1, "selected_option_position": choice}])
        self.assertIsNone(page["next_after_position"])

    def assert_review(self, peer, exam):
        page = self.call(peer, "GET_EXAM_SECTION",
                         {**exam, "section_position": 1, "review": True,
                          "after_position": 0, "limit": 1})
        self.assertEqual(len(page["items"]), 1)
        self.assertEqual(page["items"][0]["position"], 1)
        self.assertEqual(page["items"][0]["correct_option_position"], 1)
        self.assertIsNone(page["next_after_position"])

    def test_two_accounts_room_reconnect_manual_timeout_and_history(self):
        owner, owner_session = self.account("e2e_owner")
        guest, guest_session = self.account("e2e_guest")
        room = self.call(owner, "CREATE_ROOM", {"config": self.config(15)})["room"]
        exam = {"exam_id": room["exam_id"]}
        self.call(guest, "JOIN_ROOM", {"room_code": room["room_code"]})
        started = self.call(owner, "START_ROOM", exam)["exam"]
        for peer in (owner, guest):
            page = self.call(peer, "GET_EXAM_SECTION",
                             {**exam, "section_position": 1, "after_position": 0, "limit": 1})
            self.assertEqual(page["items"][0]["position"], 1)
            self.assertNotIn("correct_option_position", page["items"][0])
        self.save(owner, exam, 1)
        self.save(guest, exam, 2)
        guest = self.reconnect(guest, guest_session)
        self.assert_restored(guest, exam, 2)
        manual = self.call(owner, "SUBMIT_EXAM", exam)["result"]
        self.assertEqual((manual["correct_count"], manual["submit_reason"]), (1, "manual"))
        until = time.monotonic() + 35
        while time.monotonic() < until:
            state = self.call(guest, "GET_EXAM", exam)["exam"]
            if state["status"] == "finished":
                break
            time.sleep(0.2)
        self.assertEqual(state["status"], "finished")
        timed = state["result"]
        self.assertEqual((timed["correct_count"], timed["submit_reason"]), (0, "timeout"))
        self.assertEqual(timed["submitted_at"], started["deadline_at"])
        self.assert_restored(guest, exam, 2)
        rows = []
        for offset in (0, 1):
            page = self.call(owner, "GET_ROOM_RESULTS", {**exam, "limit": 1, "offset": offset})
            self.assertEqual(page["has_more"], offset == 0)
            rows.extend(page["items"])
        self.assertEqual({row["user_id"] for row in rows},
                         {owner_session["user"]["id"], guest_session["user"]["id"]})
        for peer, expected in ((owner, manual), (guest, timed)):
            history = self.call(peer, "GET_HISTORY", {"mode": "room"})
            self.assertEqual(history["items"], [expected])
            self.assert_review(peer, exam)

    def test_practice_reconnect_submit_and_review(self):
        peer, session = self.account("e2e_practice")
        state = self.call(peer, "START_PRACTICE", {"config": self.config()})["exam"]
        exam = {"exam_id": state["exam_id"]}
        self.save(peer, exam, 1)
        peer = self.reconnect(peer, session)
        self.assert_restored(peer, exam, 1)
        result = self.call(peer, "SUBMIT_EXAM", exam)["result"]
        self.assertEqual((result["correct_count"], result["question_count"]), (1, 1))
        peer = self.reconnect(peer, session)
        history = self.call(peer, "GET_HISTORY", {"mode": "practice"})
        self.assertEqual(history["items"], [result])
        self.assertEqual(self.call(peer, "SUBMIT_EXAM", exam)["result"], result)
        self.assert_review(peer, exam)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--server", type=Path, default=BINARY)
    args = parser.parse_args()
    BINARY = args.server.resolve()
    unittest.main(argv=[sys.argv[0]], verbosity=2)
