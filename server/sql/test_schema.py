import hashlib
from contextlib import closing
import json
from pathlib import Path
import sqlite3
import unittest
import tempfile
from init_db import initialize

from generate_exam import prepare_exam, replace_type_quotas, select_questions


DIRECTORY = Path(__file__).resolve().parent


class InitializationTest(unittest.TestCase):
    def test_new_database_has_four_topics_and_existing_database_is_never_replaced(self):
        expected = ['Từ vựng', 'Ngữ pháp', 'Đọc hiểu', 'Nghe hiểu']
        with tempfile.TemporaryDirectory() as folder:
            for demo in (False, True):
                destination = Path(folder) / f'bank-{demo}.sqlite'
                initialize(destination, demo)
                with closing(sqlite3.connect(destination)) as db:
                    self.assertEqual(db.execute("PRAGMA user_version").fetchone(), (8,))
                    names = {row[0] for row in db.execute("SELECT name FROM sqlite_schema")}
                    self.assertFalse(names & {'question_groups', 'bank_group_nodes', 'bank_ready_groups', 'bank_group_payloads'})
                    for table in ('questions', 'stimuli'):
                        columns = {row[1] for row in db.execute(f'PRAGMA table_info({table})')}
                        self.assertIn('entry_id', columns)
                        self.assertNotIn('group_id', columns)
                    self.assertEqual(db.execute('SELECT count(*) FROM exams').fetchone(), (0,))
                    columns = {row[1] for row in db.execute('PRAGMA table_info(attempt_questions)')}
                    self.assertIn('correct_option_position', columns)
                    public_columns = {row[1] for row in db.execute('PRAGMA table_info(open_attempt_questions)')}
                    self.assertNotIn('correct_option_position', public_columns)


                    self.assertEqual([row[0] for row in db.execute('SELECT name FROM topics ORDER BY id')], expected)
                before = destination.read_bytes()
                with self.assertRaises(FileExistsError):
                    initialize(destination, demo)
                self.assertEqual(destination.read_bytes(), before)


class HistorySingleQuestionTest(unittest.TestCase):
    """Lịch sử chỉ cần nguồn câu đơn; không có bảng/view nhóm trong fixture này."""

    def setUp(self):
        self.db = sqlite3.connect(":memory:")
        self.addCleanup(self.db.close)
        self.db.executescript("""
            CREATE TABLE exams(id PRIMARY KEY,mode,room_code,started_at,question_count);
            CREATE TABLE attempts(exam_id,user_id,submitted_at,submit_reason,PRIMARY KEY(exam_id,user_id));
            CREATE TABLE answers(exam_id,user_id,position,selected_option_position,PRIMARY KEY(exam_id,user_id,position));
            CREATE TABLE attempt_questions(exam_id,user_id,position,correct_option_position,PRIMARY KEY(exam_id,user_id,position));
            INSERT INTO exams VALUES(10,'room','ROOM10',1000,3),(20,'practice',NULL,1000,2);
            INSERT INTO attempts VALUES(10,1,1100,'manual'),(10,2,1110,'manual'),
                                       (20,1,1200,'timeout'),(20,2,NULL,NULL);
            INSERT INTO attempt_questions VALUES(10,1,1,2),(10,1,2,1),(10,1,3,3),
                (10,2,1,1),(10,2,2,3),(10,2,3,2),(20,1,1,1),(20,1,2,2);
            INSERT INTO answers VALUES(10,1,1,2),(10,1,2,3),(10,2,1,2),(10,2,2,3),(10,2,3,2),
                                      (20,1,1,1),(20,1,2,2);
        """)
        schema = (DIRECTORY / "schema.sql").read_text(encoding="utf-8").replace("-- @bank.sql", (DIRECTORY / "bank.sql").read_text(encoding="utf-8"))
        self.history_sql = "CREATE VIEW attempt_history AS" + schema.split("CREATE VIEW attempt_history AS", 1)[1].split(';', 1)[0] + ';'
        self.db.execute(self.history_sql)

    def test_counts_single_questions_per_exam_and_person_including_unanswered(self):
        self.assertEqual(self.db.execute("SELECT exam_id,user_id,correct_count,question_count FROM attempt_history ORDER BY exam_id,user_id").fetchall(),
                         [(10,1,1,3),(10,2,2,3),(20,1,2,2)])
        self.assertNotIn('attempt_groups', self.history_sql)
        self.assertNotIn('json_each', self.history_sql)
        self.assertNotIn('row_number', self.history_sql)

    def test_current_bank_changes_and_other_users_do_not_change_saved_result(self):
        self.db.executescript("""CREATE TABLE questions(id PRIMARY KEY,correct_option_position);
            INSERT INTO questions VALUES(1,99);
            UPDATE answers SET selected_option_position=1 WHERE exam_id=10 AND user_id=2;
        """)
        self.assertEqual(self.db.execute("SELECT correct_count,question_count FROM attempt_history WHERE exam_id=10 AND user_id=1").fetchone(), (1,3))
        self.db.execute("DELETE FROM answers WHERE exam_id=10 AND user_id=1")
        self.assertEqual(self.db.execute("SELECT correct_count FROM attempt_history WHERE exam_id=10 AND user_id=1").fetchone(), (0,))

    def test_unsubmitted_attempt_is_excluded_and_submitted_blank_attempt_is_zero(self):
        self.assertIsNone(self.db.execute("SELECT * FROM attempt_history WHERE exam_id=20 AND user_id=2").fetchone())
        self.db.execute("UPDATE attempts SET submitted_at=1300,submit_reason='manual' WHERE exam_id=20 AND user_id=2")
        self.assertEqual(self.db.execute("SELECT correct_count,question_count FROM attempt_history WHERE exam_id=20 AND user_id=2").fetchone(), (0,2))


