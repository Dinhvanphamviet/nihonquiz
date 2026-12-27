"""Round-trip tests against the actual NihonQuiz TLS server on loopback."""

import argparse
from contextlib import closing, contextmanager
import hashlib
import json
from pathlib import Path
import select
import socket
import sqlite3
import ssl
import subprocess
import sys
import time
import unittest


from network_fixture import (
    BINARY, HELLO, PASSWORD, local_tls_server, local_tls_workspace, create_question_key, make_frame, receive_frame, seed_room_stock,
)
from tls_load_test import request as request_with_events


class NetworkTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        fixture = local_tls_server(BINARY, max_clients=2)
        server = fixture.__enter__()
        cls.addClassCleanup(fixture.__exit__, None, None, None)
        cls.database, cls.log = server.database, server.log
        cls.port, cls.command = server.port, server.command
        cls.client = staticmethod(server.connect)

    def assert_reply(self, peer, request_id, action, failure=None):
        reply = receive_frame(peer)
        self.assertEqual((reply["version"], reply["type"], reply["request_id"], reply["action"]),
                         (1, "response", request_id, action))
        self.assertGreater(reply["server_time"], 0)
        self.assertEqual(reply["ok"], failure is None)
        if failure is not None:
            self.assertEqual(reply["error"]["code"], failure)
        return reply

    def assert_closed(self, peer):
        try:
            self.assertEqual(peer.recv(1), b"")
        except (ConnectionResetError, ssl.SSLEOFError):
            pass

    def test_split_frame_coalesced_frames_and_router(self):
        with self.client() as peer:
            peer.sendall(make_frame("early", "PING"))
            self.assert_reply(peer, "early", "PING", "HANDSHAKE_REQUIRED")
            peer.sendall(make_frame("early-bad-payload", "GET_EXAM") + make_frame("bad-hello", "HELLO"))
            self.assert_reply(peer, "early-bad-payload", "GET_EXAM", "HANDSHAKE_REQUIRED")
            self.assert_reply(peer, "bad-hello", "HELLO", "INVALID_PAYLOAD")
            hello = make_frame("hello", "HELLO", HELLO)
            peer.sendall(hello[:2])
            peer.sendall(hello[2:19])
            peer.sendall(hello[19:] + make_frame("ping-1", "PING") + make_frame("ping-2", "PING"))
            handshake = self.assert_reply(peer, "hello", "HELLO")
            self.assertEqual(handshake["payload"], {
                "protocol_version": 1, "max_frame_bytes": 1048576,
                "heartbeat_interval_seconds": 20, "idle_timeout_seconds": 60,
            })
            self.assertEqual(self.assert_reply(peer, "ping-1", "PING")["payload"], {})
            self.assert_reply(peer, "ping-2", "PING")
            peer.sendall(make_frame("repeat", "HELLO", HELLO)
                         + make_frame("unknown", "UNLISTED_ACTION")
                         + make_frame("restricted", "GET_EXAM"))
            self.assert_reply(peer, "repeat", "HELLO", "INVALID_STATE")
            self.assert_reply(peer, "unknown", "UNLISTED_ACTION", "UNKNOWN_ACTION")
            self.assert_reply(peer, "restricted", "GET_EXAM", "AUTH_REQUIRED")

    def test_protocol_version_error_is_sent_before_close(self):
        with self.client() as peer:
            peer.sendall(make_frame("old", "HELLO", HELLO, version=2) + make_frame("late", "PING"))
            self.assert_reply(peer, "old", "HELLO", "UNSUPPORTED_VERSION")
            self.assert_closed(peer)

    def test_duplicate_id_closes_connection(self):
        with self.client() as peer:
            peer.sendall(make_frame("same", "HELLO", HELLO))
            self.assert_reply(peer, "same", "HELLO")
            peer.sendall(make_frame("same", "PING"))
            self.assert_closed(peer)

    def test_peer_disconnect_mid_frame_does_not_affect_another_client(self):
        with self.client() as other:
            other.sendall(make_frame("hello", "HELLO", HELLO))
            self.assert_reply(other, "hello", "HELLO")
            with self.client() as interrupted:
                interrupted.sendall(make_frame("unfinished", "HELLO", HELLO)[:10])
            other.sendall(make_frame("still-running", "PING"))
            self.assert_reply(other, "still-running", "PING")

    def test_slow_partial_frame_expires_while_other_peers_can_ping(self):
        with self.client() as slow, self.client() as other:
            start = time.monotonic()
            slow.sendall(make_frame("unfinished", "HELLO", HELLO)[:1])
            other.sendall(make_frame("hello", "HELLO", HELLO) + make_frame("ping", "PING"))
            self.assert_reply(other, "hello", "HELLO")
            self.assert_reply(other, "ping", "PING")
            time.sleep(1)
            slow.sendall(b"\x00")
            slow.settimeout(18)
            self.assert_closed(slow)
            self.assertGreaterEqual(time.monotonic() - start, 14)
            other.sendall(make_frame("after-timeout", "PING"))
            self.assert_reply(other, "after-timeout", "PING")

    def test_slow_reader_preserves_large_replies_and_other_client(self):
        _, entry_id = seed_room_stock(self.database, "T16 slow reader")
        transcript = "abcdefgh" * (64 * 1024)
        self.update_db("UPDATE bank_question_details SET transcript=? WHERE id=?", (transcript, entry_id))

        with self.ready_client() as slow, self.ready_client() as other:
            user = self.register(slow, "tls_slow_reader")
            self.update_db("UPDATE users SET role='admin' WHERE id=?", (user["id"],))
            self.login(slow, user["username"])
            slow.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 16 * 1024)
            slow.settimeout(10)
            payload = {"question_id": entry_id}
            slow.sendall(make_frame("first", "BANK_GET_QUESTION", payload)
                         + make_frame("second", "BANK_GET_QUESTION", payload)
                         + make_frame("after-groups", "PING"))
            # Wait until the response is readable, then leave it unread while the other client uses TLS.
            readable, _, _ = select.select([slow], [], [], 3)
            self.assertEqual(readable, [slow])
            self.assertEqual(self.request(other, "while-unread", "PING"), {})

            for request_id in ("first", "second"):
                group = self.assert_reply(slow, request_id, "BANK_GET_QUESTION")["payload"]["entry"]
                self.assertEqual(group["id"], entry_id)
                self.assertTrue(group["transcript"] == transcript, "Large transcript changed in transit")
            self.assertEqual(self.assert_reply(slow, "after-groups", "PING")["payload"], {})

    def test_repeated_tls_disconnect_releases_slot(self):
        with self.ready_client() as observer:
            # The server has two slots and the observer keeps one of them occupied.
            for cycle in range(32):
                with self.subTest(cycle=cycle), self.ready_client() as peer:
                    self.assertEqual(self.request(peer, "before-close", "PING"), {})
                    # Wait for the server's TLS close alert before reusing the slot.
                    with peer.unwrap():
                        pass
                    self.assertEqual(self.request(observer, f"observer-{cycle}", "PING"), {})

    def test_certificate_validation_and_plain_tcp(self):
        with self.assertRaises(ssl.SSLCertVerificationError):
            with self.client(host="wrong.local"):
                pass
        with self.assertRaises(ssl.SSLCertVerificationError):
            with self.client(context=ssl.create_default_context()):
                pass
        with socket.create_connection(("127.0.0.1", self.port), timeout=3) as plain:
            plain.sendall(make_frame("raw", "HELLO", HELLO))
            try:
                reply = plain.recv(4096)
            except ConnectionResetError:
                reply = b""
            self.assertNotIn(b'"action":"HELLO"', reply)

    def test_client_limit_preserves_existing_connections(self):
        with self.client() as first, self.client() as second:
            with self.assertRaises(OSError):
                with self.client():
                    pass
            for peer in (first, second):
                peer.sendall(make_frame("hello", "HELLO", HELLO) + make_frame("ping", "PING"))
                self.assert_reply(peer, "hello", "HELLO")
                self.assert_reply(peer, "ping", "PING")
        with self.client() as next_peer:
            next_peer.sendall(make_frame("hello", "HELLO", HELLO))
            self.assert_reply(next_peer, "hello", "HELLO")

    def request(self, peer, request_id, action, payload=None, failure=None):
        peer.sendall(make_frame(request_id, action, payload))
        return self.assert_reply(peer, request_id, action, failure).get("payload")

    @contextmanager
    def ready_client(self):
        with self.client() as peer:
            self.request(peer, "hello", "HELLO", HELLO)
            yield peer

    def register(self, peer, username):
        return self.request(peer, "register", "REGISTER", {
            "username": username, "password": PASSWORD, "display_name": "Tên ban đầu",
        })["user"]

    def login(self, peer, username):
        return self.request(peer, "login", "LOGIN", {
            "username": username, "password": PASSWORD,
        })

    def update_db(self, statement, parameters=()):
        with closing(sqlite3.connect(self.database)) as db, db:
            db.execute("PRAGMA foreign_keys = ON")
            return db.execute(statement, parameters).lastrowid

    def assert_session_ended(self, peer, reason):
        event = receive_frame(peer)
        self.assertEqual((event["type"], event["event"], event["payload"]),
                         ("event", "SESSION_ENDED", {"reason": reason}))
        self.assert_closed(peer)

    def test_registration_password_policy_on_tls(self):
        with self.ready_client() as peer:
            with closing(sqlite3.connect(self.database)) as db:
                before = db.execute("SELECT count(*) FROM users").fetchone()[0]
            for index, password in enumerate(("abcdef1!", "abcdefgh!", "abcdefgh1", "abcdefg1 ", "あいうえおか1!")):
                with self.subTest(password_case=index):
                    self.request(peer, f"weak-{index}", "REGISTER", {
                        "username": "weak_policy", "display_name": "Policy", "password": password,
                    }, failure="INVALID_PAYLOAD")
            with closing(sqlite3.connect(self.database)) as db:
                self.assertEqual(db.execute("SELECT count(*) FROM users").fetchone()[0], before)
            for index, password in enumerate(("abcdefg1!", " abcdef1! ", "あいうえおかき1!")):
                username = f"policy_socket_{index}"
                registered = self.request(peer, f"strong-{index}", "REGISTER", {
                    "username": username, "display_name": "Policy", "password": password,
                })
                self.request(peer, f"no-session-{index}", "GET_PROFILE", failure="AUTH_REQUIRED")
                logged = self.request(peer, f"login-{index}", "LOGIN", {"username": username, "password": password})
                self.assertEqual(logged["user"], registered["user"])
                self.request(peer, f"logout-{index}", "LOGOUT")

    def test_auth_resume_replaces_connection_and_logout_revokes_only_that_session(self):
        username = "tls_resume"
        with self.ready_client() as old:
            user = self.register(old, username)
            self.assertEqual(user["role"], "user")
            self.request(old, "no-session", "GET_PROFILE", failure="AUTH_REQUIRED")
            first = self.login(old, username)
            token = first["session"]["resume_token"]
            with self.ready_client() as new:
                new.sendall(make_frame("resume", "RESUME_SESSION", {"resume_token": token})
                            + make_frame("profile", "GET_PROFILE"))
                resumed = self.assert_reply(new, "resume", "RESUME_SESSION")["payload"]
                self.assertEqual(resumed["session"], {"expires_at": first["session"]["expires_at"]})
                self.assertEqual(self.assert_reply(new, "profile", "GET_PROFILE")["payload"]["user"], user)
                self.assert_session_ended(old, "replaced")
        with self.ready_client() as renewed, self.ready_client() as independent:
            other = self.login(independent, username)
            self.assertNotEqual(token, other["session"]["resume_token"])
            self.request(renewed, "resume", "RESUME_SESSION", {"resume_token": token})
            renewed.sendall(make_frame("logout", "LOGOUT") + make_frame("profile", "GET_PROFILE"))
            self.assert_reply(renewed, "logout", "LOGOUT")
            self.assert_reply(renewed, "profile", "GET_PROFILE", "AUTH_REQUIRED")
            self.request(renewed, "revoked", "RESUME_SESSION", {"resume_token": token},
                         failure="INVALID_SESSION")
            self.request(renewed, "ping", "PING")
            self.request(independent, "profile", "GET_PROFILE")
        log = self.log.read_text(encoding="utf-8")
        self.assertNotIn(PASSWORD, log)
        self.assertNotIn(token, log)

    def test_auth_session_state_precedes_payload_validation(self):
        actions = ("REGISTER", "LOGIN", "RESUME_SESSION")
        with self.client() as peer:
            for action in actions:
                self.request(peer, f"early-{action}", action, failure="HANDSHAKE_REQUIRED")
            self.request(peer, "hello", "HELLO", HELLO)
            for action in actions:
                self.request(peer, f"anonymous-{action}", action, failure="INVALID_PAYLOAD")
            user = self.register(peer, "tls_auth_precedence")
            self.login(peer, user["username"])
            for action in actions:
                self.request(peer, f"bound-{action}", action, failure="ALREADY_AUTHENTICATED")
            self.request(peer, "protected-bad-payload", "GET_EXAM", failure="INVALID_PAYLOAD")
            self.request(peer, "profile", "GET_PROFILE")
            self.request(peer, "logout", "LOGOUT")
            for action in actions:
                self.request(peer, f"logout-{action}", action, failure="INVALID_PAYLOAD")

    def test_auth_session_expires_while_connection_is_idle(self):
        with self.ready_client() as peer:
            user = self.register(peer, "tls_expiry")
            expires_at = int(time.time()) + 4
            token = "5" * 64
            self.update_db(
                "INSERT INTO user_sessions(user_id,token_hash,created_at,expires_at) VALUES(?,?,?,?)",
                (user["id"], hashlib.sha256(token.encode()).digest(), expires_at - 86400, expires_at),
            )
            self.request(peer, "resume", "RESUME_SESSION", {"resume_token": token})
            peer.settimeout(8)
            self.assert_session_ended(peer, "expired")

    def test_auth_revoked_connection_loses_access(self):
        with self.ready_client() as peer:
            user = self.register(peer, "tls_revocation")
            self.login(peer, user["username"])
            self.update_db("UPDATE user_sessions SET revoked_at=unixepoch() WHERE user_id=?", (user["id"],))
            # Request and periodic sweep can each detect revocation first.
            try:
                peer.sendall(make_frame("after", "GET_PROFILE"))
            except (BrokenPipeError, ConnectionResetError, ssl.SSLEOFError):
                pass
            message = receive_frame(peer)
            if message["type"] == "event":
                self.assertEqual((message["event"], message["payload"]),
                                 ("SESSION_ENDED", {"reason": "revoked"}))
            else:
                self.assertEqual((message["request_id"], message["error"]["code"]),
                                 ("after", "INVALID_SESSION"))
            self.assert_closed(peer)

    def test_admin_catalog_routes_read_current_role(self):
        with self.ready_client() as peer:
            user = self.register(peer, "tls_bank")
            self.request(peer, "anonymous", "BANK_LIST_TOPICS", failure="AUTH_REQUIRED")
            self.login(peer, user["username"])
            self.request(peer, "user-forbidden", "BANK_LIST_TOPICS", {"role": "admin"}, failure="FORBIDDEN")
            self.update_db("UPDATE users SET role='admin' WHERE id=?", (user["id"],))
            self.request(peer, "removed-create", "BANK_CREATE_TOPIC", {"name": "X"}, failure="UNKNOWN_ACTION")
            self.request(peer, "removed-update", "BANK_UPDATE_TOPIC", {"topic_id": 1, "name": "X"}, failure="UNKNOWN_ACTION")
            self.assertIsInstance(self.request(peer, "list", "BANK_LIST_TOPICS")["items"], list)
            self.assertEqual(len(self.request(peer, "catalog", "BANK_GET_TYPE_CATALOG")["items"]), 21)
            self.update_db("UPDATE users SET role='user' WHERE id=?", (user["id"],))
            self.request(peer, "no-longer-admin", "BANK_GET_TYPE_CATALOG", failure="FORBIDDEN")

    def test_bank_group_read_routes_over_tls(self):
        with closing(sqlite3.connect(self.database)) as db, db:
            db.execute("PRAGMA foreign_keys=ON")
            topic_id = db.execute("INSERT INTO topics(name) VALUES('Chủ đề đọc nhóm TLS')").lastrowid
            entry_id = create_question_key(db, transcript="Ngữ liệu thử", active=False)
            document = json.dumps({"blocks": [{"type": "text", "text": "Nội dung thử"}]})
            question_id = db.execute(
                "INSERT INTO questions(entry_id,position,topic_id,difficulty,prompt_json,correct_option_position) "
                "VALUES(?,1,?,1,?,2)", (entry_id, topic_id, document),
            ).lastrowid
            db.executemany(
                "INSERT INTO question_options(question_id,position,content_json) VALUES(?,?,?)",
                [(question_id, number, document) for number in (1, 2)],
            )

        group_filter = {"topic_id": topic_id, "is_active": False, "limit": 1}
        group_lookup = {"question_id": entry_id}
        with self.client() as peer:
            self.request(peer, "early-list", "BANK_LIST_QUESTIONS", group_filter, failure="HANDSHAKE_REQUIRED")
            self.request(peer, "early-detail", "BANK_GET_QUESTION", group_lookup, failure="HANDSHAKE_REQUIRED")
            self.request(peer, "hello", "HELLO", HELLO)
            self.request(peer, "anonymous-list", "BANK_LIST_QUESTIONS", group_filter, failure="AUTH_REQUIRED")
            self.request(peer, "anonymous-detail", "BANK_GET_QUESTION", group_lookup, failure="AUTH_REQUIRED")

            user = self.register(peer, "tls_bank_group")
            self.login(peer, user["username"])
            self.request(peer, "user-list", "BANK_LIST_QUESTIONS", group_filter, failure="FORBIDDEN")
            self.request(peer, "user-detail", "BANK_GET_QUESTION", group_lookup, failure="FORBIDDEN")

            self.update_db("UPDATE users SET role='admin' WHERE id=?", (user["id"],))
            page = self.request(peer, "admin-list", "BANK_LIST_QUESTIONS", group_filter)
            self.assertEqual((page["limit"], page["has_more"]), (1, False))
            self.assertEqual([(item["id"], item["is_active"]) for item in page["items"]],
                             [(entry_id, False)])
            self.assertNotIn("question_count", page["items"][0])
            detail = self.request(peer, "admin-detail", "BANK_GET_QUESTION", group_lookup)["entry"]
            self.assertEqual((detail["id"], detail["is_active"], detail["transcript"]),
                             (entry_id, False, "Ngữ liệu thử"))
            self.assertNotIn("questions", detail)
            question = detail["question"]
            self.assertEqual(question["correct_option_position"], 2)
            self.assertEqual([item["position"] for item in question["options"]], [1, 2])

            missing_id = 9007199254740991
            self.request(peer, "missing-topic", "BANK_LIST_QUESTIONS", {"topic_id": missing_id},
                         failure="INVALID_PAYLOAD")
            self.request(peer, "missing-group", "BANK_GET_QUESTION", {"question_id": missing_id},
                         failure="QUESTION_NOT_FOUND")

            self.update_db("UPDATE users SET role='user' WHERE id=?", (user["id"],))
            self.request(peer, "demoted-list", "BANK_LIST_QUESTIONS", group_filter, failure="FORBIDDEN")
            self.request(peer, "demoted-detail", "BANK_GET_QUESTION", group_lookup, failure="FORBIDDEN")

    def test_profile_update_response_precedes_authenticated_event(self):
        with self.ready_client() as owner, self.ready_client() as other:
            user = self.register(owner, "tls_owner")
            self.login(owner, user["username"])
            self.update_db(
                "INSERT INTO exams(mode,room_code,owner_id,easy_count,duration_seconds) VALUES('room',?,?,1,300)",
                ("TLS-01", user["id"]),
            )
            updated = self.request(owner, "rename", "UPDATE_PROFILE", {"display_name": "Tên mới"})
            self.assertEqual(updated["user"]["display_name"], "Tên mới")
            event = receive_frame(owner)
            self.assertEqual((event["type"], event["event"], event["payload"]),
                             ("event", "ROOM_LIST_UPDATED", {}))
            # Nếu event lọt đến peer chưa đăng nhập, response PING sẽ không đứng đầu.
            self.request(other, "ping", "PING")
            self.request(owner, "same-name", "UPDATE_PROFILE", {"display_name": "Tên mới"})
            self.request(owner, "no-extra-event", "PING")

    def test_exam_runtime_routes_and_timeout_audience(self):
        with self.ready_client() as owner, self.ready_client() as other:
            account = self.register(owner, "tls_exam_owner")
            self.login(owner, account["username"])
            guest = self.register(other, "tls_exam_guest")
            self.login(other, guest["username"])
            with closing(sqlite3.connect(self.database)) as db, db:
                db.execute("PRAGMA foreign_keys=ON")
                db.execute("BEGIN IMMEDIATE")
                db.execute("INSERT INTO topics(id,name) VALUES(900,'TLS test')")
                create_question_key(db, key=900)
                db.execute(
                    "INSERT INTO questions(id,entry_id,position,topic_id,difficulty,prompt_json,correct_option_position) "
                    "VALUES(900,900,1,900,1,?,1)",
                    ('{"blocks":[{"type":"text","text":"Question"}]}',),
                )
                for number in (1, 2):
                    db.execute("INSERT INTO question_options(question_id,position,content_json) VALUES(900,?,?)",
                               (number, '{"blocks":[{"type":"text","text":"Option"}]}'))
                db.execute("INSERT INTO exams(id,mode,owner_id,easy_count,duration_seconds) "
                           "VALUES(900,'practice',?,1,120)", (account["id"],))
                db.execute("INSERT INTO exam_sections VALUES(900,1,'custom',120)")
                db.execute("INSERT INTO exam_snapshots SELECT 900,1,1,entry_id,payload_json "
                           "FROM exam_snapshot_source WHERE entry_id=900")
                db.execute("UPDATE exams SET started_at=unixepoch() WHERE id=900")
            exam = {"exam_id": 900}
            self.request(other, "foreign", "GET_EXAM", exam, failure="FORBIDDEN")
            state = self.request(owner, "state", "GET_EXAM", exam)["exam"]
            self.assertEqual((state["status"], state["attempt"]["answers_revision"]), ("running", 0))
            section = self.request(owner, "section", "GET_EXAM_SECTION", {**exam, "section_position": 1})
            self.assertEqual(section["items"][0]["position"], 1)
            self.assertNotIn("correct_option_position", section["items"][0])
            answer = self.request(owner, "answer", "UPDATE_ANSWER",
                                  {**exam, "position": 1, "selected_option_position": 1})
            self.assertEqual(answer["answers_revision"], 1)
            self.assertEqual(receive_frame(owner)["event"], "ATTEMPT_UPDATED")
            result = self.request(owner, "submit", "SUBMIT_EXAM", exam)["result"]
            self.assertEqual((result["correct_count"], result["submit_reason"]), (1, "manual"))
            self.assertEqual(receive_frame(owner)["event"], "ATTEMPT_SUBMITTED")
            self.assertEqual(receive_frame(owner)["event"], "EXAM_CLOSED")
            self.assertEqual(self.request(owner, "replay", "SUBMIT_EXAM", exam)["result"], result)

            with closing(sqlite3.connect(self.database)) as db, db:
                db.execute("PRAGMA foreign_keys=ON")
                db.execute("BEGIN IMMEDIATE")
                db.execute("INSERT INTO exams(id,mode,room_code,owner_id,easy_count,duration_seconds,created_at) "
                           "VALUES(901,'room','TLS-T10',?,1,5,unixepoch()-10)", (account["id"],))
                db.execute("INSERT INTO exam_sections VALUES(901,1,'custom',5)")
                db.execute("INSERT INTO exam_snapshots SELECT 901,1,1,entry_id,payload_json "
                           "FROM exam_snapshot_source WHERE entry_id=900")
                db.execute("UPDATE exams SET started_at=unixepoch()-5 WHERE id=901")
            submitted = receive_frame(owner)
            self.assertEqual((submitted["event"], submitted["payload"]["result"]["submit_reason"]),
                             ("ATTEMPT_SUBMITTED", "timeout"))
            self.assertEqual(receive_frame(owner)["event"], "EXAM_CLOSED")
            self.assertEqual(receive_frame(owner)["event"], "ROOM_LIST_UPDATED")
            self.assertEqual(receive_frame(other)["event"], "ROOM_LIST_UPDATED")
            self.request(other, "after-close", "PING")

    def test_get_exam_answers_paginates_and_reports_stale_revision(self):
        _, first_group = seed_room_stock(self.database, "T10 answer reader first")
        _, second_group = seed_room_stock(self.database, "T10 answer reader second")
        action = "GET_EXAM_ANSWERS"
        with self.ready_client() as owner, self.ready_client() as other:
            self.request(other, "anonymous", action, failure="AUTH_REQUIRED")
            account = self.register(owner, "tls_answer_owner")
            self.login(owner, account["username"])
            guest = self.register(other, "tls_answer_other")
            self.login(other, guest["username"])
            with closing(sqlite3.connect(self.database)) as db, db:
                db.execute("PRAGMA foreign_keys=ON")
                exam_id = db.execute(
                    "INSERT INTO exams(mode,owner_id,easy_count,duration_seconds) VALUES('practice',?,2,120)",
                    (account["id"],),
                ).lastrowid
                db.execute("INSERT INTO exam_sections VALUES(?,1,'custom',120)", (exam_id,))
                db.executemany(
                    "INSERT INTO exam_snapshots SELECT ?,1,?,entry_id,payload_json FROM exam_snapshot_source WHERE entry_id=?",
                    ((exam_id, 1, first_group), (exam_id, 2, second_group)),
                )
                db.execute("UPDATE exams SET started_at=unixepoch() WHERE id=?", (exam_id,))

            exam = {"exam_id": exam_id}
            request = {**exam, "answers_revision": 0}
            self.request(other, "forbidden", action, request, failure="FORBIDDEN")
            self.request(owner, "bad-limit", action, {**request, "limit": None}, failure="INVALID_PAYLOAD")
            self.assertEqual(self.request(owner, "empty", action, request),
                             {**request, "answer_count": 0, "items": [], "next_after_position": None})

            def save(position, option, request_id):
                self.request(owner, request_id, "UPDATE_ANSWER",
                             {**exam, "position": position, "selected_option_position": option})
                self.assert_room_event(owner, "ATTEMPT_UPDATED", exam_id)

            save(1, 1, "answer-first")
            save(2, 2, "answer-second")
            attempt = self.request(owner, "state", "GET_EXAM", exam)["exam"]["attempt"]
            self.assertEqual(attempt["answers_revision"], 2)
            revision = {**exam, "answers_revision": attempt["answers_revision"]}
            first = self.request(owner, "page-first", action, {**revision, "limit": 1})
            self.assertEqual(first, {**revision, "answer_count": 2,
                                     "items": [{"position": 1, "selected_option_position": 1}],
                                     "next_after_position": 1})

            save(2, 1, "change-second")
            owner.sendall(make_frame("stale", action, {**revision, "after_position": first["next_after_position"]}))
            stale = self.assert_reply(owner, "stale", action, "ANSWERS_CHANGED")
            self.assertEqual(stale["error"]["details"], {"answers_revision": 3})
            self.assertNotIn("payload", stale)

            current = {**exam, "answers_revision": 3}
            refreshed = self.request(owner, "restart-pagination", action, {**current, "limit": 1})
            self.assertEqual(refreshed, {**first, "answers_revision": 3})
            second = self.request(owner, "page-second", action,
                                  {**current, "after_position": refreshed["next_after_position"], "limit": 1})
            self.assertEqual(second, {**current, "answer_count": 2,
                                      "items": [{"position": 2, "selected_option_position": 1}],
                                      "next_after_position": None})
            self.request(owner, "submit", "SUBMIT_EXAM", exam)
            self.assertEqual(receive_frame(owner)["event"], "ATTEMPT_SUBMITTED")
            self.assert_room_event(owner, "EXAM_CLOSED", exam_id)
            after_submit = self.request(owner, "after-submit", action, current)
            self.assertEqual(after_submit["items"], first["items"] + second["items"])
            self.assertEqual(after_submit["answer_count"], 2)
            self.assertIsNone(after_submit["next_after_position"])

    def test_get_exam_answers_timeout_error_keeps_committed_events(self):
        action = "GET_EXAM_ANSWERS"
        # A dedicated server needs four audiences and a process barrier; the shared
        # two-client fixture remains untouched, including its timer state.
        with local_tls_server(BINARY, max_clients=4) as server:
            _, group = seed_room_stock(server.database, "T10 request-triggered timeout")
            with server.connect() as owner, server.connect() as member, \
                    server.connect() as outsider, server.connect() as anonymous:
                for peer in (owner, member, outsider, anonymous):
                    self.request(peer, "hello", "HELLO", HELLO)
                users = []
                for peer, username in ((owner, "tls_due_owner"), (member, "tls_due_member"),
                                       (outsider, "tls_due_outsider")):
                    users.append(self.register(peer, username))
                    self.login(peer, username)
                owner_user, member_user, _ = users

                with server.paused_in_select():
                    with closing(sqlite3.connect(server.database)) as db, db:
                        db.execute("PRAGMA foreign_keys=ON")
                        exam_id = db.execute(
                            "INSERT INTO exams(mode,room_code,owner_id,easy_count,duration_seconds) "
                            "VALUES('room','TLS-DUE',?,1,5)", (owner_user["id"],),
                        ).lastrowid
                        db.execute("INSERT INTO attempts(exam_id,user_id) VALUES(?,?)",
                                   (exam_id, member_user["id"]))
                        db.execute("INSERT INTO exam_sections VALUES(?,1,'custom',5)", (exam_id,))
                        db.execute("INSERT INTO exam_snapshots SELECT ?,1,1,entry_id,payload_json "
                                   "FROM exam_snapshot_source WHERE entry_id=?", (exam_id, group))
                        db.execute("UPDATE exams SET started_at=unixepoch() WHERE id=?", (exam_id,))
                        db.execute("INSERT INTO answers(exam_id,user_id,position,selected_option_position) "
                                   "VALUES(?,?,1,1)", (exam_id, owner_user["id"]))
                        deadline, = db.execute("SELECT deadline_at FROM exams WHERE id=?", (exam_id,)).fetchone()
                        # Fixture audit proves neither the timer nor repeat reads write twice.
                        db.executescript("""
                            CREATE TABLE timeout_audit(kind TEXT, user_id INTEGER);
                            CREATE TRIGGER audit_timeout_close AFTER UPDATE OF closed_at ON exams
                            WHEN OLD.closed_at IS NULL AND NEW.closed_at IS NOT NULL
                            BEGIN INSERT INTO timeout_audit VALUES('close',NULL); END;
                            CREATE TRIGGER audit_timeout_submit AFTER UPDATE OF submitted_at ON attempts
                            WHEN OLD.submitted_at IS NULL AND NEW.submitted_at IS NOT NULL
                            BEGIN INSERT INTO timeout_audit VALUES('submit',NEW.user_id); END;
                        """)
                    until = time.monotonic() + 7
                    while time.time() <= deadline:
                        self.assertLess(time.monotonic(), until, "Fixture deadline did not elapse")
                        time.sleep(0.02)
                    exam = {"exam_id": exam_id}
                    with closing(sqlite3.connect(server.database)) as db:
                        self.assertEqual(db.execute("SELECT closed_at FROM exams WHERE id=?", (exam_id,)).fetchone(),
                                         (None,))
                        self.assertEqual(db.execute("SELECT count(*) FROM timeout_audit").fetchone(), (0,))
                    # This frame is ready when select resumes; no timer can finalize first.
                    owner.sendall(make_frame("due-stale", action, {**exam, "answers_revision": 0}))

                error = self.assert_reply(owner, "due-stale", action, "ANSWERS_CHANGED")
                self.assertEqual(error["error"]["details"], {"answers_revision": 1})
                self.assertNotIn("payload", error)
                for peer, user, correct in ((owner, owner_user, 1), (member, member_user, 0)):
                    submitted = self.assert_room_event(peer, "ATTEMPT_SUBMITTED")["result"]
                    self.assertEqual((submitted["exam_id"], submitted["user_id"], submitted["submit_reason"],
                                      submitted["submitted_at"], submitted["correct_count"], submitted["question_count"]),
                                     (exam_id, user["id"], "timeout", deadline, correct, 1))
                    self.assert_room_event(peer, "EXAM_CLOSED", exam_id)
                    self.assert_room_event(peer, "ROOM_LIST_UPDATED")
                self.assert_room_event(outsider, "ROOM_LIST_UPDATED")
                self.request(outsider, "outside-barrier", "PING")
                self.request(anonymous, "anonymous-barrier", "PING")

                def persisted():
                    with closing(sqlite3.connect(server.database)) as db:
                        closed = db.execute("SELECT closed_at FROM exams WHERE id=?", (exam_id,)).fetchone()[0]
                        attempts = db.execute("SELECT user_id,submitted_at,submit_reason,answers_revision "
                                              "FROM attempts WHERE exam_id=? ORDER BY user_id", (exam_id,)).fetchall()
                        audit = db.execute("SELECT kind,user_id FROM timeout_audit ORDER BY kind,user_id").fetchall()
                    return closed, attempts, audit

                committed = persisted()
                self.assertGreaterEqual(committed[0], deadline)
                self.assertEqual(committed[1], [(owner_user["id"], deadline, "timeout", 1),
                                               (member_user["id"], deadline, "timeout", 0)])
                self.assertEqual(committed[2], [("close", None), ("submit", owner_user["id"]),
                                               ("submit", member_user["id"])])
                self.request(owner, "stale-again", action, {**exam, "answers_revision": 0}, failure="ANSWERS_CHANGED")
                page = self.request(owner, "read-after-timeout", action, {**exam, "answers_revision": 1})
                self.assertEqual(page, {**exam, "answers_revision": 1, "answer_count": 1,
                                       "items": [{"position": 1, "selected_option_position": 1}],
                                       "next_after_position": None})
                # Allow another real timer tick, then use response-first barriers to
                # reject duplicate events or a leak of private events to other users.
                time.sleep(1.1)
                for peer in (owner, member, outsider, anonymous):
                    self.request(peer, "no-repeated-events", "PING")
                self.assertEqual(persisted(), committed)

    def assert_room_event(self, peer, event, exam_id=None):
        message = receive_frame(peer)
        self.assertEqual((message["type"], message["event"]), ("event", event))
        if exam_id is not None:
            self.assertEqual(message["payload"]["exam_id"], exam_id)
        return message["payload"]

    def test_room_draws_distinct_persistent_versions_and_scores_each_member(self):
        topic, template_group = seed_room_stock(self.database, "Distinct room draws")
        with closing(sqlite3.connect(self.database)) as db, db:
            question = db.execute("SELECT id FROM questions WHERE entry_id=?", (template_group,)).fetchone()[0]
            group = create_question_key(db)
            alternate = db.execute(
                "INSERT INTO questions(entry_id,position,topic_id,difficulty,prompt_json,correct_option_position) "
                "VALUES(?,1,?,1,?,2)",
                (group, topic, '{"blocks":[{"type":"text","text":"Đề khác"}]}'),
            ).lastrowid
            db.execute(
                "INSERT INTO question_options(question_id,position,content_json) "
                "SELECT ?,position,content_json FROM question_options WHERE question_id=?",
                (alternate, question),
            )
        config = {"exam_format": "custom", "selection_mode": "total", "topic_id": topic,
                  "jlpt_level": None, "duration_seconds": 180,
                  "difficulty_quotas": {"1": 1, "2": 0, "3": 0, "4": 0, "5": 0}}
        with self.ready_client() as owner, self.ready_client() as guest:
            owner_user = self.register(owner, "unique_owner")
            guest_user = self.register(guest, "unique_guest")
            self.login(owner, owner_user["username"])
            self.login(guest, guest_user["username"])
            room = self.request(owner, "create", "CREATE_ROOM", {"config": config})["room"]
            exam = {"exam_id": room["exam_id"]}
            self.assert_room_event(owner, "ROOM_UPDATED", room["exam_id"])
            for peer in (owner, guest):
                self.assert_room_event(peer, "ROOM_LIST_UPDATED")
            self.request(guest, "join", "JOIN_ROOM", {"room_code": room["room_code"]})
            for peer in (owner, guest):
                self.assert_room_event(peer, "ROOM_UPDATED", room["exam_id"])
                self.assert_room_event(peer, "ROOM_LIST_UPDATED")
            self.request(owner, "start", "START_ROOM", exam)
            for peer in (owner, guest):
                self.assert_room_event(peer, "EXAM_STARTED", room["exam_id"])
                self.assert_room_event(peer, "ROOM_LIST_UPDATED")
            section = {**exam, "section_position": 1}

            def load(peer, request_id, review=False):
                payload = {**section, **({"review": True} if review else {})}
                return self.request(peer, request_id, "GET_EXAM_SECTION", payload)["items"][0]

            a = load(owner, "section-owner")
            b = load(guest, "section-guest")
            self.assertNotEqual(a["prompt"], b["prompt"])
            self.assertEqual(b, load(guest, "section-guest-again"))
            self.assertNotIn("correct_option_position", a)
            self.assertNotIn("correct_option_position", b)

            for peer, name in ((owner, "owner"), (guest, "guest")):
                self.request(peer, f"answer-{name}", "UPDATE_ANSWER", {**exam, "position": 1,
                                                                       "selected_option_position": 1})
                self.assert_room_event(peer, "ATTEMPT_UPDATED", room["exam_id"])
            result_a = self.request(owner, "submit-owner", "SUBMIT_EXAM", exam)["result"]
            self.assert_room_event(owner, "ATTEMPT_SUBMITTED")
            self.assert_room_event(owner, "ROOM_UPDATED", room["exam_id"])
            result_b = self.request(guest, "submit-guest", "SUBMIT_EXAM", exam)["result"]
            self.assert_room_event(guest, "ATTEMPT_SUBMITTED")
            self.assert_room_event(owner, "ROOM_UPDATED", room["exam_id"])
            self.assertEqual(sorted((result_a["correct_count"], result_b["correct_count"])), [0, 1])
            self.request(owner, "close", "CLOSE_ROOM", exam)
            for peer in (owner, guest):
                self.assert_room_event(peer, "EXAM_CLOSED", room["exam_id"])
                self.assert_room_event(peer, "ROOM_LIST_UPDATED")
            review_b = load(guest, "review-guest", review=True)
            self.assertEqual(review_b["prompt"], b["prompt"])
            self.assertEqual(review_b["correct_option_position"] == 1, result_b["correct_count"] == 1)

    def test_room_lifecycle_over_tls(self):
        topic, group = seed_room_stock(self.database)
        config = {"exam_format": "custom", "selection_mode": "total", "topic_id": topic,
                  "jlpt_level": None, "duration_seconds": 180,
                  "difficulty_quotas": {"1": 1, "2": 0, "3": 0, "4": 0, "5": 0}}
        with self.ready_client() as owner, self.ready_client() as guest:
            self.request(guest, "anonymous-rooms", "LIST_ROOMS", failure="AUTH_REQUIRED")
            guest_user = self.register(guest, "tls_room_guest")
            self.login(guest, guest_user["username"])
            owner_user = self.register(owner, "tls_room_owner")
            self.login(owner, owner_user["username"])
            self.assertGreater(owner_user["id"], guest_user["id"])

            shortage = {**config, "difficulty_quotas": {**config["difficulty_quotas"], "1": 2}}
            self.request(owner, "insufficient", "CREATE_ROOM", {"config": shortage}, failure="INSUFFICIENT_QUESTIONS")
            created = self.request(owner, "create", "CREATE_ROOM", {"config": config})
            room, room_code = created["room"], created["room"]["room_code"]
            exam_id = room["exam_id"]
            exam = {"exam_id": exam_id}
            self.assertRegex(room_code, r"^[ABCDEFGHJKLMNPQRSTUVWXYZ23456789]{6}$")
            self.assertEqual((room["status"], room["member_count"], room["owner_id"]),
                             ("waiting", 1, owner_user["id"]))
            self.assertEqual(created["config"], config)
            self.assert_room_event(owner, "ROOM_UPDATED", exam_id)
            self.assert_room_event(owner, "ROOM_LIST_UPDATED")
            self.assert_room_event(guest, "ROOM_LIST_UPDATED")

            page = self.request(guest, "waiting", "LIST_ROOMS", {"status": "waiting", "limit": 1})
            self.assertEqual(page["items"][0]["exam_id"], exam_id)
            self.request(guest, "foreign-room", "GET_ROOM", exam, failure="FORBIDDEN")
            self.request(guest, "foreign-members", "LIST_ROOM_MEMBERS", exam, failure="FORBIDDEN")
            self.request(owner, "owner-leave", "LEAVE_ROOM", exam, failure="FORBIDDEN")
            self.request(owner, "early-close", "CLOSE_ROOM", exam, failure="ROOM_NOT_STARTED")
            self.request(owner, "early-results", "GET_ROOM_RESULTS", exam, failure="RESULTS_NOT_READY")

            join = {"room_code": " " + room_code.lower() + " "}
            self.assertEqual(self.request(guest, "join", "JOIN_ROOM", join)["room"]["member_count"], 2)
            for peer in (owner, guest):
                self.assert_room_event(peer, "ROOM_UPDATED", exam_id)
                self.assert_room_event(peer, "ROOM_LIST_UPDATED")
            self.assertEqual(self.request(guest, "join-again", "JOIN_ROOM", join)["room"]["member_count"], 2)
            self.assertEqual(self.request(guest, "details", "GET_ROOM", exam)["config"], config)
            first = self.request(guest, "members-first", "LIST_ROOM_MEMBERS", {**exam, "limit": 1})
            second = self.request(guest, "members-second", "LIST_ROOM_MEMBERS", {**exam, "limit": 1, "offset": 1})
            self.assertTrue(first["has_more"])
            self.assertFalse(second["has_more"])
            self.assertEqual(first["items"][0]["user_id"], owner_user["id"])
            self.assertTrue(first["items"][0]["is_owner"])
            self.assertEqual(second["items"][0]["user_id"], guest_user["id"])
            self.assertFalse(second["items"][0]["is_owner"])

            self.assertEqual(self.request(guest, "leave", "LEAVE_ROOM", exam), exam)
            for peer in (owner, guest):
                self.assert_room_event(peer, "ROOM_UPDATED", exam_id)
                self.assert_room_event(peer, "ROOM_LIST_UPDATED")
            self.request(guest, "leave-again", "LEAVE_ROOM", exam, failure="FORBIDDEN")
            self.request(guest, "start-outsider", "START_ROOM", exam, failure="FORBIDDEN")
            self.request(guest, "rejoin", "JOIN_ROOM", join)
            for peer in (owner, guest):
                self.assert_room_event(peer, "ROOM_UPDATED", exam_id)
                self.assert_room_event(peer, "ROOM_LIST_UPDATED")
            self.request(guest, "start-member", "START_ROOM", exam, failure="FORBIDDEN")

            self.update_db("UPDATE bank_question_details SET is_active=0 WHERE id=?", (group,))
            self.request(owner, "stock-changed", "START_ROOM", exam, failure="INSUFFICIENT_QUESTIONS")
            self.assertEqual(self.request(owner, "still-waiting", "GET_ROOM", exam)["room"]["status"], "waiting")
            self.update_db("UPDATE bank_question_details SET is_active=1 WHERE id=?", (group,))
            started = self.request(owner, "start", "START_ROOM", exam)["exam"]
            self.assertEqual((started["mode"], started["status"], started["question_count"]), ("room", "running", 1))
            for peer in (owner, guest):
                event = self.assert_room_event(peer, "EXAM_STARTED", exam_id)
                self.assertEqual(event["deadline_at"], started["deadline_at"])
                self.assert_room_event(peer, "ROOM_LIST_UPDATED")
            self.request(owner, "start-again", "START_ROOM", exam, failure="ROOM_NOT_WAITING")
            self.request(guest, "join-running", "JOIN_ROOM", join, failure="ROOM_NOT_WAITING")
            self.request(guest, "leave-running", "LEAVE_ROOM", exam, failure="ROOM_NOT_WAITING")
            self.request(guest, "close-member", "CLOSE_ROOM", exam, failure="FORBIDDEN")

            one = {**exam, "section_position": 1}
            owner_groups = self.request(owner, "single-stock-owner", "GET_EXAM_SECTION", one)["items"]
            guest_groups = self.request(guest, "single-stock-guest", "GET_EXAM_SECTION", one)["items"]
            self.assertEqual(owner_groups, guest_groups)
            self.request(guest, "answer", "UPDATE_ANSWER", {**exam, "position": 1, "selected_option_position": 1})
            self.assert_room_event(guest, "ATTEMPT_UPDATED", exam_id)
            submitted = self.request(guest, "submit", "SUBMIT_EXAM", exam)["result"]
            self.assertEqual((submitted["correct_count"], submitted["submit_reason"]), (1, "manual"))
            self.assertEqual(self.assert_room_event(guest, "ATTEMPT_SUBMITTED")["result"], submitted)
            self.assertEqual(self.assert_room_event(owner, "ROOM_UPDATED", exam_id), exam)
            members = self.request(owner, "submitted-members", "LIST_ROOM_MEMBERS", exam)["items"]
            self.assertEqual(next(item for item in members if item["user_id"] == guest_user["id"])["submitted_at"],
                             submitted["submitted_at"])
            self.assertEqual(self.request(guest, "submit-again", "SUBMIT_EXAM", exam)["result"], submitted)
            self.request(owner, "no-personal-event", "PING")

            closed = self.request(owner, "close", "CLOSE_ROOM", exam)
            automatic = self.assert_room_event(owner, "ATTEMPT_SUBMITTED")["result"]
            self.assertEqual((automatic["user_id"], automatic["submit_reason"], automatic["submitted_at"]),
                             (owner_user["id"], "room_closed", closed["closed_at"]))
            for peer in (owner, guest):
                self.assertEqual(self.assert_room_event(peer, "EXAM_CLOSED", exam_id)["reason"], "room_closed")
                self.assert_room_event(peer, "ROOM_LIST_UPDATED")
            self.assertEqual(self.request(owner, "close-again", "CLOSE_ROOM", exam), closed)
            first = self.request(guest, "results-first", "GET_ROOM_RESULTS", {**exam, "limit": 1})
            second = self.request(guest, "results-second", "GET_ROOM_RESULTS", {**exam, "limit": 1, "offset": 1})
            self.assertEqual((first["exam_id"], first["question_count"], first["has_more"]), (exam_id, 1, True))
            self.assertFalse(second["has_more"])
            # Kết quả vẫn xếp user_id; ưu tiên chủ phòng chỉ áp dụng danh sách thành viên.
            self.assertEqual(first["items"], [{**submitted, "display_name": guest_user["display_name"]}])
            self.assertEqual(second["items"], [{**automatic, "display_name": owner_user["display_name"]}])
            self.assertEqual(self.request(guest, "closed-details", "GET_ROOM", exam)["room"]["status"], "finished")

    def test_restart_with_overdue_room(self):
        with local_tls_workspace(BINARY, max_clients=2) as server:
            topic, _ = seed_room_stock(server.database, "T16 room restart")
            config = {"exam_format": "custom", "selection_mode": "total", "topic_id": topic,
                      "jlpt_level": None, "duration_seconds": 6,
                      "difficulty_quotas": {"1": 1, "2": 0, "3": 0, "4": 0, "5": 0}}

            def room_request(peer, action, request_id, payload):
                return request_with_events(peer, action, request_id, payload, on_event=lambda _: None)

            def persisted_state():
                with closing(sqlite3.connect(server.database)) as db:
                    return db.execute("SELECT closed_at FROM exams WHERE id=?", (exam_id,)).fetchone()[0]

            with server.running(), server.connect() as owner, server.connect() as guest:
                self.request(owner, "hello", "HELLO", HELLO)
                self.request(guest, "hello", "HELLO", HELLO)
                owner_user = self.register(owner, "restart_owner")
                guest_user = self.register(guest, "restart_guest")
                self.login(owner, owner_user["username"])
                self.login(guest, guest_user["username"])
                room = self.request(owner, "create", "CREATE_ROOM", {"config": config})["room"]
                exam_id = room["exam_id"]
                exam = {"exam_id": exam_id}
                room_request(guest, "JOIN_ROOM", "join", {"room_code": room["room_code"]})
                started = room_request(owner, "START_ROOM", "start", exam)["exam"]
                deadline = started["deadline_at"]
                for peer, answer in ((owner, 2), (guest, 1)):
                    room_request(peer, "UPDATE_ANSWER", "answer",
                                 {**exam, "position": 1, "selected_option_position": answer})
                manual = room_request(owner, "SUBMIT_EXAM", "submit", exam)["result"]
                self.assertEqual((manual["correct_count"], manual["submit_reason"]), (0, "manual"))

            self.assertLess(time.time(), deadline, "Server must stop before the deadline")
            self.assertIsNone(persisted_state(), "Room must still be open when the server has stopped")
            time.sleep(max(0, deadline + 1 - time.time()))
            self.assertGreater(time.time(), deadline)
            self.assertIsNone(persisted_state(), "Room must remain open until the server restarts")

            restart_at = int(time.time())
            with server.running():
                # Reading through TLS could finalize the exam on demand. Check SQLite first.
                limit = time.monotonic() + 5
                closed_at = persisted_state()
                while closed_at is None and time.monotonic() < limit:
                    time.sleep(0.05)
                    closed_at = persisted_state()
                self.assertIsNotNone(closed_at, "Restart must finalize the overdue room without a client")
                self.assertGreaterEqual(closed_at, restart_at)

                with server.connect() as owner:
                    self.request(owner, "hello", "HELLO", HELLO)
                    self.login(owner, owner_user["username"])
                    state = self.request(owner, "state", "GET_EXAM", exam)["exam"]
                    self.assertEqual((state["status"], state["closed_at"]), ("finished", closed_at))
                    page = self.request(owner, "results", "GET_ROOM_RESULTS", exam)
                    self.assertEqual(len(page["items"]), 2)
                    results = {item["user_id"]: item for item in page["items"]}
                    self.assertEqual(results[owner_user["id"]], {**manual, "display_name": owner_user["display_name"]})
                    automatic = results[guest_user["id"]]
                    self.assertEqual((automatic["submit_reason"], automatic["submitted_at"],
                                      automatic["correct_count"], automatic["question_count"]),
                                     ("timeout", deadline, 1, 1))

    def test_room_by_type_and_legacy_code_over_tls(self):
        topic, group = seed_room_stock(self.database, "Chủ đề T12 theo dạng")
        self.update_db("UPDATE questions SET jlpt_level='N5',question_type='kanji_reading' WHERE entry_id=?", (group,))
        with self.ready_client() as owner:
            user = self.register(owner, "tls_room_typed")
            self.login(owner, user["username"])
            legacy = self.update_db("INSERT INTO exams(mode,room_code,owner_id,easy_count,duration_seconds) "
                                    "VALUES('room','JP-102',?,1,180)", (user["id"],))
            old = self.request(owner, "legacy", "JOIN_ROOM", {"room_code": " jp-102 "})["room"]
            self.assertEqual((old["exam_id"], old["room_code"], old["member_count"]), (legacy, "JP-102", 1))

            config = {"exam_format": "custom", "selection_mode": "by_type", "topic_id": topic,
                      "jlpt_level": "N5", "duration_seconds": 180,
                      "type_quotas": [{"question_type": "kanji_reading", "difficulty": None, "quantity": 1}]}
            created = self.request(owner, "typed-create", "CREATE_ROOM", {"config": config})
            self.assertEqual(created["config"], config)
            self.assertIsNone(created["room"]["question_count"])
            exam_id = created["room"]["exam_id"]
            self.assert_room_event(owner, "ROOM_UPDATED", exam_id)
            self.assert_room_event(owner, "ROOM_LIST_UPDATED")
            started = self.request(owner, "typed-start", "START_ROOM", {"exam_id": exam_id})["exam"]
            self.assertEqual(started["config"], config)
            self.assertEqual(started["question_count"], 1)
            self.assert_room_event(owner, "EXAM_STARTED", exam_id)
            self.assert_room_event(owner, "ROOM_LIST_UPDATED")
            self.request(owner, "typed-close", "CLOSE_ROOM", {"exam_id": exam_id})
            self.assert_room_event(owner, "ATTEMPT_SUBMITTED")
            self.assert_room_event(owner, "EXAM_CLOSED", exam_id)
            self.assert_room_event(owner, "ROOM_LIST_UPDATED")

    def test_second_listener_cannot_bind_same_port(self):
        command = [self.log.with_name("second-server.log") if arg == self.log else arg
                   for arg in self.command]
        result = subprocess.run(command, text=True, capture_output=True, timeout=4)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Cannot bind server listen socket", result.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--server", type=Path, default=BINARY)
    args = parser.parse_args()
    BINARY = args.server.resolve()
    unittest.main(argv=[sys.argv[0]], verbosity=2)
