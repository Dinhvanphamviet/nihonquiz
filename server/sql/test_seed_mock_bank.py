"""Kiểm tra seed trực tiếp câu đơn, giới hạn kho và rollback trên schema mới."""
from contextlib import closing
from pathlib import Path
import sqlite3
import tempfile
import unittest
from unittest.mock import patch

import seed_mock_bank as bank
from init_db import initialize


class MockBankSeedTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.database = Path(folder.name) / "bank.sqlite"
        self.media = Path(folder.name) / "media"
        initialize(self.database, False)

    def seed(self, **kwargs):
        return bank.seed(self.database, self.media, progress=lambda *a, **k: None, **kwargs)

    def test_default_covers_all_types_levels_and_difficulties_without_groups(self):
        result = self.seed()
        self.assertEqual(result['created_questions'], 1050)
        with closing(sqlite3.connect(self.database)) as db:
            self.assertEqual(dict(db.execute("SELECT question_type,count(*) FROM questions GROUP BY question_type")),
                             {code: 50 for code in bank.TYPE_NAMES})
            self.assertEqual(db.execute("SELECT count(*) FROM (SELECT DISTINCT jlpt_level,question_type,difficulty FROM questions)").fetchone(), (415,))
            self.assertEqual(db.execute("SELECT count(*) FROM bank_ready_questions WHERE jlpt_options_valid=1").fetchone(), (1050,))
            self.assertIsNone(db.execute("PRAGMA foreign_key_check").fetchone())
            self.assertIsNone(db.execute("SELECT 1 FROM sqlite_schema WHERE name='question_groups'").fetchone())
            self.assertEqual(db.execute("SELECT count(*) FROM exams").fetchone(), (0,))
        self.assertEqual(self.seed()['created_questions'], 0)

    def test_custom_edits_and_disabled_questions_count_toward_cap(self):
        self.seed()
        with closing(sqlite3.connect(self.database)) as db, db:
            db.execute("UPDATE bank_question_details SET is_active=0,instructions_json=? WHERE id=1", ('{"blocks":[]}',))
            before = db.execute("SELECT * FROM questions WHERE entry_id=1").fetchone()
        # Tắt câu không được khiến seeder tự bù/xóa nội dung đã sửa.
        self.assertEqual(self.seed()['created_questions'], 0)
        with closing(sqlite3.connect(self.database)) as db:
            self.assertEqual(db.execute("SELECT * FROM questions WHERE entry_id=1").fetchone(), before)
            self.assertEqual(db.execute("SELECT is_active FROM bank_question_details WHERE id=1").fetchone(), (0,))

    def test_explicit_cell_count_is_single_question_and_repeatable(self):
        self.assertEqual(self.seed(questions_per_cell=1)['created_questions'], 415)
        self.assertEqual(self.seed(questions_per_cell=1)['created_questions'], 0)
        with closing(sqlite3.connect(self.database)) as db:
            self.assertEqual(db.execute("SELECT count(*) FROM questions WHERE position<>1").fetchone(), (0,))

    def test_failure_rolls_back_stock_and_preserves_accounts(self):
        with closing(sqlite3.connect(self.database)) as db, db:
            db.execute("INSERT INTO users(username,display_name,password_hash) VALUES('kept','Kept','disabled-test-account')")
        with patch.object(bank, 'insert_question', side_effect=ValueError('test failure')):
            with self.assertRaisesRegex(ValueError, 'test failure'):
                self.seed()
        with closing(sqlite3.connect(self.database)) as db:
            self.assertEqual(db.execute("SELECT count(*) FROM questions").fetchone(), (0,))
            self.assertEqual(db.execute("SELECT count(*) FROM assets").fetchone(), (0,))
            self.assertEqual(db.execute("SELECT username FROM users").fetchone(), ('kept',))

    def test_old_schema_and_invalid_counts_are_rejected_without_changes(self):
        for count in (0, 101):
            with self.assertRaises(ValueError):
                self.seed(questions_per_cell=count)
        with closing(sqlite3.connect(self.database)) as db, db:
            db.execute("PRAGMA user_version=7")
        with self.assertRaisesRegex(ValueError, 'single-question schema-9'):
            self.seed()


if __name__ == '__main__':
    unittest.main()
