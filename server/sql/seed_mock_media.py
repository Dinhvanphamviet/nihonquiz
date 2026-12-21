"""Append the 22-file Japanese mock media pack; never replace existing metadata."""
import argparse
from contextlib import closing
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import sqlite3

SQL_DIR = Path(__file__).resolve().parent
PACK = SQL_DIR / 'demo-assets' / 'media-pack-v1'
DEFAULT_DATABASE = SQL_DIR.parent / 'data' / 'nihonquiz.sqlite'
DEFAULT_MEDIA_ROOT = SQL_DIR.parent / 'data' / 'media'


def seed(database=DEFAULT_DATABASE, media_root=DEFAULT_MEDIA_ROOT, pack=PACK):
    database, media_root, pack = Path(database).resolve(), Path(media_root).resolve(), Path(pack).resolve()
    entries = json.loads((pack / 'manifest.json').read_text(encoding='utf-8'))
    if len(entries) != 22 or sum(item['kind'] == 'image' for item in entries) != 11:
        raise ValueError('Expected 11 images and 11 audio files.')
    assets = []
    for index, item in enumerate(entries):
        name = item['filename']
        if Path(name).name != name or item['kind'] not in ('image', 'audio'):
            raise ValueError('Invalid pack entry.')
        data = (pack / name).read_bytes()
        if not data or item['media_type'] != ('image/png' if item['kind'] == 'image' else 'audio/wav'):
            raise ValueError('Invalid media content/type.')
        digest = hashlib.sha256(data).hexdigest()
        asset_id = f"mock-media-v1-{item['kind']}-{index // 2 + 1:02d}-{digest[:16]}"
        key = f"mock-media-v1/{Path(name).stem}-{digest[:16]}{Path(name).suffix}"
        assets.append(((asset_id, item['kind'], key, item['media_type'], digest, len(data)), data))
    if len({row[4] for row, _ in assets}) != 22:
        raise ValueError('Pack media must be distinct.')
    with closing(sqlite3.connect(database.as_uri() + '?mode=rw', uri=True, timeout=10)) as db:
        db.execute('PRAGMA foreign_keys=ON')
        missing = []
        for row, data in assets:
            current = db.execute('SELECT id,kind,storage_key,media_type,sha256,byte_size FROM assets WHERE id=?', (row[0],)).fetchone()
            if current is not None and current != row:
                raise ValueError(f'Refusing to change existing metadata: {row[0]}')
            destination = media_root / row[2]
            if destination.exists() and destination.read_bytes() != data:
                raise ValueError(f'Refusing to overwrite a different file: {destination}')
            if current is None:
                missing.append(row)
        backup = None
        if missing:
            folder = database.parent / 'backups'
            folder.mkdir(parents=True, exist_ok=True)
            stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
            backup = folder / f'{database.stem}-before-media-pack-{stamp}.sqlite'
            with closing(sqlite3.connect(backup)) as target:
                db.backup(target)
        # Publish and sync all bytes before inserting metadata. Keep old files untouched.
        for row, data in assets:
            destination = media_root / row[2]
            destination.parent.mkdir(parents=True, exist_ok=True)
            try:
                with destination.open('xb') as output:
                    output.write(data)
                    output.flush()
                    os.fsync(output.fileno())
            except FileExistsError:
                if destination.read_bytes() != data:
                    raise ValueError(f'Refusing to overwrite a different file: {destination}')
        with db:
            db.execute('BEGIN IMMEDIATE')
            for row, _ in assets:
                current = db.execute('SELECT id,kind,storage_key,media_type,sha256,byte_size FROM assets WHERE id=?', (row[0],)).fetchone()
                if current is None:
                    db.execute('INSERT INTO assets(id,kind,storage_key,media_type,sha256,byte_size) VALUES(?,?,?,?,?,?)', row)
                elif current != row:
                    raise ValueError(f'Concurrent metadata conflict: {row[0]}')
        total = db.execute('SELECT count(*) FROM assets').fetchone()[0]
    return {'added': len(missing), 'pack_images': 11, 'pack_audio': 11, 'total_assets': total,
            'backup': str(backup) if backup else None}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('database', nargs='?', type=Path, default=DEFAULT_DATABASE)
    parser.add_argument('--media-root', type=Path, default=DEFAULT_MEDIA_ROOT)
    args = parser.parse_args()
    print(json.dumps(seed(args.database, args.media_root), ensure_ascii=False, indent=2))
