"""Copy an older NihonQuiz database into the current schema, preserving exam history."""

import argparse
from contextlib import closing
import json
from pathlib import Path
import sqlite3


def encode(value):
    return json.dumps(value, ensure_ascii=False, separators=(",", ":"))


def document(text):
    return {"blocks": [{"type": "text", "text": text}]}


def options(row):
    for position, letter in enumerate("abcd", 1):
        yield position, document(row[f"option_{letter}"])


def option_position(letter):
    return "ABCD".index(letter) + 1


def legacy_difficulty(value):
    return {"easy": 1, "medium": 3, "hard": 5}.get(value, value)


def copy_question_bank(source, destination):
    for question in source.execute("SELECT * FROM questions ORDER BY id"):
        question_id = question["id"]
        destination.execute("INSERT INTO question_groups(id) VALUES (?)", (question_id,))
        destination.execute(
            """INSERT INTO questions
               (id, group_id, position, topic_id, difficulty, prompt_json,
                correct_option_position, is_active)
               VALUES (?, ?, 1, ?, ?, ?, ?, ?)""",
            (question_id, question_id, question["topic_id"], legacy_difficulty(question["difficulty"]),
             encode(document(question["prompt"])), option_position(question["correct_option"]),
             question["is_active"]),
        )
        destination.executemany(
            "INSERT INTO question_options(question_id, position, content_json) VALUES (?, ?, ?)",
            ((question_id, position, encode(content)) for position, content in options(question)),
        )


def copy_snapshots(source, destination):
    destination.execute(
        """INSERT INTO exam_sections(exam_id, position, section_code, duration_seconds)
           SELECT e.id, 1, 'custom', e.duration_seconds FROM exams AS e"""
    )
    for question in source.execute("SELECT * FROM exam_questions ORDER BY exam_id, position"):
        question_id = question["question_id"]
        payload = {
            "instructions": {"blocks": []},
            "transcript": None,
            "stimuli": [],
            "questions": [{
                "id": question_id,
                "position": 1,
                "jlpt_level": None,
                "question_type": None,
                "difficulty": legacy_difficulty(question["difficulty"]),
                "prompt": document(question["prompt"]),
                "target_ref_id": None,
                "correct_option_position": option_position(question["correct_option"]),
                "options": [
                    {"position": position, "presentation": "content", "content": content}
                    for position, content in options(question)
                ],
            }],
            "assets": [],
            "group_difficulty": None,
        }
        destination.execute(
            """INSERT INTO exam_groups(exam_id, section_position, position, group_id, payload_json)
               VALUES (?, 1, ?, ?, ?)""",
            (question["exam_id"], question["position"], question_id, encode(payload)),
        )


def copy_rows(source, destination, table, columns):
    # Table names are fixed below. Column names come from the trusted destination schema.
    destination.executemany(
        f"INSERT INTO {table} ({','.join(columns)}) VALUES ({','.join('?' for _ in columns)})",
        source.execute(f"SELECT {','.join(columns)} FROM {table}"),
    )


def copy_v1(source, destination):
    copy_rows(source, destination, "users", ("id", "username", "display_name", "password_hash"))
    copy_rows(source, destination, "topics", ("id", "name"))
    copy_question_bank(source, destination)
    copy_rows(source, destination, "exams", (
        "id", "mode", "room_code", "owner_id", "topic_id", "easy_count", "medium_count",
        "hard_count", "duration_seconds", "created_at", "started_at", "closed_at",
    ))
    copy_snapshots(source, destination)
    copy_rows(source, destination, "attempts", (
        "exam_id", "user_id", "joined_at", "submitted_at", "submit_reason",
    ))
    destination.executemany(
        """INSERT INTO answers(exam_id, user_id, position, selected_option_position)
           VALUES (?, ?, ?, ?)""",
        ((row[0], row[1], row[2], option_position(row[3])) for row in source.execute(
            "SELECT exam_id, user_id, position, selected_option FROM answers"
        )),
    )