class SchemaTest(unittest.TestCase):
    def setUp(self):
        self.db = sqlite3.connect(":memory:")
        self.addCleanup(self.db.close)
        for script in ("schema.sql", "demo.sql"):
            self.db.executescript((DIRECTORY / script).read_text(encoding="utf-8").replace("-- @bank.sql", (DIRECTORY / "bank.sql").read_text(encoding="utf-8")))

    def test_session_expiry_revocation_and_account_roles(self):
        self.db.execute(
            "INSERT INTO users(username, display_name, password_hash) VALUES ('new', 'New', 'test')"
        )
        self.assertEqual(
            self.db.execute("SELECT DISTINCT role FROM users").fetchall(), [("user",)]
        )
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("UPDATE users SET role = 'owner' WHERE id = 3")
        self.db.execute("UPDATE users SET role = 'admin' WHERE id = 3")

        first_hash = hashlib.sha256(("a" * 64).encode("ascii")).digest()
        other_hash = hashlib.sha256(("b" * 64).encode("ascii")).digest()
        insert = """INSERT INTO user_sessions(user_id, token_hash, created_at, expires_at)
                    VALUES (?, ?, ?, ?)"""
        created_at = 1000
        expires_at = created_at + 86400
        for token_hash in (first_hash, other_hash):
            self.db.execute(insert, (3, token_hash, created_at, expires_at))
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute(insert, (2, first_hash, created_at, expires_at))
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute(insert, (2, "a" * 64, created_at, expires_at))
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute(insert, (2, bytes(32), created_at, expires_at + 1))
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute(insert, (999, bytes(32), created_at, expires_at))
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute(
                "UPDATE user_sessions SET created_at = created_at + 1, expires_at = expires_at + 1"
            )

        lookup = """SELECT u.id, u.role FROM user_sessions AS s JOIN users AS u ON u.id = s.user_id
                    WHERE s.token_hash = ? AND s.revoked_at IS NULL AND ? < s.expires_at"""
        self.assertEqual(self.db.execute(lookup, (first_hash, expires_at - 1)).fetchone(), (3, "admin"))
        self.assertIsNone(self.db.execute(lookup, (first_hash, expires_at)).fetchone())
        self.db.execute(
            "UPDATE user_sessions SET revoked_at = ? WHERE token_hash = ? AND revoked_at IS NULL",
            (created_at + 100, first_hash),
        )
        self.assertIsNone(self.db.execute(lookup, (first_hash, created_at + 101)).fetchone())
        self.assertEqual(self.db.execute(lookup, (other_hash, created_at + 101)).fetchone(), (3, "admin"))
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("UPDATE user_sessions SET revoked_at = NULL WHERE token_hash = ?", (first_hash,))

        self.assertEqual(self.db.execute("SELECT owner_id FROM exams WHERE id = 10").fetchone(), (1,))

    def test_answer_revision_changes_only_for_committed_choice_changes(self):
        self.db.execute("UPDATE exams SET started_at = unixepoch() WHERE id = 21")
        revision = "SELECT answers_revision FROM attempts WHERE exam_id = 21 AND user_id = 3"
        save = """
            INSERT INTO answers VALUES (21, 3, 4, ?)
            ON CONFLICT(exam_id, user_id, position) DO UPDATE
            SET selected_option_position = excluded.selected_option_position
        """
        clear = "DELETE FROM answers WHERE exam_id = 21 AND user_id = 3 AND position = 4"

        self.assertEqual(self.db.execute(revision).fetchone(), (0,))
        self.db.execute(clear)
        self.assertEqual(self.db.execute(revision).fetchone(), (0,))
        self.db.execute(save, (1,))
        self.assertEqual(self.db.execute(revision).fetchone(), (1,))
        self.db.execute(save, (1,))
        self.assertEqual(self.db.execute(revision).fetchone(), (1,))
        self.db.execute(save, (2,))
        self.assertEqual(self.db.execute(revision).fetchone(), (2,))
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute(save, (4,))
        self.assertEqual(self.db.execute(revision).fetchone(), (2,))

        self.db.execute("SAVEPOINT clear_answer")
        self.db.execute(clear)
        self.assertEqual(self.db.execute(revision).fetchone(), (3,))
        self.db.execute("ROLLBACK TO clear_answer")
        self.db.execute("RELEASE clear_answer")
        self.assertEqual(self.db.execute(revision).fetchone(), (2,))
        self.assertEqual(
            self.db.execute("SELECT selected_option_position FROM answers WHERE exam_id = 21").fetchone(),
            (2,),
        )
        self.db.execute(clear)
        self.db.execute(clear)
        self.assertEqual(self.db.execute(revision).fetchone(), (3,))

        submit = """UPDATE attempts SET submitted_at = unixepoch(), submit_reason = 'manual'
                    WHERE exam_id = 21 AND user_id = 3"""
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute(submit.replace("submit_reason = 'manual'", "submit_reason = 'manual', answers_revision = 4"))
        self.db.execute(submit)
        self.assertEqual(self.db.execute(revision).fetchone(), (3,))
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute(submit)
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute(save, (1,))
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("UPDATE attempts SET answers_revision = 4 WHERE exam_id = 21 AND user_id = 3")
        self.assertEqual(self.db.execute(revision).fetchone(), (3,))

    def test_question_order_and_public_payload(self):
        self.db.execute("UPDATE exams SET started_at = unixepoch() WHERE id = 21")
        questions = self.db.execute(
            """SELECT position, entry_id, section_position, target_ref_id,
                      json_array_length(options_json)
               FROM exam_payload WHERE exam_id = 21 ORDER BY position"""
        ).fetchall()
        self.assertEqual(questions, [
            (1, 30, 1, "ref_1", 4), (2, 35, 1, None, 4),
            (3, 31, 1, "slot_3", 4), (4, 32, 1, None, 3), (5, 33, 1, None, 4),
        ])
        self.assertEqual(
            self.db.execute(
                "SELECT options_json FROM exam_payload WHERE exam_id = 21 AND position = 4"
            ).fetchone()[0],
            json.dumps(
                [{"position": i, "presentation": "number_only", "content": None} for i in (1, 2, 3)],
                separators=(",", ":"),
            ),
        )
        stimulus, = self.db.execute(
            "SELECT stimuli_json FROM exam_payload WHERE exam_id = 21 AND position = 1"
        ).fetchone()
        self.assertEqual(stimulus.count("その本"), 2)
        self.assertEqual(stimulus.count('"id":"ref_1"'), 1)
        self.assertIsNone(self.db.execute("SELECT * FROM exam_question_review WHERE exam_id = 21").fetchone())
        self.assertNotIn("correct_option_position", {
            row[1] for row in self.db.execute("PRAGMA table_info(exam_payload)")
        })
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.execute("INSERT INTO answers VALUES (21, 3, 4, 4)")
        self.db.execute("INSERT INTO answers VALUES (21, 3, 4, 1)")
        self.db.execute("UPDATE attempts SET submitted_at = unixepoch(), submit_reason = 'manual' WHERE exam_id = 21")
        self.db.execute("UPDATE exams SET closed_at = unixepoch() WHERE id = 21")
        self.assertEqual(self.db.execute("SELECT correct_count FROM attempt_history WHERE exam_id = 21").fetchone(), (1,))
        self.assertIsNotNone(self.db.execute(
            "SELECT transcript FROM exam_question_review WHERE exam_id = 21 AND position = 4"
        ).fetchone()[0])

    def test_invalid_target_and_stale_snapshot(self):
        self.db.execute("UPDATE questions SET target_ref_id = 'missing' WHERE id = 7")
        self.assertIsNone(self.db.execute("SELECT 1 FROM exam_inventory WHERE entry_id = 30").fetchone())
        with self.assertRaisesRegex(sqlite3.IntegrityError, "snapshot"):
            self.db.execute("UPDATE exams SET started_at = unixepoch() WHERE id = 21")
        self.db.execute("UPDATE questions SET target_ref_id = 'ref_1' WHERE id = 7")
        self.db.execute("UPDATE exams SET started_at = unixepoch() WHERE id = 21")
        old, = self.db.execute(
            "SELECT assets_json FROM exam_payload WHERE exam_id = 21 AND position = 4"
        ).fetchone()
        self.db.execute(
            """INSERT INTO assets
               SELECT 'demo-quick-v2', kind, 'next.wav', media_type, sha256, byte_size
               FROM assets WHERE id = 'demo-quick-v1'"""
        )
        self.db.execute("""UPDATE stimuli SET content_json = json_set(
            content_json, '$.blocks[0].asset_version_id', 'demo-quick-v2') WHERE entry_id = 32""")
        self.assertEqual(self.db.execute(
            "SELECT assets_json FROM exam_payload WHERE exam_id = 21 AND position = 4"
        ).fetchone(), (old,))
        with self.assertRaisesRegex(sqlite3.IntegrityError, "locked"):
            self.db.execute("DELETE FROM exam_snapshots WHERE exam_id = 21 AND entry_id = 32")
        for key, digest, size in self.db.execute(
            "SELECT storage_key, sha256, byte_size FROM assets WHERE id LIKE 'demo-%-v1'"
        ):
            data = (DIRECTORY / key).read_bytes()
            self.assertEqual((hashlib.sha256(data).hexdigest(), len(data)), (digest, size))

    def test_all_jlpt_types_accept_representative_content(self):
        types = self.db.execute(
            """SELECT t.position, t.code, t.category, min(l.jlpt_level)
               FROM jlpt_question_types AS t JOIN jlpt_level_question_types AS l
               ON l.question_type = t.code GROUP BY t.position ORDER BY t.position"""
        ).fetchall()
        self.assertEqual(len(types), 21)
        text = {"type": "text", "text": "教材"}
        image = {"type": "image", "asset_version_id": "demo-library-v1"}
        audio = {"type": "audio", "asset_version_id": "demo-quick-v1"}
        table = {"type": "table", "children": [
            {"type": "table_row", "children": [{"type": "table_cell", "children": [text]}]}
        ]}
        with self.db:
            for position, code, category, level in types:
                group = 100 + position
                self.db.execute("INSERT INTO bank_question_ids VALUES (?)", (group,))
                self.db.execute("INSERT INTO bank_question_details(id) VALUES (?)", (group,))
                prompt, stimuli, target = [text], [], None
                if category == "reading":
                    stimuli = [(None, [table])] if code == "reading_information" else [("A", [text])]
                    if code == "reading_integrated":
                        stimuli.append(("B", [text]))
                elif category == "listening":
                    prompt, stimuli = [], [(None, [audio])]
                    if code == "listening_utterance":
                        stimuli.append((None, [image]))
                elif code == "sentence_composition":
                    target = "star_1"
                    prompt = [
                        {"type": "blank", "id": "blank_1"},
                        {"type": "star", "id": target, "label": "★"},
                        {"type": "blank", "id": "blank_2"},
                        {"type": "blank", "id": "blank_3"},
                    ]
                elif code == "text_grammar":
                    target = "blank_1"
                    stimuli = [(None, [{"type": "blank", "id": target, "label": "①"}])]
                self.db.executemany(
                    "INSERT INTO stimuli VALUES (?, ?, ?, ?)",
                    ((group, i, label, json.dumps({"blocks": blocks}))
                     for i, (label, blocks) in enumerate(stimuli, 1)),
                )
                self.db.execute(
                    """INSERT INTO questions
                       (id, entry_id, position, topic_id, jlpt_level, question_type, difficulty,
                        prompt_json, target_ref_id, correct_option_position)
                       VALUES (?, ?, 1, 1, ?, ?, 1, ?, ?, 1)""",
                    (group, group, level, code, json.dumps({"blocks": prompt}), target),
                )
                if code in ("listening_quick", "listening_utterance"):
                    self.db.executemany(
                        "INSERT INTO question_options VALUES (?, ?, 'number_only', NULL)",
                        ((group, i) for i in (1, 2, 3)),
                    )
                else:
                    self.db.executemany(
                        "INSERT INTO question_options VALUES (?, ?, 'content', ?)",
                        ((group, i, json.dumps({"blocks": [image if i == 1 and code == "listening_task" else text]}))
                         for i in (1, 2, 3, 4)),
                    )
            self.assertEqual(self.db.execute(
                """SELECT r.question_type FROM exam_inventory AS r
                   JOIN exam_snapshot_source AS p ON p.entry_id = r.entry_id
                   WHERE r.entry_id > 100 AND r.jlpt_options_valid ORDER BY r.type_position"""
            ).fetchall(), [(code,) for _, code, _, _ in types])

    def create_n3_exam(self):
        # Add one N3 vocabulary group so the N3 fixture has all three timed sections.
        with self.db:
            self.db.execute("INSERT INTO bank_question_ids VALUES (40)")
            self.db.execute("INSERT INTO bank_question_details(id) VALUES (40)")
            self.db.execute(
                """INSERT INTO questions
                   (id, entry_id, position, topic_id, jlpt_level, question_type, difficulty,
                    prompt_json, correct_option_position)
                   SELECT 40, 40, 1, topic_id, 'N3', question_type, difficulty, prompt_json, correct_option_position
                   FROM questions WHERE id = 1"""
            )
            self.db.execute("INSERT INTO question_options SELECT 40, position, presentation, content_json "
                            "FROM question_options WHERE question_id = 1")
            self.db.execute(
                """INSERT INTO exams
                   (id, mode, owner_id, exam_format, jlpt_level, easy_count, medium_count,
                    hard_count, duration_seconds, created_at)
                   VALUES (40, 'practice', 3, 'jlpt', 'N3', 3, 2, 0, 8400, unixepoch() - 1810)"""
            )
    def test_generation_and_timed_sections(self):
        self.create_n3_exam()
        prepare_exam(self.db, 40)
        self.db.execute("UPDATE exams SET started_at = created_at WHERE id = 40")
        self.assertEqual(self.db.execute(
            """SELECT section_code, duration_seconds, start_offset_seconds FROM exam_section_payload
               WHERE exam_id = 40 ORDER BY position"""
        ).fetchall(), [
            ("vocabulary", 1800, 0), ("grammar_reading", 4200, 1800), ("listening", 2400, 6000),
        ])
        reading = self.db.execute(
            "SELECT section_position FROM exam_payload WHERE exam_id=40 AND question_type='reading_short' ORDER BY position"
        ).fetchall()
        self.assertGreaterEqual(len(reading), 2)
        self.assertTrue(all(position == 2 for position, in reading))
        for position in (1, 5):
            with self.assertRaisesRegex(sqlite3.IntegrityError, "active section"):
                self.db.execute("INSERT INTO answers VALUES (40, 3, ?, 1)", (position,))
        self.db.execute("INSERT INTO answers VALUES (40, 3, 2, 1)")

    def test_jlpt_rejects_wrong_option_counts_and_custom_accepts_them(self):
        self.create_n3_exam()
        prepare_exam(self.db, 40)
        for option_count in (2, 5):
            with self.subTest(option_count=option_count), self.db:
                self.db.execute("DELETE FROM question_options WHERE question_id = 40 AND position > 2")
                if option_count == 5:
                    self.db.execute("""INSERT INTO question_options
                                       SELECT 40, position, presentation, content_json
                                       FROM question_options WHERE question_id = 1 AND position > 2""")
                    self.db.execute("""INSERT INTO question_options
                                       SELECT 40, 5, presentation, content_json
                                       FROM question_options WHERE question_id = 1 AND position = 4""")
                self.assertEqual(self.db.execute(
                    "SELECT jlpt_options_valid FROM exam_inventory WHERE entry_id = 40"
                ).fetchone(), (0,))
                self.assertIsNone(self.db.execute(
                    "SELECT 1 FROM exam_question_candidates WHERE exam_id = 40 AND entry_id = 40"
                ).fetchone())
                # A manually assembled draft has the same protection as the generator.
                self.db.execute("""UPDATE exam_snapshots SET payload_json = (
                    SELECT payload_json FROM exam_snapshot_source WHERE entry_id = 40
                ) WHERE exam_id = 40 AND entry_id = 40""")
                with self.assertRaisesRegex(sqlite3.IntegrityError, "Option count"):
                    self.db.execute("UPDATE exams SET started_at = unixepoch() WHERE id = 40")
            with self.assertRaisesRegex(ValueError, "No combination"):
                prepare_exam(self.db, 40, start=True)
            self.assertIsNone(self.db.execute("SELECT started_at FROM exams WHERE id = 40").fetchone()[0])
            with self.db:
                self.db.execute("""INSERT INTO exams(id, mode, owner_id, topic_id, jlpt_level,
                                   easy_count, medium_count, hard_count, duration_seconds)
                                   VALUES (?, 'practice', 3, 1, 'N3', 1, 0, 0, 60)""",
                                (50 + option_count,))
            prepare_exam(self.db, 50 + option_count, start=True)
            self.assertEqual(self.db.execute(
                "SELECT json_array_length(options_json) FROM exam_payload WHERE exam_id = ?",
                (50 + option_count,),
            ).fetchone(), (option_count,))

    def test_start_rejects_wrong_jlpt_presentation_and_type_order(self):
        self.create_n3_exam()
        # Bảo đảm phần grammar_reading có hai dạng khác nhau dù bốc đề theo thứ tự nào.
        # Vocab, nghe và câu đọc mức 1 là ba câu easy duy nhất, hai medium được lấy
        # từ composition, reading_short và reading_information, mỗi dạng chỉ một câu.
        with self.db:
            self.db.execute("UPDATE questions SET is_active=0 WHERE entry_id IN (34,36,37)")
        prepare_exam(self.db, 40)
        self.db.execute("SAVEPOINT presentation_case")
        self.db.execute("""UPDATE question_options SET presentation='content',
            content_json='{"blocks":[{"type":"text","text":"choice"}]}'
            WHERE question_id=10 AND position=1""")
        self.db.execute("""UPDATE exam_snapshots SET payload_json=(
            SELECT payload_json FROM exam_snapshot_source WHERE entry_id=32
        ) WHERE exam_id=40 AND entry_id=32""")
        with self.assertRaisesRegex(sqlite3.IntegrityError, "Option count or presentation"):
            self.db.execute("UPDATE exams SET started_at=unixepoch() WHERE id=40")
        self.db.execute("ROLLBACK TO presentation_case")
        self.db.execute("RELEASE presentation_case")

        # Reverse two different types in one section; each snapshot stays valid.
        section, first, second = self.db.execute("""SELECT a.section_position,a.position,b.position
            FROM exam_snapshots a JOIN exam_snapshots b
              ON b.exam_id=a.exam_id AND b.section_position=a.section_position AND b.position=a.position+1
            WHERE a.exam_id=40 AND json_extract(a.payload_json,'$.question_type') <>
                  json_extract(b.payload_json,'$.question_type') LIMIT 1""").fetchone()
        self.db.execute("SAVEPOINT order_case")
        for before, after in ((first, 999), (second, first), (999, second)):
            self.db.execute("UPDATE exam_snapshots SET position=? WHERE exam_id=40 AND section_position=? AND position=?",
                            (after, section, before))
        with self.assertRaisesRegex(sqlite3.IntegrityError, "section order"):
            self.db.execute("UPDATE exams SET started_at=unixepoch() WHERE id=40")
        self.db.execute("ROLLBACK TO order_case")
        self.db.execute("RELEASE order_case")
        self.db.execute("UPDATE exams SET started_at=unixepoch() WHERE id=40")
        self.assertIsNotNone(self.db.execute("SELECT started_at FROM exams WHERE id=40").fetchone()[0])

    def test_star_requires_four_slots_in_one_ordered_array(self):
        star = {"type": "star", "id": "slot_3", "label": "★"}
        blanks = [{"type": "blank", "id": f"blank_{i}"} for i in range(1, 4)]
        for blocks in (
            [star],
            [star, *blanks[:2], {"type": "star", "id": "extra_star"}],
            [star, {"type": "paragraph", "children": blanks}],
        ):
            with self.subTest(blocks=blocks), self.db:
                self.db.execute("UPDATE questions SET prompt_json = ? WHERE id = 9",
                                (json.dumps({"blocks": blocks}),))
                self.assertIsNone(self.db.execute(
                    "SELECT 1 FROM exam_inventory WHERE entry_id = 31"
                ).fetchone())
                with self.assertRaisesRegex(sqlite3.IntegrityError, "snapshot"):
                    self.db.execute("UPDATE exams SET started_at = unixepoch() WHERE id = 21")
        with self.assertRaisesRegex(ValueError, "No combination"):
            with self.db:
                self.db.execute("UPDATE questions SET is_active=0 WHERE entry_id IN (34,36,37)")
            prepare_exam(self.db, 21, start=True)

    def test_history_work_does_not_scale_with_unrelated_snapshots(self):
        def history_work():
            ticks = []
            self.db.set_progress_handler(lambda: ticks.append(1), 100)
            try:
                self.assertEqual(self.db.execute(
                    "SELECT exam_id, correct_count FROM attempt_history WHERE user_id = 2"
                ).fetchall(), [(10, 1)])
            finally:
                self.db.set_progress_handler(None, 0)
            return len(ticks)

        before = history_work()
        self.db.executescript("""
            WITH RECURSIVE ids(id) AS (VALUES (1000) UNION ALL SELECT id + 1 FROM ids WHERE id < 1999)
            INSERT INTO exams(id, mode, owner_id, easy_count, medium_count, hard_count, duration_seconds)
            SELECT id, 'practice', 3, 100, 0, 0, 600 FROM ids;
            INSERT INTO exam_sections SELECT id, 1, 'custom', 600 FROM exams WHERE id >= 1000;
            WITH RECURSIVE positions(n) AS (VALUES (1) UNION ALL SELECT n + 1 FROM positions WHERE n < 100)
            INSERT INTO bank_question_ids SELECT 20000+n FROM positions;
            WITH RECURSIVE positions(n) AS (VALUES(1) UNION ALL SELECT n+1 FROM positions WHERE n<100)
            INSERT INTO exam_snapshots SELECT e.id, 1, n, 20000+n, p.payload_json
            FROM exams e CROSS JOIN positions CROSS JOIN (SELECT payload_json FROM exam_snapshots WHERE exam_id=10 AND position=1) p
            WHERE e.id>=1000;
        """)
        self.assertLessEqual(history_work(), before + 2)

    def test_room_cannot_be_replaced(self):
        for recursive in (0, 1):
            self.db.execute(f"PRAGMA recursive_triggers = {recursive}")
            for identity in ((10, "JP-101"), (99, "jp-101")):
                with self.assertRaises(sqlite3.IntegrityError):
                    self.db.execute(
                        """INSERT OR REPLACE INTO exams
                           (id, mode, room_code, owner_id, easy_count, medium_count,
                            hard_count, duration_seconds)
                           VALUES (?, 'room', ?, 1, 1, 1, 1, 600)""",
                        identity,
                    )
        self.assertEqual(self.db.execute(
            "SELECT correct_count FROM room_results WHERE exam_id = 10 ORDER BY correct_count"
        ).fetchall(), [(1,), (3,)])
        self.assertEqual(self.db.execute("PRAGMA foreign_key_check").fetchall(), [])

    def test_by_type_room_counts_single_questions_and_scores_actual_questions(self):
        self.assertEqual(self.db.execute(
            "SELECT status, question_count FROM room_list WHERE exam_id = 12"
        ).fetchone(), ("waiting", None))
        with self.db:
            self.db.execute("UPDATE questions SET is_active=0 WHERE entry_id IN (34,36,37)")
        self.assertEqual(prepare_exam(self.db, 12, start=True), 3)
        self.assertEqual(self.db.execute(
            "SELECT status, question_count FROM room_list WHERE exam_id = 12"
        ).fetchone(), ("running", 3))
        self.assertEqual(self.db.execute(
            """SELECT entry_id, count(*), min(section_position), max(section_position)
               FROM exam_questions WHERE exam_id = 12 GROUP BY entry_id ORDER BY entry_id"""
        ).fetchall(), [(30, 1, 1, 1), (31, 1, 1, 1), (35, 1, 1, 1)])
        self.assertEqual(self.db.execute(
            "SELECT target_ref_id FROM exam_payload WHERE exam_id = 12 AND question_type = 'reading_short' "
            "AND target_ref_id IS NOT NULL"
        ).fetchall(), [("ref_1",)])
        self.db.execute(
            """INSERT INTO answers(exam_id, user_id, position, selected_option_position)
               SELECT exam_id, 1, position, correct_option_position FROM exam_questions WHERE exam_id = 12"""
        )
        self.db.execute("UPDATE exams SET closed_at = unixepoch() WHERE id = 12")
        self.assertEqual(self.db.execute(
            "SELECT correct_count, question_count FROM room_results WHERE exam_id = 12"
        ).fetchone(), (3, 3))
        for statement in (
            "UPDATE exam_type_quotas SET quantity = 2 WHERE exam_id = 12",
            "UPDATE exams SET published_question_count = 6 WHERE id = 12",
        ):
            with self.assertRaises(sqlite3.IntegrityError):
                self.db.execute(statement)

    def test_fixed_and_any_difficulty_quotas_do_not_reuse_a_question(self):
        with self.db:
            self.db.execute("UPDATE exam_type_quotas SET difficulty = NULL WHERE exam_id = 12 AND difficulty = 3 AND question_type='reading_short'")
            self.db.execute("UPDATE questions SET is_active=0 WHERE entry_id IN (35,36,37)")
            self.db.execute("UPDATE questions SET difficulty=2 WHERE entry_id=34")
            self.db.execute("INSERT INTO exam_type_quotas VALUES (12, 'listening_quick', 1, 1)")
        self.assertEqual(prepare_exam(self.db, 12), 4)
        self.assertEqual(self.db.execute(
            "SELECT entry_id FROM exam_snapshots WHERE exam_id = 12 ORDER BY entry_id"
        ).fetchall(), [(30,), (31,), (32,), (34,)])
        with self.assertRaisesRegex(sqlite3.IntegrityError, "exceed.*inventory"), self.db:
            self.db.execute("UPDATE exam_type_quotas SET difficulty = 4 WHERE exam_id = 12 AND difficulty IS NULL")
        with self.db:
            self.db.execute("UPDATE questions SET difficulty=4 WHERE entry_id=34")
            self.db.execute("UPDATE exam_type_quotas SET difficulty = 4 WHERE exam_id = 12 AND difficulty IS NULL")
            self.db.execute("UPDATE questions SET difficulty=5 WHERE entry_id IN (34,35,36,37)")
        with self.assertRaisesRegex(sqlite3.IntegrityError, "exceed.*inventory"), self.db:
            self.db.execute("UPDATE exams SET started_at = unixepoch() WHERE id = 12")
        with self.assertRaisesRegex(ValueError, "reading_short.*difficulty 4.*need 1, available 0"):
            prepare_exam(self.db, 12, start=True)
        self.assertEqual(self.db.execute(
            "SELECT count(*) FROM exam_snapshots WHERE exam_id = 12"
        ).fetchone(), (4,))

    def test_start_checks_selected_question_counts_types_and_metadata(self):
        prepare_exam(self.db, 12)
        for replacement in (False, True):
            with self.subTest(replace_type=replacement):
                self.db.execute("SAVEPOINT quota_case")
                self.db.execute("DELETE FROM exam_type_quotas WHERE exam_id=12 AND question_type='sentence_composition'")
                if replacement:
                    self.db.execute("INSERT INTO exam_type_quotas VALUES (12,'listening_quick',1,1)")
                with self.assertRaisesRegex(sqlite3.IntegrityError, "per-type quotas"):
                    self.db.execute("UPDATE exams SET started_at=unixepoch() WHERE id=12")
                self.db.execute("ROLLBACK TO quota_case")
                self.db.execute("RELEASE quota_case")
        self.db.commit()
        with self.db:
            self.db.execute("UPDATE exam_type_quotas SET difficulty=NULL WHERE exam_id=12 AND difficulty=3 AND question_type='reading_short'")
            self.db.execute("UPDATE bank_question_details SET difficulty=NULL WHERE id=34")
        self.assertEqual(prepare_exam(self.db, 12, start=True), 3)
        self.assertEqual(self.db.execute("SELECT question_count FROM room_list WHERE exam_id=12").fetchone(), (3,))

    def test_type_quotas_require_a_valid_level_and_difficulty(self):
        self.assertIsNone(self.db.execute(
            "SELECT 1 FROM exam_available_types WHERE exam_id = 12 AND question_type = 'word_formation'"
        ).fetchone())
        with self.assertRaisesRegex(sqlite3.IntegrityError, "unavailable"):
            self.db.execute("INSERT INTO exam_type_quotas VALUES (12, 'word_formation', 3, 1)")
        for difficulty in (0, 6):
            with self.assertRaises(sqlite3.IntegrityError):
                self.db.execute("INSERT INTO exam_type_quotas VALUES (12, 'kanji_reading', ?, 1)", (difficulty,))
            with self.assertRaises(sqlite3.IntegrityError):
                self.db.execute("UPDATE questions SET difficulty = ? WHERE id = 9", (difficulty,))
            with self.assertRaises(sqlite3.IntegrityError):
                self.db.execute("UPDATE bank_question_details SET difficulty = ? WHERE id = 30", (difficulty,))

    def test_available_types_count_only_eligible_inventory(self):
        with self.db:
            self.db.executemany(
                """INSERT INTO exams(id,mode,owner_id,jlpt_level,topic_id,selection_mode,duration_seconds)
                   VALUES (?,'practice',3,?,?,'by_type',300)""",
                [(50, "N3", 3), (51, "N3", 1), (52, "N2", 3), (53, "N5", 1)],
            )

        def stock(exam_id):
            return self.db.execute(
                """SELECT question_type,selection_unit,available_count,
                          level_1_count,level_2_count,level_3_count,level_4_count,level_5_count,unrated_count
                   FROM exam_available_types WHERE exam_id=? ORDER BY question_type""", (exam_id,),
            ).fetchall()

        self.assertEqual(stock(50), [
            ("reading_information", "question", 1, 0, 0, 1, 0, 0, 0),
            ("reading_short", "question", 5, 2, 0, 2, 0, 1, 0),
        ])
        self.assertEqual(stock(51), [])
        self.assertEqual(stock(52), [])
        self.assertEqual(stock(53), [("kanji_reading", "question", 1, 1, 0, 0, 0, 0, 0)])
        with self.db:
            self.db.execute("UPDATE questions SET target_ref_id='missing' WHERE id=7")
        self.assertEqual(stock(50)[1], ("reading_short", "question", 4, 1, 0, 2, 0, 1, 0))
        with self.db:
            self.db.execute("UPDATE questions SET target_ref_id='ref_1' WHERE id=7")
            self.db.execute("UPDATE questions SET is_active = 0 WHERE id = 7")
            self.db.execute("UPDATE bank_question_details SET is_active = 0 WHERE id = 33")
        self.assertEqual(stock(50), [("reading_short", "question", 4, 1, 0, 2, 0, 1, 0)])

    def test_quota_configuration_reports_shortage_without_losing_previous_plan(self):
        for difficulty, quantity, message in (
            (1, 3, "difficulty 1, question.*need 3, available 2"),
            (4, 1, "difficulty 4, question.*need 1, available 0"),
            (None, 5, "any difficulty, question.*need 5, available 4"),
        ):
            with self.subTest(difficulty=difficulty, quantity=quantity):
                quotas = [("reading_short", difficulty, quantity)]
                if difficulty is None:
                    quotas.append(("reading_short", 1, 1))
                with self.assertRaisesRegex(ValueError, "reading_short.*" + message):
                    replace_type_quotas(self.db, 12, quotas)
        self.assertEqual(self.db.execute(
            "SELECT count(*) FROM exam_type_quotas WHERE exam_id=12"
        ).fetchone(), (3,))
        with self.assertRaisesRegex(sqlite3.IntegrityError, "exceed.*inventory"), self.db:
            self.db.execute("INSERT INTO exam_type_quotas VALUES (12,'reading_short',NULL,4)")
        self.assertEqual(replace_type_quotas(self.db, 12, [("reading_short", None, 2)]), 1)
        self.assertEqual(prepare_exam(self.db, 12, start=True), 2)
        self.assertEqual(self.db.execute("SELECT question_count FROM exams WHERE id=12").fetchone(), (2,))

    def test_total_selector_scales_with_large_singleton_pools(self):
        # Filling 25 slots at each of five levels in three sections previously filled a large state grid.
        candidates = [
            (section, (section - 1) * 500 + level * 100 + offset, 1,
             level+1)
            for section in range(1, 4) for level in range(5) for offset in range(100)
        ]
        chosen = select_questions(candidates, (25, 25, 25, 25, 25), 3)
        self.assertEqual(len({group for _, group, _ in chosen}), 125)
        self.assertEqual({section for section, _, _ in chosen}, {1, 2, 3})
        self.assertEqual(
            [sum(group % 500 // 100 == level for _, group, _ in chosen) for level in range(5)],
            [25] * 5,
        )


if __name__ == "__main__":
    unittest.main()
