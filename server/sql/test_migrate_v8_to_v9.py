"""Migration regression tests: preserve records, fail atomically, and rerun safely."""

from contextlib import closing
from pathlib import Path
import sqlite3
import tempfile
import unittest

from init_db import initialize
from generate_exam import prepare_exam
from migrate_v8_to_v9 import migrate


class MigrationTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.path = Path(folder.name) / "test.sqlite"
        initialize(self.path, True)
        with closing(sqlite3.connect(self.path)) as db:
            db.executescript("""
                INSERT INTO users VALUES(1,'learner','Learner','fixture-hash','user');
                INSERT INTO exams(id,mode,owner_id,easy_count,duration_seconds)
                VALUES(1,'practice',1,1,600);
            """)
            prepare_exam(db, 1, start=True)
            with db:
                db.execute("INSERT INTO answers VALUES(1,1,1,1)")
                db.execute("UPDATE attempts SET submitted_at=unixepoch(),submit_reason='manual' WHERE exam_id=1")
            db.executescript("""
                CREATE TABLE jlpt_test_sections(jlpt_level,position,section_code,duration_seconds);
                INSERT INTO jlpt_test_sections VALUES('N3',1,'vocabulary',1800);
                CREATE VIEW jlpt_section_categories AS SELECT 'vocabulary' AS category;
                PRAGMA user_version=8;
            """)

    def records(self, db):
        names = [row[0] for row in db.execute(
            "SELECT name FROM sqlite_schema WHERE type='table' AND name<>'jlpt_test_sections' ORDER BY name"
        )]
        return {name: db.execute(f'SELECT * FROM "{name}" ORDER BY rowid').fetchall() for name in names}

    def test_preserves_all_records_and_history_and_keeps_backup(self):
        with closing(sqlite3.connect(self.path)) as db:
            before = self.records(db)
            result = db.execute("SELECT * FROM attempt_history").fetchall()
        backup = migrate(self.path)
        self.assertTrue(backup.is_file())
        with closing(sqlite3.connect(backup)) as saved:
            self.assertEqual(saved.execute("PRAGMA user_version").fetchone(), (8,))
            self.assertEqual(self.records(saved), before)
        with closing(sqlite3.connect(self.path)) as db:
            self.assertEqual(db.execute("PRAGMA user_version").fetchone(), (9,))
            self.assertEqual(len(self.records(db)), 18)
            self.assertEqual(self.records(db), before)
            self.assertEqual(db.execute("SELECT * FROM attempt_history").fetchall(), result)
            self.assertIsNone(db.execute("SELECT name FROM sqlite_schema WHERE name='jlpt_test_sections'").fetchone())
        self.assertIsNone(migrate(self.path))

    def test_dependent_local_view_rolls_back_instead_of_leaving_invalid_schema(self):
        with closing(sqlite3.connect(self.path)) as db:
            db.execute("CREATE VIEW local_catalog_view AS SELECT * FROM jlpt_test_sections")
            db.commit()
            before = self.records(db)
        with self.assertRaises(sqlite3.OperationalError):
            migrate(self.path)
        with closing(sqlite3.connect(self.path)) as db:
            self.assertEqual(db.execute("PRAGMA user_version").fetchone(), (8,))
            self.assertEqual(db.execute("SELECT count(*) FROM jlpt_test_sections").fetchone(), (1,))
            self.assertEqual(self.records(db), before)

    def test_wrong_version_is_rejected_before_creating_backup(self):
        with closing(sqlite3.connect(self.path)) as db:
            db.execute("PRAGMA user_version=7")
        with self.assertRaisesRegex(ValueError, "Expected database version 8"):
            migrate(self.path)
        self.assertFalse((self.path.parent / "backups").exists())


if __name__ == "__main__":
    unittest.main()