def copy_structured(source, destination):
    version = source.execute("PRAGMA user_version").fetchone()[0]
    legacy = version < 4
    if version == 5:
        catalogs = ("jlpt_question_types", "jlpt_level_question_types", "jlpt_test_sections")
        for table in reversed(catalogs):
            destination.execute(f"DELETE FROM {table}")
        for table in catalogs:
            columns = [row[1] for row in destination.execute(f"PRAGMA table_info({table})")]
            copy_rows(source, destination, table, columns)
    if legacy:
        source.create_function("legacy_difficulty", 1, legacy_difficulty)
    tables = (
        "users", "topics", "assets", "question_groups", "stimuli", "questions",
        "question_options", "exams", "exam_sections", "exam_groups", "attempts", "answers",
    )
    if not legacy:
        tables += ("exam_type_quotas",)
    for table in tables:
        source_columns = {row[1] for row in source.execute(f"PRAGMA table_info({table})")}
        columns = [row[1] for row in destination.execute(f"PRAGMA table_info({table})")
                   if row[1] in source_columns]
        if legacy and table == "questions":
            values = ["legacy_difficulty(difficulty)" if c == "difficulty" else c for c in columns]
        elif legacy and table == "exam_groups":
            payload = """json_set(payload_json, '$.questions', json((
                SELECT json_group_array(json(json_set(value, '$.difficulty',
                    legacy_difficulty(json_extract(value, '$.difficulty')))))
                FROM (SELECT j.value FROM json_each(payload_json, '$.questions') AS j ORDER BY j.key)
            )), '$.group_difficulty', NULL)"""
            values = [payload if c == "payload_json" else c for c in columns]
        else:
            copy_rows(source, destination, table, columns)
            continue
        destination.executemany(
            f"INSERT INTO {table} ({','.join(columns)}) VALUES ({','.join('?' for _ in columns)})",
            source.execute(f"SELECT {','.join(values)} FROM {table}"),
        )


def migrate_v6(source, destination):
    """Copy v6 as-is, then install just the v7 room snapshot schema."""
    with closing(sqlite3.connect(":memory:")) as reference:
        reference.executescript(Path(__file__).with_name("schema.sql").read_text(encoding="utf-8"))
        objects = (
            "room_attempt_groups", "room_attempt_groups_bank_group",
            "room_attempt_groups_insert_draft", "room_attempt_groups_update_locked",
            "room_attempt_groups_delete_draft", "attempt_groups", "attempt_questions",
            "open_attempt_questions", "attempt_history",
            "answers_insert_open", "answers_update_open", "answers_delete_open",
        )
        definitions = [
            reference.execute("SELECT sql FROM sqlite_schema WHERE name=?", (name,)).fetchone()[0]
            for name in objects
        ]
    source.backup(destination)
    destination.execute("PRAGMA foreign_keys = ON")
    with destination:
        destination.execute("BEGIN IMMEDIATE")
        for name in ("answers_insert_open", "answers_update_open", "answers_delete_open"):
            destination.execute(f"DROP TRIGGER {name}")
        destination.execute("DROP VIEW attempt_history")
        for definition in definitions:
            destination.execute(definition)
        destination.execute("PRAGMA user_version = 7")
        if destination.execute("PRAGMA foreign_key_check").fetchone() is not None:
            raise ValueError("The migrated database has invalid foreign keys.")
        if destination.execute("PRAGMA integrity_check").fetchone() != ("ok",):
            raise ValueError("The migrated database did not pass integrity_check.")


def migrate(source, destination):
    source.row_factory = sqlite3.Row
    if source.execute("PRAGMA user_version").fetchone()[0] == 6:
        migrate_v6(source, destination)
        return
    source.execute("BEGIN")
    version = source.execute("PRAGMA user_version").fetchone()[0]
    question_columns = {row["name"] for row in source.execute("PRAGMA table_info(questions)")}
    if version in (0, 1) and "option_a" in question_columns:
        copy_data = copy_v1
    elif version in (2, 3, 4, 5) and "prompt_json" in question_columns:
        copy_data = copy_structured
    else:
        raise ValueError("Expected a NihonQuiz database with schema version 1 through 6.")
    if source.execute("PRAGMA foreign_key_check").fetchone() is not None:
        raise ValueError("The source database has invalid foreign keys.")

    schema = Path(__file__).with_name("schema.sql").read_text(encoding="utf-8")
    destination.executescript(schema)
    triggers = destination.execute(
        "SELECT name, sql FROM sqlite_schema WHERE type = 'trigger' ORDER BY rowid"
    ).fetchall()
    with destination:
        destination.execute("BEGIN IMMEDIATE")
        # Restore already-finalized records offline, then re-enable normal lifecycle guards.
        for name, _ in triggers:
            destination.execute(f'DROP TRIGGER "{name}"')

        copy_data(source, destination)
        for _, definition in triggers:
            destination.execute(definition)
        if destination.execute("PRAGMA foreign_key_check").fetchone() is not None:
            raise ValueError("The migrated database has invalid foreign keys.")
        if destination.execute("PRAGMA integrity_check").fetchone() != ("ok",):
            raise ValueError("The migrated database did not pass integrity_check.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    source_uri = args.source.resolve().as_uri() + "?mode=ro"
    created = False
    try:
        with closing(sqlite3.connect(source_uri, uri=True)) as source:
            with args.destination.open("xb"):
                created = True
            with closing(sqlite3.connect(args.destination)) as destination:
                migrate(source, destination)
    except (OSError, sqlite3.Error, ValueError) as error:
        if created:
            args.destination.unlink()
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
