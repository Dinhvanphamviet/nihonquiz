from contextlib import closing
import hashlib
import io
from pathlib import Path
import sqlite3
import tempfile
import unittest
import wave

from seed_mock_media import seed, SQL_DIR


class MediaSeedTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.database, self.media = self.root / 'bank.sqlite', self.root / 'media'
        with closing(sqlite3.connect(self.database)) as db:
            db.executescript((SQL_DIR / 'schema.sql').read_text(encoding='utf-8').replace("-- @bank.sql", (SQL_DIR / 'bank.sql').read_text(encoding='utf-8')))
            db.executescript((SQL_DIR / 'demo.sql').read_text(encoding='utf-8'))

    def snapshot(self):
        with closing(sqlite3.connect(self.database)) as db:
            names = [row[0] for row in db.execute("SELECT name FROM sqlite_master WHERE type='table' AND name NOT IN ('assets','sqlite_sequence') ORDER BY name")]
            return {name: db.execute(f'SELECT * FROM "{name}"').fetchall() for name in names}

    def test_adds_22_valid_distinct_files_preserves_data_and_rerun_is_idempotent(self):
        before = self.snapshot()
        result = seed(self.database, self.media)
        self.assertEqual((result['added'], result['total_assets']), (22, 24))
        self.assertEqual(self.snapshot(), before)
        with closing(sqlite3.connect(result['backup'])) as db:
            self.assertEqual(db.execute('SELECT count(*) FROM assets').fetchone()[0], 2)
        with closing(sqlite3.connect(self.database)) as db:
            rows = db.execute("SELECT kind,storage_key,sha256,byte_size FROM assets WHERE id LIKE 'mock-media-v1-%'").fetchall()
        self.assertEqual(len({row[2] for row in rows}), 22)
        for kind, key, digest, size in rows:
            data = (self.media / key).read_bytes()
            self.assertEqual((len(data), hashlib.sha256(data).hexdigest()), (size, digest))
            if kind == 'audio':
                with wave.open(io.BytesIO(data)) as audio:
                    self.assertEqual((audio.getnchannels(), audio.getsampwidth(), audio.getframerate()), (1, 2, 16000))
                    self.assertGreater(audio.getnframes(), 16000)
            else:
                self.assertTrue(data.startswith(b'\x89PNG\r\n\x1a\n'))
        again = seed(self.database, self.media)
        self.assertEqual((again['added'], again['total_assets'], again['backup']), (0, 24, None))
        self.assertEqual(self.snapshot(), before)

    def test_conflicting_file_or_metadata_is_never_overwritten(self):
        seed(self.database, self.media)
        with closing(sqlite3.connect(self.database)) as db:
            asset_id, key = db.execute("SELECT id,storage_key FROM assets WHERE id LIKE 'mock-media-v1-%' LIMIT 1").fetchone()
        target = self.media / key
        original = target.read_bytes()
        target.write_bytes(b'keep existing file')
        with self.assertRaises(ValueError):
            seed(self.database, self.media)
        self.assertEqual(target.read_bytes(), b'keep existing file')
        target.write_bytes(original)
        with closing(sqlite3.connect(self.database)) as db:
            row = list(db.execute('SELECT id,kind,storage_key,media_type,sha256,byte_size FROM assets WHERE id=?', (asset_id,)).fetchone())
        row[-1] += 1
        conflict = self.root / 'conflict.sqlite'
        with closing(sqlite3.connect(conflict)) as db, db:
            db.executescript((SQL_DIR / 'schema.sql').read_text(encoding='utf-8').replace("-- @bank.sql", (SQL_DIR / 'bank.sql').read_text(encoding='utf-8')))
            db.execute('INSERT INTO assets(id,kind,storage_key,media_type,sha256,byte_size) VALUES(?,?,?,?,?,?)', row)
        with self.assertRaises(ValueError):
            seed(conflict, self.media)

    def test_missing_database_is_not_created(self):
        missing = self.root / 'missing.sqlite'
        with self.assertRaises(sqlite3.OperationalError):
            seed(missing, self.media)
        self.assertFalse(missing.exists())


if __name__ == '__main__':
    unittest.main()
