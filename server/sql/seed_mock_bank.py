"""Add a broad, repeatable mock question bank to an existing v6 database."""

import argparse
from contextlib import closing
import hashlib
import json
from pathlib import Path
import random
import sqlite3


SQL_DIR = Path(__file__).resolve().parent
DEFAULT_DATABASE = SQL_DIR.parent / "data" / "nihonquiz.sqlite"
DEFAULT_MEDIA_ROOT = SQL_DIR.parent / "data" / "media"
PREFIX = "NihonQuiz mock v1"
TOPICS = (
    "Đời sống hằng ngày", "Gia đình và bạn bè", "Trường học", "Công việc",
    "Mua sắm", "Ăn uống", "Du lịch", "Giao thông", "Sức khỏe",
    "Văn hóa Nhật Bản", "Thiên nhiên và môi trường", "Công nghệ",
)
TYPE_NAMES = {
    "kanji_reading": "Cách đọc Kanji", "orthography": "Cách viết",
    "word_formation": "Cấu tạo từ", "contextual_expression": "Từ trong ngữ cảnh",
    "paraphrase": "Diễn đạt tương đương", "usage": "Cách dùng từ",
    "grammar_form": "Ngữ pháp", "sentence_composition": "Sắp xếp câu",
    "text_grammar": "Ngữ pháp văn bản", "reading_short": "Đọc đoạn ngắn",
    "reading_medium": "Đọc đoạn vừa", "reading_long": "Đọc đoạn dài",
    "reading_integrated": "Đọc tổng hợp", "reading_thematic": "Đọc theo chủ đề",
    "reading_information": "Tìm thông tin", "listening_task": "Nghe nhiệm vụ",
    "listening_points": "Nghe ý chính", "listening_outline": "Nghe khái quát",
    "listening_utterance": "Chọn lời thoại", "listening_quick": "Phản hồi nhanh",
    "listening_integrated": "Nghe tổng hợp",
}


def text(value):
    return {"type": "text", "text": value}


def document(blocks):
    return json.dumps({"blocks": blocks}, ensure_ascii=False, separators=(",", ":"))


def refresh_bank_views(connection):
    """Refresh v6 bank views/start guard in the caller's transaction; preserve data."""
    schema = (SQL_DIR / "schema.sql").read_text(encoding="utf-8")
    changed = []
    for kind, name in (("view", "bank_ready_groups"), ("view", "bank_group_payloads"), ("trigger", "exams_validate_start")):
        start = schema.index(f"CREATE {kind.upper()} {name}" + (" AS" if kind == "view" else "\n"))
        lines = []
        for line in schema[start:].splitlines(keepends=True):
            lines.append(line)
            if sqlite3.complete_statement("".join(lines)):
                break
        statement = "".join(lines).strip().rstrip(";")
        current = connection.execute("SELECT sql FROM sqlite_schema WHERE type=? AND name=?", (kind, name)).fetchone()
        if current is None:
            raise ValueError(f"Missing v6 {kind}: {name}")
        if current[0].strip().rstrip(";") != statement:
            columns = [row[1] for row in connection.execute(f"PRAGMA table_info({name})")] if kind == "view" else None
            connection.execute(f"DROP {kind.upper()} {name}")
            connection.execute(statement)
            if kind == "view" and [row[1] for row in connection.execute(f"PRAGMA table_info({name})")] != columns:
                raise ValueError(f"View output contract changed: {name}")
            changed.append(name)
    return changed


