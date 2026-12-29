"""Remove the unused JLPT section catalog while preserving all application records.

Stop the server before running this command. A SQLite backup is retained next to
the database under backups/. Schema changes are committed as one transaction.
Restore the backup with the previous server binary to roll back the migration.
"""

import argparse
from contextlib import closing
from datetime import datetime, timezone
from pathlib import Path
import sqlite3


SQL_DIR = Path(__file__).resolve().parent


def validate(db):
    if db.execute("PRAGMA integrity_check").fetchall() != [("ok",)]:
        raise ValueError("Database integrity validation failed.")
    if db.execute("PRAGMA foreign_key_check").fetchone() is not None:
        raise ValueError("Database contains invalid foreign keys.")
    # Compile every view, including locally added views, before committing DDL.
    names = [row[0] for row in db.execute("SELECT name FROM sqlite_schema WHERE type='view'")]
    for name in names:
        db.execute('SELECT * FROM "' + name.replace('"', '""') + '" LIMIT 0')


def migrate(path):
    path = Path(path).resolve()
    with closing(sqlite3.connect(path.as_uri() + "?mode=rw", uri=True)) as db:
        db.execute("PRAGMA foreign_keys = ON")
        version = db.execute("PRAGMA user_version").fetchone()[0]
        if version == 9:
            validate(db)
            return None
        if version != 8:
            raise ValueError(f"Expected database version 8; found {version}.")
        tables = {row[0] for row in db.execute("SELECT name FROM sqlite_schema WHERE type='table'")}
        if "jlpt_test_sections" not in tables or "question_groups" in tables:
            raise ValueError("Expected the native single-question database before migration.")

        # Read the new views and triggers from the same DDL used for fresh databases.
        with closing(sqlite3.connect(":memory:")) as template:
            schema = (SQL_DIR / "schema.sql").read_text(encoding="utf-8")
            bank = (SQL_DIR / "bank.sql").read_text(encoding="utf-8")
            template.executescript(schema.replace("-- @bank.sql", bank))
            objects = template.execute(
                "SELECT type,name,sql FROM sqlite_schema WHERE type IN ('view','trigger') "
                "ORDER BY CASE type WHEN 'view' THEN 0 ELSE 1 END,rowid"
            ).fetchall()

        backup_dir = path.parent / "backups"
        backup_dir.mkdir(exist_ok=True)
        stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
        backup = backup_dir / f"{path.stem}-before-v9-{stamp}.sqlite"
        with closing(sqlite3.connect(backup)) as copy:
            db.backup(copy)

        replacements = {name for _, name, _ in objects} | {"jlpt_section_categories"}
        try:
            db.execute("BEGIN IMMEDIATE")
            for kind, name in db.execute(
                "SELECT type,name FROM sqlite_schema WHERE type IN ('view','trigger')"
            ).fetchall():
                if name in replacements:
                    db.execute(f'DROP {kind.upper()} "' + name.replace('"', '""') + '"')
            db.execute("DROP TABLE jlpt_test_sections")
            for _, _, definition in objects:
                db.execute(definition)
            validate(db)
            db.execute("PRAGMA user_version = 9")
            db.commit()
        except BaseException:
            db.rollback()
            raise
        return backup


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", type=Path)
    args = parser.parse_args()
    try:
        backup = migrate(args.database)
    except (OSError, sqlite3.Error, ValueError) as error:
        parser.exit(1, f"Migration failed: {error}\n")
    print(f"Migrated to version 9. Backup: {backup}" if backup else "Database is already at version 9.")


if __name__ == "__main__":
    main()
