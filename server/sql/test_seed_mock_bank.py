"""Functional checks for additive mock-bank seeding on an existing database."""

from contextlib import closing
import hashlib
import json
from pathlib import Path
import sqlite3
import subprocess
import sys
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

    def test_default_fills_each_type_to_fifty_including_existing_demo_and_repeats_without_growth(self):
        protected = self.snapshot(('users', 'user_sessions', 'exams', 'exam_groups', 'attempts', 'answers'))
        old = self.snapshot(('questions', 'question_groups', 'question_options', 'stimuli'))
        result = bank.seed(self.database, self.media, progress=lambda *a, **k: None)
        self.assertEqual(result['questions_per_type'], 50)
        with closing(sqlite3.connect(self.database)) as db:
            counts = dict(db.execute('SELECT question_type,count(*) FROM questions WHERE question_type IS NOT NULL GROUP BY question_type'))
            self.assertEqual(counts, {code: 50 for code in bank.TYPE_NAMES})
            self.assertEqual(db.execute('SELECT count(*) FROM (SELECT DISTINCT jlpt_level,question_type,difficulty FROM questions WHERE question_type IS NOT NULL)').fetchone()[0], 83 * 5)
            first_new = max(row[0] for row in old['question_groups'])
            new_ready = db.execute('SELECT count(*) FROM bank_ready_groups WHERE group_id>? AND jlpt_options_valid', (first_new,)).fetchone()[0]
            self.assertEqual(new_ready, result['created_groups'])
            self.assertEqual(db.execute('PRAGMA foreign_key_check').fetchall(), [])
        for table, rows in old.items():
            after = self.snapshot((table,))[table]
            self.assertEqual(after[:len(rows)], rows, table)
        tables = ('topics', 'questions', 'question_groups', 'question_options', 'stimuli', 'assets')
        once = self.snapshot(tables)
        repeated = bank.seed(self.database, self.media, progress=lambda *a, **k: None)
        self.assertEqual((repeated['created_groups'], repeated['created_questions']), (0, 0))
        self.assertEqual(self.snapshot(tables), once)
        self.assertEqual(self.snapshot(protected), protected)

    def test_default_empty_database_has_exactly_1050_questions(self):
        database = Path(self.folder.name) / 'empty.sqlite'
        with closing(sqlite3.connect(database)) as db:
            db.executescript((bank.SQL_DIR / 'schema.sql').read_text(encoding='utf-8'))
        result = bank.seed(database, self.media, progress=lambda *a, **k: None)
        self.assertEqual(result['created_questions'], 1050)
        with closing(sqlite3.connect(database)) as db:
            self.assertEqual(dict(db.execute('SELECT question_type,count(*) FROM questions GROUP BY question_type')),
                             {code: 50 for code in bank.TYPE_NAMES})
            self.assertEqual(db.execute('PRAGMA integrity_check').fetchall(), [('ok',)])

    def test_cli_defaults_to_fifty_and_repeated_run_creates_no_questions(self):
        command = [sys.executable, '-B', str(bank.SQL_DIR / 'seed_mock_bank.py'),
                   str(self.database), '--media-root', str(self.media)]
        for attempt in range(2):
            output = subprocess.run(command, check=True, capture_output=True, text=True, encoding='utf-8')
            result = json.loads(output.stdout[output.stdout.index('{'):])
            self.assertEqual(result['questions_per_type'], 50)
            if attempt:
                self.assertEqual(result['created_questions'], 0)
            with closing(sqlite3.connect(self.database)) as db:
                self.assertEqual(dict(db.execute('SELECT question_type,count(*) FROM questions WHERE question_type IS NOT NULL GROUP BY question_type')),
                                 {code: 50 for code in bank.TYPE_NAMES})

    def test_default_counts_custom_inactive_and_sparse_old_markers_instead_of_restoring_deleted_templates(self):
        bank.seed(self.database, self.media, progress=lambda *a, **k: None)
        with closing(sqlite3.connect(self.database)) as db, db:
            db.execute('PRAGMA foreign_keys=ON')
            db.execute('PRAGMA defer_foreign_keys=ON')
            ids = db.execute("SELECT q.id,q.group_id FROM questions q JOIN question_groups g ON g.id=q.group_id WHERE q.question_type='kanji_reading' AND g.instructions_json LIKE ? ORDER BY q.id", ('%' + bank.PREFIX + '%',)).fetchall()
            for question_id, group_id in ids[1:15:2]:
                db.execute('DELETE FROM question_options WHERE question_id=?', (question_id,))
                db.execute('DELETE FROM questions WHERE id=?', (question_id,))
                db.execute('DELETE FROM stimuli WHERE group_id=?', (group_id,))
                db.execute('DELETE FROM question_groups WHERE id=?', (group_id,))
            db.execute('UPDATE question_groups SET instructions_json=?,is_active=0 WHERE id=?',
                       (bank.document([bank.text('Câu tự nhập')]), ids[0][1]))
            db.execute('UPDATE questions SET is_active=0 WHERE id=?', (ids[0][0],))
        result = bank.seed(self.database, self.media, progress=lambda *a, **k: None)
        self.assertEqual(result['created_questions'], 7)
        with closing(sqlite3.connect(self.database)) as db:
            self.assertEqual(db.execute("SELECT count(*) FROM questions WHERE question_type='kanji_reading'").fetchone()[0], 50)
            self.assertEqual(db.execute('SELECT is_active FROM questions WHERE id=?', (ids[0][0],)).fetchone()[0], 0)
            self.assertIn('Câu tự nhập', db.execute('SELECT instructions_json FROM question_groups WHERE id=?', (ids[0][1],)).fetchone()[0])
        self.assertEqual(bank.seed(self.database, self.media, progress=lambda *a, **k: None)['created_questions'], 0)

    def test_default_preserves_large_existing_inventory_and_only_fills_types_below_fifty(self):
        bank.seed(self.database, self.media, groups_per_cell=2, progress=lambda *a, **k: None)
        before = self.snapshot(('questions', 'question_groups', 'question_options', 'stimuli', 'exam_groups', 'attempts', 'answers'))
        with closing(sqlite3.connect(self.database)) as db:
            counts = dict(db.execute('SELECT question_type,count(*) FROM questions GROUP BY question_type'))
        bank.seed(self.database, self.media, progress=lambda *a, **k: None)
        with closing(sqlite3.connect(self.database)) as db:
            self.assertEqual(dict(db.execute('SELECT question_type,count(*) FROM questions GROUP BY question_type')),
                             {code: max(50, count) if code is not None else count for code, count in counts.items()})
        for table, rows in before.items():
            self.assertEqual(self.snapshot((table,))[table][:len(rows)], rows, table)

    def test_additive_repeatable_eligible_inventory_and_real_media(self):
        before = self.snapshot(("users", "user_sessions", "exams", "attempts", "answers", "question_groups", "questions"))
        result = bank.seed(self.database, self.media, groups_per_cell=2, progress=lambda *args, **kwargs: None)
        self.assertEqual(result["created_groups"], 83 * 5 * 2)
        self.assertGreater(result["created_questions"], result["created_groups"])
        seeded = self.snapshot(("topics", "question_groups", "questions", "question_options", "assets"))
        repeated = bank.seed(self.database, self.media, groups_per_cell=2, progress=lambda *args, **kwargs: None)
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
            self.assertEqual(connection.execute("""SELECT count(*) FROM questions q JOIN topics p ON p.id=q.topic_id
                JOIN jlpt_question_types t ON t.code=q.question_type WHERE q.group_id>? AND p.name <>
                CASE t.category WHEN 'vocabulary' THEN 'Từ vựng' WHEN 'grammar' THEN 'Ngữ pháp'
                WHEN 'reading' THEN 'Đọc hiểu' WHEN 'listening' THEN 'Nghe hiểu' END""", (minimum,)).fetchone()[0], 0)
            self.assertEqual(connection.execute('SELECT name FROM topics ORDER BY id').fetchall(), [(name,) for name in bank.TOPICS])
            sizes = {row[0] for row in connection.execute("SELECT question_count FROM bank_ready_groups WHERE group_id>?", (minimum,))}
            self.assertEqual(sizes, {1, 2, 3})
            for key, digest, size in connection.execute("SELECT storage_key,sha256,byte_size FROM assets WHERE id LIKE 'mock-v1-%'"):
                data = (self.media / key).read_bytes()
                self.assertEqual((hashlib.sha256(data).hexdigest(), len(data)), (digest, size))
            self.assertEqual(connection.execute("PRAGMA foreign_key_check").fetchall(), [])

    def legacy_fixture(self):
        database=Path(self.folder.name)/'legacy.sqlite'
        with closing(sqlite3.connect(database)) as db, db:
            db.executescript((bank.SQL_DIR/'schema.sql').read_text(encoding='utf-8'))
            db.execute('PRAGMA foreign_keys=ON')
            db.execute("INSERT INTO users(id,username,display_name,password_hash) VALUES(1,'keeper','Keeper','test')")
            assets={'image':bank.install_asset(db,self.media,'library-hours-v1.png','image','image/png'),
                    'audio':bank.install_asset(db,self.media,'quick-response-v1.wav','audio','audio/wav')}
            for topic_id,name in enumerate(bank.LEGACY_TOPICS,1):
                db.execute('INSERT INTO topics(id,name) VALUES(?,?)',(topic_id,name))
                for code in ('kanji_reading','grammar_form','reading_short','listening_quick'):
                    category,count,unit=db.execute('SELECT category,option_count,selection_unit FROM jlpt_question_types WHERE code=?',(code,)).fetchone()
                    for serial in (1,2):
                        bank.insert_group(db,topic_id,name,'N5',code,category,count,unit,1,serial,assets)
            db.commit()
            db.execute("INSERT INTO exams(id,mode,owner_id,topic_id,jlpt_level,easy_count,duration_seconds) VALUES(1,'practice',1,10,'N5',1,300)")
            db.commit()
            from generate_exam import prepare_exam
            prepare_exam(db,1,start=True)
        return database

    def test_legacy_normalization_keeps_exam_snapshot_and_fills_exact_four_categories(self):
        database=self.legacy_fixture()
        with closing(sqlite3.connect(database)) as db:
            before={t:db.execute(f'SELECT * FROM {t} ORDER BY 1').fetchall() for t in ('users','exams','exam_groups','exam_sections','attempts','answers','assets')}
            original_ids=db.execute('SELECT id FROM question_groups ORDER BY id').fetchall()
        result=bank.seed(database,self.media,groups_per_cell=24,normalize_legacy_topics=True,progress=lambda *a,**k:None)
        self.assertEqual(result['normalized_groups'],96)
        self.assertTrue(Path(result['backup']).is_file())
        with closing(sqlite3.connect(result['backup'])) as db:
            self.assertEqual(db.execute('SELECT name FROM topics ORDER BY id').fetchall(),[(n,) for n in bank.LEGACY_TOPICS])
            self.assertEqual(db.execute('SELECT * FROM exam_groups ORDER BY 1').fetchall(),before['exam_groups'])
        with closing(sqlite3.connect(database)) as db:
            self.assertEqual({r[0] for r in db.execute('SELECT name FROM topics')},set(bank.TOPICS))
            self.assertEqual(db.execute('SELECT count(*) FROM question_groups').fetchone()[0],9960)
            self.assertEqual(db.execute('SELECT id FROM question_groups ORDER BY id LIMIT 96').fetchall(),original_ids)
            self.assertEqual(db.execute('SELECT topic_id FROM exams WHERE id=1').fetchone()[0],10)
            self.assertEqual(db.execute("""SELECT count(*) FROM questions q JOIN topics p ON p.id=q.topic_id
                JOIN jlpt_question_types t ON t.code=q.question_type WHERE p.name<>
                CASE t.category WHEN 'vocabulary' THEN 'Từ vựng' WHEN 'grammar' THEN 'Ngữ pháp'
                WHEN 'reading' THEN 'Đọc hiểu' WHEN 'listening' THEN 'Nghe hiểu' END""").fetchone()[0],0)
            for table,rows in before.items():self.assertEqual(db.execute(f'SELECT * FROM {table} ORDER BY 1').fetchall(),rows,table)
        repeated=bank.seed(database,self.media,groups_per_cell=24,normalize_legacy_topics=True,progress=lambda *a,**k:None)
        self.assertEqual(repeated['created_groups'],0)
        self.assertEqual(repeated['normalized_groups'],0)
        self.assertEqual(repeated['skipped_groups'],9960)

    def test_normalization_refuses_non_mock_content_and_rolls_back(self):
        database=self.legacy_fixture()
        with closing(sqlite3.connect(database)) as db,db:
            db.execute('UPDATE question_groups SET instructions_json=? WHERE id=1',(bank.document([bank.text('User content')]),))
            before={t:db.execute(f'SELECT * FROM {t} ORDER BY 1').fetchall() for t in ('topics','questions','question_groups','exams','exam_groups')}
        with self.assertRaisesRegex(ValueError,'non-mock questions'):
            bank.seed(database,self.media,normalize_legacy_topics=True,progress=lambda *a,**k:None)
        with closing(sqlite3.connect(database)) as db:
            for table,rows in before.items():self.assertEqual(db.execute(f'SELECT * FROM {table} ORDER BY 1').fetchall(),rows,table)

    def test_normalization_refuses_waiting_exam_topic_without_changing_data(self):
        database=self.legacy_fixture()
        with closing(sqlite3.connect(database)) as db,db:
            db.execute("INSERT INTO exams(id,mode,owner_id,topic_id,jlpt_level,easy_count,duration_seconds) VALUES(2,'practice',1,1,'N5',1,300)")
            before={t:db.execute(f'SELECT * FROM {t} ORDER BY 1').fetchall() for t in ('topics','questions','question_groups','exams','exam_groups')}
        with self.assertRaisesRegex(ValueError,'waiting exam'):
            bank.seed(database,self.media,normalize_legacy_topics=True,progress=lambda *a,**k:None)
        with closing(sqlite3.connect(database)) as db:
            for table,rows in before.items():self.assertEqual(db.execute(f'SELECT * FROM {table} ORDER BY 1').fetchall(),rows,table)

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
            self.assertEqual(connection.execute("PRAGMA user_version").fetchone()[0], 7)
            self.assertEqual(bank.refresh_bank_views(connection), [])


if __name__ == "__main__":
    unittest.main()