def install_asset(connection, media_root, filename, kind, media_type):
    data = (SQL_DIR / "demo-assets" / filename).read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    asset_id = f"mock-v1-{kind}-{digest[:16]}"
    storage_key = f"mock-bank-v1/{Path(filename).stem}-{digest[:16]}{Path(filename).suffix}"
    destination = media_root / storage_key
    destination.parent.mkdir(parents=True, exist_ok=True)
    try:
        with destination.open("xb") as output:
            output.write(data)
    except FileExistsError:
        if destination.read_bytes() != data:
            raise ValueError(f"Refusing to overwrite a different media file: {destination}")
    expected = (asset_id, kind, storage_key, media_type, digest, len(data))
    existing = connection.execute("SELECT id,kind,storage_key,media_type,sha256,byte_size FROM assets WHERE id=?", (asset_id,)).fetchone()
    if existing is None:
        connection.execute("INSERT INTO assets(id,kind,storage_key,media_type,sha256,byte_size) VALUES (?,?,?,?,?,?)", expected)
    elif existing != expected:
        raise ValueError(f"Existing asset metadata differs: {asset_id}")
    return {"type": kind, "asset_version_id": asset_id}


def reading_material(topic, serial, image, integrated=False, information=False):
    intro = text(f"【MOCK {serial:03d}・{topic}】図書館は午前九時に開きます。月曜日は休みです。")
    if information:
        table = {"type": "table", "children": [
            {"type": "table_row", "children": [
                {"type": "table_cell", "children": [text(day)]},
                {"type": "table_cell", "children": [text(hours)]},
            ]} for day, hours in (("火曜日～金曜日", "9:00～19:00"), ("土曜日・日曜日", "10:00～17:00"), ("月曜日", "休館"))
        ]}
        return [("開館案内", [intro, image, table])]
    result = [("A" if integrated else "本文", [
        {"type": "paragraph", "children": [intro]},
        {"type": "paragraph", "children": [text("田中さんは火曜日に本を借りました。土曜日に図書館へ返します。")]}])]
    if integrated:
        result.append(("B", [text("今週の土曜日は図書館で読書会があります。参加費は無料です。")]))
    return result


def question_content(code, category, level, serial, position):
    target = None
    prompt = [text(f"【MOCK {serial:03d}-{position}】正しい答えを一つ選んでください。")]
    options = ["月曜日", "火曜日", "土曜日", "日曜日"]
    if code == "kanji_reading":
        word, correct, wrong = {
            "N5": ("学校", "がっこう", ["がこう", "がっこ", "がくこう"]),
            "N4": ("約束", "やくそく", ["やくぞく", "やっそく", "やくそ"]),
            "N3": ("経験", "けいけん", ["けけん", "けいげん", "きいけん"]),
            "N2": ("貢献", "こうけん", ["こうげん", "こんけん", "こけん"]),
            "N1": ("概念", "がいねん", ["かいねん", "がいれん", "がねん"]),
        }[level]
        prompt.append({"type": "marked_text", "id": "word", "text": word, "underline": True})
        target, options = "word", [correct, *wrong]
    elif code == "orthography":
        prompt.append(text("「がっこう」は漢字でどう書きますか。"))
        options = ["学校", "学交", "字校", "字交"]
    elif code == "word_formation":
        prompt.append(text("（　）国際会議が来月開かれる。"))
        options = ["新", "先", "古", "後"]
    elif code == "contextual_expression":
        prompt.append(text("今日は天気がいいので、公園を（　）します。"))
        options = ["散歩", "勉強", "料理", "運転"]
    elif code == "paraphrase":
        prompt.append(text("「とても」と近い意味の言葉を選んでください。"))
        options = ["たいへん", "すこし", "ときどき", "まだ"]
    elif code == "usage":
        prompt.append(text("「予約」の使い方が正しい文を選んでください。"))
        options = ["ホテルを予約しました。", "雨が予約しました。", "道を予約で歩きます。", "予約な花を買いました。"]
    elif code == "grammar_form":
        prompt.append(text("私は毎日学校（　）行きます。"))
        options = ["へ", "を", "で", "が"]
    elif code == "sentence_composition":
        target = "star"
        prompt = [text("私は"), {"type": "blank", "id": "gap1"},
                  {"type": "star", "id": target, "label": "★"},
                  {"type": "blank", "id": "gap2"}, {"type": "blank", "id": "gap3"}, text("。")]
        options = ["図書館で", "昨日", "本を", "読みました"]
    elif code == "text_grammar":
        target = f"gap{position}"
        prompt.append(text(f"文章の（{position}）に入る言葉を選んでください。"))
        options = ["そして", "しかし", "けれども", "ところが"]
    elif category == "reading":
        prompt.append(text("図書館は何曜日が休みですか。" if position % 2 else "田中さんは何曜日に本を借りましたか。"))
        if position % 2 == 0:
            options = ["火曜日", "月曜日", "土曜日", "日曜日"]
    elif category == "listening":
        prompt.append(text("【MOCK】音声を聞いて、答えを一つ選んでください。"))
        options = ["いいえ、今来たところです。", "はい、お先に失礼します。", "どうぞ、いただきます。", "昨日は月曜日でした。"]
    return prompt, target, options


