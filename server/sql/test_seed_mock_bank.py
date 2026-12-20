"""Functional checks for additive mock-bank seeding on an existing database."""

from contextlib import closing
import hashlib
import json
from pathlib import Path
import sqlite3
import tempfile
import unittest
from unittest.mock import patch

import seed_mock_bank as bank


class MockBankSeedTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.database = Path(self.folder.name) / "existing.sqlite"
        self.media = Path(self.folder.name) / "media"
        with closing(sqlite3.connect(self.database)) as connection:
            connection.executescript((bank.SQL_DIR / "schema.sql").read_text(encoding="utf-8"))
            connection.executescript((bank.SQL_DIR / "demo.sql").read_text(encoding="utf-8"))

    def snapshot(self, tables):
        with closing(sqlite3.connect(self.database)) as connection:
            return {table: connection.execute(f"SELECT * FROM {table} ORDER BY 1").fetchall() for table in tables}

    def test_additive_repeatable_eligible_inventory_and_real_media(self):
        before = self.snapshot(("users", "user_sessions", "exams", "attempts", "answers", "question_groups", "questions"))
        with patch.object(bank, "TOPICS", bank.TOPICS[:2]):
            result = bank.seed(self.database, self.media, progress=lambda *args, **kwargs: None)
            self.assertEqual(result["created_groups"], 2 * 83 * 5 * 2)
            self.assertGreater(result["created_questions"], result["created_groups"])
            seeded = self.snapshot(("topics", "question_groups", "questions", "question_options", "assets"))
            repeated = bank.seed(self.database, self.media, progress=lambda *args, **kwargs: None)
            self.assertEqual(repeated["created_groups"], 0)
            self.assertEqual(repeated["skipped_groups"], result["created_groups"])
            self.assertEqual(self.snapshot(seeded), seeded)
        after = self.snapshot(before)
        for table in ("users", "user_sessions", "exams", "attempts", "answers"):
            self.assertEqual(after[table], before[table])
        for table in ("question_groups", "questions"):
            self.assertEqual(after[table][:len(before[table])], before[table])
        with closing(sqlite3.connect(self.database)) as connection:
            minimum = max(row[0] for row in before["question_groups"])
            eligible = connection.execute("SELECT count(*) FROM bank_ready_groups WHERE group_id>? AND jlpt_options_valid", (minimum,)).fetchone()[0]
            self.assertEqual(eligible, result["created_groups"])
            self.assertEqual(connection.execute("SELECT count(*) FROM (SELECT DISTINCT jlpt_level,question_type,difficulty FROM questions WHERE group_id>?)", (minimum,)).fetchone()[0], 83 * 5)
            sizes = {row[0] for row in connection.execute("SELECT question_count FROM bank_ready_groups WHERE group_id>?", (minimum,))}
            self.assertEqual(sizes, {1, 2, 3})
            for key, digest, size in connection.execute("SELECT storage_key,sha256,byte_size FROM assets WHERE id LIKE 'mock-v1-%'"):
                data = (self.media / key).read_bytes()
                self.assertEqual((hashlib.sha256(data).hexdigest(), len(data)), (digest, size))
            self.assertEqual(connection.execute("PRAGMA foreign_key_check").fetchall(), [])

    def test_failed_run_rolls_back_database_and_rejects_wrong_version(self):
        tables = ("topics", "assets", "users", "exams", "question_groups", "questions", "question_options")
        before = self.snapshot(tables)
        insert = bank.insert_group
        calls = 0

        def interrupt(*args, **kwargs):
            nonlocal calls
            calls += 1
            if calls == 3:
                raise ValueError("fixture interruption")
            return insert(*args, **kwargs)

        with patch.object(bank, "insert_group", interrupt):
            with self.assertRaisesRegex(ValueError, "fixture interruption"):
                bank.seed(self.database, self.media, progress=lambda *args, **kwargs: None)
        self.assertEqual(self.snapshot(tables), before)

        with closing(sqlite3.connect(self.database)) as connection:
            connection.execute("PRAGMA user_version=5")
        with self.assertRaisesRegex(ValueError, "version 6"):
            bank.seed(self.database, self.media)
        self.assertEqual(self.snapshot(tables), before)

    def test_legacy_views_refresh_without_changing_payloads_or_historical_data(self):
        with closing(sqlite3.connect(self.database)) as connection:
            connection.execute("PRAGMA foreign_keys=ON")
            for index, (kind, source) in enumerate((("image", "instructions"), ("audio", "stimulus"), ("image", "prompt"), ("audio", "option")), 1):
                connection.execute("INSERT INTO assets VALUES (?,?,?,?,?,?)", (f"source-{source}", kind, f"fixture-{source}", f"{kind}/mock", "a" * 64, index))
            node = lambda source, kind: {"type": kind, "asset_version_id": f"source-{source}"}
            connection.execute("INSERT INTO question_groups(id,instructions_json) VALUES (1000,?)", (bank.document([node("instructions", "image")]),))
            connection.execute("INSERT INTO stimuli VALUES (1000,1,NULL,?)", (bank.document([node("stimulus", "audio")]),))
            connection.execute("""INSERT INTO questions(id,group_id,position,topic_id,jlpt_level,question_type,difficulty,prompt_json,correct_option_position)
                VALUES (1000,1000,1,1,'N5','kanji_reading',1,?,1)""", (bank.document([node("prompt", "image")]),))
            for position in range(1, 5):
                connection.execute("INSERT INTO question_options VALUES (1000,?,'content',?)", (position, bank.document([node("option", "audio")] if position == 1 else [bank.text("選択肢")])) )
            connection.commit()
            ready, payload = (connection.execute("SELECT sql FROM sqlite_schema WHERE name=?", (name,)).fetchone()[0] for name in ("bank_ready_groups", "bank_group_payloads"))
            ready = ready.replace("n.group_id = q.group_id AND n.question_id", "n.question_id")
            start = payload.index("SELECT json_extract(node, '$.asset_version_id')")
            end = payload.index("\n        ) ORDER BY a.id", start)
            payload = payload[:start] + "SELECT n.asset_id FROM bank_group_nodes AS n WHERE n.group_id = g.group_id AND n.node_type IN ('image', 'audio')" + payload[end:]
            for name, statement in (("bank_ready_groups", ready), ("bank_group_payloads", payload)):
                connection.execute(f"DROP VIEW {name}")
                connection.execute(statement)
            trigger = connection.execute("SELECT sql FROM sqlite_schema WHERE name='exams_validate_start'").fetchone()[0]
            legacy_start = trigger[:trigger.index("    SELECT RAISE(ABORT, 'Option count")]
            legacy_start += """    SELECT RAISE(ABORT, 'Option count or presentation does not match JLPT question type')
    WHERE NEW.exam_format = 'jlpt' AND EXISTS (
        SELECT 1 FROM exam_groups AS g JOIN bank_ready_groups AS b ON b.group_id = g.group_id
        WHERE g.exam_id = OLD.id AND NOT b.jlpt_options_valid
    );
    SELECT RAISE(ABORT, 'JLPT question types must follow section order')
    WHERE NEW.exam_format = 'jlpt' AND EXISTS (
        SELECT 1 FROM (
            SELECT b.type_position, lag(b.type_position) OVER (
                PARTITION BY g.section_position ORDER BY g.position
            ) AS previous_type
            FROM exam_groups AS g JOIN bank_ready_groups AS b ON b.group_id = g.group_id
            WHERE g.exam_id = OLD.id
        ) WHERE type_position < previous_type
    );
END"""
            connection.execute("DROP TRIGGER exams_validate_start")
            connection.execute(legacy_start)
            raw_before = dict(connection.execute("SELECT group_id,payload_json FROM bank_group_payloads"))
            before = {key: json.loads(value) for key, value in raw_before.items()}
            historical = connection.execute("SELECT * FROM exam_groups").fetchall()
            self.assertEqual(set(bank.refresh_bank_views(connection)), {"bank_ready_groups", "bank_group_payloads", "exams_validate_start"})
            self.assertEqual(connection.execute("SELECT sql FROM sqlite_schema WHERE name='exams_validate_start'").fetchone()[0], trigger)
            raw_after = dict(connection.execute("SELECT group_id,payload_json FROM bank_group_payloads"))
            self.assertEqual(raw_after, raw_before)
            after = {key: json.loads(value) for key, value in raw_after.items()}
            self.assertEqual(after, before)
            self.assertEqual({asset["id"] for asset in after[1000]["assets"]}, {"source-instructions", "source-stimulus", "source-prompt", "source-option"})
            self.assertEqual(connection.execute("SELECT * FROM exam_groups").fetchall(), historical)
            self.assertEqual(connection.execute("PRAGMA user_version").fetchone()[0], 6)
            self.assertEqual(bank.refresh_bank_views(connection), [])


if __name__ == "__main__":
    unittest.main()
