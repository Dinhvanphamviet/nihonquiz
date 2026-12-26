"""Create a fresh single-question database; no legacy groups or exam snapshots."""

import argparse
from contextlib import closing
import os
from pathlib import Path
import sqlite3
import tempfile


SQL_DIR = Path(__file__).resolve().parent
DEFAULT_DATABASE = SQL_DIR.parent / "data" / "nihonquiz.sqlite"


def initialize(destination, demo):
    if sqlite3.sqlite_version_info < (3, 38, 0):
        raise ValueError(f"SQLite 3.38 or newer is required (found {sqlite3.sqlite_version}).")

    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as temporary_dir:
        database = Path(temporary_dir) / "nihonquiz.sqlite"
        database.touch(mode=0o600)
        with closing(sqlite3.connect(database)) as connection:
            # Giữ nguyên DDL phòng thi của Quân; thay riêng phần kho bằng schema câu đơn.
            # Không nạp nhóm cũ rồi chuyển đổi hoặc tạo view tương thích question_groups.
            shared = (SQL_DIR / "schema.sql").read_text(encoding="utf-8")
            before, bank_and_exams = shared.split("CREATE TABLE question_groups (", 1)
            _, exams = bank_and_exams.split("CREATE TABLE exams (", 1)
            exams = "CREATE TABLE exams (" + exams
            # Snapshot của Quân giữ tên bảng/cột hiện tại, chỉ nối FK vào sổ ID câu.
            exams = exams.replace("REFERENCES question_groups(id)", "REFERENCES bank_question_ids(id)")
            exams = exams.replace("PRAGMA user_version = 7", "PRAGMA user_version = 8")
            connection.executescript(before + (SQL_DIR / "bank.sql").read_text(encoding="utf-8") + exams)
            with connection:
                connection.executemany(
                    'INSERT INTO topics(name) VALUES(?)',
                    [(name,) for name in ('Từ vựng', 'Ngữ pháp', 'Đọc hiểu', 'Nghe hiểu')],
                )
            if demo:
                connection.executescript((SQL_DIR / "bank_demo.sql").read_text(encoding="utf-8"))
            integrity = connection.execute("PRAGMA integrity_check").fetchall()
            foreign_key_error = connection.execute("PRAGMA foreign_key_check").fetchone()
            if integrity != [("ok",)] or foreign_key_error is not None:
                raise ValueError("The new database failed integrity or foreign-key validation.")

        # Publish the validated file atomically. An existing destination is never replaced.
        os.link(database, destination)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", nargs="?", type=Path, default=DEFAULT_DATABASE)
    parser.add_argument("--demo", action="store_true", help="Load standalone sample questions; no exam snapshots.")
    args = parser.parse_args()
    try:
        initialize(args.database, args.demo)
    except FileExistsError:
        parser.exit(1, f"Database already exists: {args.database}\n")
    except (OSError, sqlite3.Error, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(f"Created {args.database}")


if __name__ == "__main__":
    main()