def insert_group(connection, topic_id, topic_name, level, code, category, option_count, unit, difficulty, serial, assets):
    marker = f"{PREFIX} · {topic_name} · {level} · {TYPE_NAMES[code]} · Mức {difficulty} · Mẫu {serial:03d}"
    # Every group-based type has singleton and multi-question examples.
    size = 1 if unit == "question" or serial % 2 else 2 + (code in ("reading_long", "listening_integrated"))
    transcript = "Dữ liệu audio mock dùng chung để kiểm tra phát media. お待たせしてすみません。1. いいえ、今来たところです。2. はい、お先に失礼します。3. どうぞ、いただきます。" if category == "listening" else None
    group_id = connection.execute("INSERT INTO question_groups(instructions_json,transcript,difficulty) VALUES (?,?,?)",
                                  (document([text(marker)]), transcript, difficulty)).lastrowid
    stimuli = []
    if category == "reading":
        stimuli = reading_material(topic_name, serial, assets["image"], code == "reading_integrated", code == "reading_information")
    elif category == "listening":
        stimuli = [("音声", [assets["audio"]])]
        if code == "listening_utterance":
            stimuli.append(("イラスト", [assets["image"]]))
    elif code == "text_grammar":
        blocks = [text("【MOCK】昨日、図書館へ行きました。")]
        for position in range(1, size + 1):
            blocks.extend(({"type": "blank", "id": f"gap{position}", "label": str(position)}, text("、本を読みました。")))
        stimuli = [("本文", blocks)]
    connection.executemany("INSERT INTO stimuli(group_id,position,label,content_json) VALUES (?,?,?,?)",
                           ((group_id, position, label, document(blocks)) for position, (label, blocks) in enumerate(stimuli, 1)))
    for position in range(1, size + 1):
        prompt, target, options = question_content(code, category, level, serial, position)
        ordered = list(enumerate(options[:option_count]))
        if option_count != 3:
            random.Random(f"{marker}/{position}").shuffle(ordered)
        correct = next(index for index, (original, _) in enumerate(ordered, 1) if original == 0)
        question_id = connection.execute("""INSERT INTO questions(group_id,position,topic_id,jlpt_level,question_type,difficulty,prompt_json,target_ref_id,correct_option_position)
            VALUES (?,?,?,?,?,?,?,?,?)""", (group_id, position, topic_id, level, code, difficulty, document(prompt), target, correct)).lastrowid
        for index, (_, option) in enumerate(ordered, 1):
            number_only = option_count == 3
            connection.execute("INSERT INTO question_options(question_id,position,presentation,content_json) VALUES (?,?,?,?)",
                               (question_id, index, "number_only" if number_only else "content", None if number_only else document([text(option)])))
    return group_id, size, marker


def seed(database, media_root, groups_per_cell=2, progress=print):
    database = Path(database).resolve()
    media_root = Path(media_root).resolve()
    if not database.is_file():
        raise ValueError(f"Existing database required: {database}")
    if not 1 <= groups_per_cell <= 20:
        raise ValueError("groups-per-cell must be between 1 and 20")
    with closing(sqlite3.connect(f"{database.as_uri()}?mode=rw", uri=True, timeout=10)) as connection:
        connection.execute("PRAGMA foreign_keys=ON")
        if connection.execute("PRAGMA user_version").fetchone()[0] != 6:
            raise ValueError("Schema version 6 is required; this script does not migrate databases.")
        connection.execute("BEGIN IMMEDIATE")
        try:
            refreshed_views = refresh_bank_views(connection)
            kinds = connection.execute("""SELECT l.jlpt_level,t.code,t.category,t.option_count,t.selection_unit
                FROM jlpt_level_question_types l JOIN jlpt_question_types t ON t.code=l.question_type
                ORDER BY l.jlpt_level,t.position""").fetchall()
            if len(kinds) != 83 or any(code not in TYPE_NAMES for _, code, *_ in kinds):
                raise ValueError("Unexpected JLPT type catalog; seed templates must match schema v6.")
            existing = {row[0] for row in connection.execute("""SELECT json_extract(instructions_json,'$.blocks[0].text')
                FROM question_groups WHERE json_extract(instructions_json,'$.blocks[0].text') LIKE ?""", (PREFIX + " · %",))}
            assets = {
                "image": install_asset(connection, media_root, "library-hours-v1.png", "image", "image/png"),
                "audio": install_asset(connection, media_root, "quick-response-v1.wav", "audio", "audio/wav"),
            }
            created = questions = skipped = 0
            first_id = last_id = None
            for topic_name in TOPICS:
                connection.execute("INSERT INTO topics(name) VALUES (?) ON CONFLICT(name) DO NOTHING", (topic_name,))
                topic_id = connection.execute("SELECT id FROM topics WHERE name=?", (topic_name,)).fetchone()[0]
                for level, code, category, option_count, unit in kinds:
                    for difficulty in range(1, 6):
                        for serial in range(1, groups_per_cell + 1):
                            marker = f"{PREFIX} · {topic_name} · {level} · {TYPE_NAMES[code]} · Mức {difficulty} · Mẫu {serial:03d}"
                            if marker in existing:
                                skipped += 1
                                continue
                            group_id, count, marker = insert_group(connection, topic_id, topic_name, level, code, category, option_count, unit, difficulty, serial, assets)
                            first_id = group_id if first_id is None else first_id
                            last_id = group_id
                            existing.add(marker)
                            created += 1
                            questions += count
                progress(f"Prepared {topic_name}: {created:,} new groups, {questions:,} new questions", flush=True)
            if created:
                progress("Validating bank_ready_groups and JLPT options before COMMIT...", flush=True)
                eligible, correct_options = connection.execute("""SELECT count(*),coalesce(sum(jlpt_options_valid),0)
                    FROM bank_ready_groups WHERE group_id BETWEEN ? AND ?""", (first_id, last_id)).fetchone()
                if eligible != created or correct_options != created:
                    raise ValueError(f"Readiness failed: {eligible}/{created} groups, {correct_options}/{created} JLPT option sets")
            if connection.execute("PRAGMA foreign_key_check").fetchone() is not None:
                raise ValueError("Foreign-key validation failed; seed rolled back.")
            if connection.execute("PRAGMA integrity_check").fetchall() != [("ok",)]:
                raise ValueError("Integrity validation failed; seed rolled back.")
            connection.commit()
            return {"created_groups": created, "created_questions": questions, "skipped_groups": skipped,
                    "seed_topics": len(TOPICS), "level_type_pairs": len(kinds), "media_root": str(media_root),
                    "refreshed_views": [name for name in refreshed_views if name != "exams_validate_start"],
                    "refreshed_triggers": [name for name in refreshed_views if name == "exams_validate_start"]}
        except BaseException:
            connection.rollback()
            raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", nargs="?", type=Path, default=DEFAULT_DATABASE)
    parser.add_argument("--media-root", type=Path, default=DEFAULT_MEDIA_ROOT)
    parser.add_argument("--groups-per-cell", type=int, default=2, help="Groups per topic/level/type/difficulty (default: 2).")
    args = parser.parse_args()
    try:
        result = seed(args.database, args.media_root, args.groups_per_cell)
    except (OSError, sqlite3.Error, ValueError) as error:
        parser.exit(1, f"Seed failed: {error}\n")
    print(json.dumps(result, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
