"""Bổ sung kho mẫu lặp lại an toàn, mặc định tối đa 50 câu mỗi dạng trong DB hiện có."""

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
TOPIC_CATEGORIES = {
    "Từ vựng": "vocabulary", "Ngữ pháp": "grammar",
    "Đọc hiểu": "reading", "Nghe hiểu": "listening",
}
TOPICS = tuple(TOPIC_CATEGORIES)
DEFAULT_QUESTIONS_PER_TYPE = 50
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


def insert_question(connection, topic_id, topic_name, level, code, category, option_count, difficulty, serial, assets):
    marker = f"{PREFIX} · {topic_name} · {level} · {TYPE_NAMES[code]} · Mức {difficulty} · Mẫu {serial:03d}"
    entry_id = connection.execute("INSERT INTO bank_question_ids DEFAULT VALUES").lastrowid
    transcript = "Dữ liệu audio mock. お待たせしてすみません。" if category == "listening" else None
    connection.execute("INSERT INTO bank_question_details(id,instructions_json,transcript,difficulty) VALUES (?,?,?,?)",
                       (entry_id, document([text(marker)]), transcript, difficulty))
    stimuli = []
    if category == "reading":
        stimuli = reading_material(topic_name, serial, assets["image"], code == "reading_integrated", code == "reading_information")
    elif category == "listening":
        stimuli = [("音声", [assets["audio"]])]
        if code == "listening_utterance":
            stimuli.append(("イラスト", [assets["image"]]))
    elif code == "text_grammar":
        stimuli = [("本文", [text("昨日、図書館へ行きました。"), {"type": "blank", "id": "gap1"}, text("本を読みました。")])]
    connection.executemany("INSERT INTO stimuli(entry_id,position,label,content_json) VALUES (?,?,?,?)",
        ((entry_id, position, label, document(blocks)) for position, (label, blocks) in enumerate(stimuli, 1)))
    prompt, target, options = question_content(code, category, level, serial, 1)
    ordered = list(enumerate(options[:option_count]))
    if option_count != 3:
        random.Random(marker).shuffle(ordered)
    correct = next(index for index, (original, _) in enumerate(ordered, 1) if original == 0)
    question_id = connection.execute("""INSERT INTO questions(entry_id,position,topic_id,jlpt_level,question_type,difficulty,
        prompt_json,target_ref_id,correct_option_position) VALUES (?,1,?,?,?,?,?,?,?)""",
        (entry_id, topic_id, level, code, difficulty, document(prompt), target, correct)).lastrowid
    connection.executemany("INSERT INTO question_options(question_id,position,presentation,content_json) VALUES (?,?,?,?)",
        ((question_id, index, "number_only" if option_count == 3 else "content",
          None if option_count == 3 else document([text(option)])) for index, (_, option) in enumerate(ordered, 1)))
    return marker


def seed(database, media_root, questions_per_cell=None, *, progress=print):
    database, media_root = Path(database).resolve(), Path(media_root).resolve()
    if not database.is_file():
        raise ValueError(f"Existing database required: {database}")
    if questions_per_cell is not None and not 1 <= questions_per_cell <= 100:
        raise ValueError("questions-per-cell must be between 1 and 100")
    with closing(sqlite3.connect(database, timeout=10)) as connection:
        connection.execute("PRAGMA foreign_keys=ON")
        if connection.execute("PRAGMA user_version").fetchone()[0] != 8 or "entry_id" not in {
                row[1] for row in connection.execute("PRAGMA table_info(questions)")}:
            raise ValueError("A fresh single-question schema-8 database is required; reset the old development database first.")
        # Mọi câu và metadata được thêm cùng giao dịch; lỗi kiểm tra hủy toàn bộ lượt seed.
        with connection:
            connection.execute("BEGIN IMMEDIATE")
            assets = {"image": install_asset(connection, media_root, "library-hours-v1.png", "image", "image/png"),
                      "audio": install_asset(connection, media_root, "quick-response-v1.wav", "audio", "audio/wav")}
            existing = {row[0] for row in connection.execute(
                "SELECT json_extract(instructions_json,'$.blocks[0].text') FROM bank_question_details")}
            first_id = connection.execute("SELECT coalesce(max(id),0) FROM bank_question_ids").fetchone()[0]
            created = 0
            for topic_name, category in TOPIC_CATEGORIES.items():
                connection.execute("INSERT INTO topics(name) VALUES(?) ON CONFLICT(name) DO NOTHING", (topic_name,))
                topic = connection.execute("SELECT id FROM topics WHERE name=?", (topic_name,)).fetchone()[0]
                for code, option_count in connection.execute("SELECT code,option_count FROM jlpt_question_types WHERE category=? ORDER BY position", (category,)).fetchall():
                    levels = [row[0] for row in connection.execute("SELECT jlpt_level FROM jlpt_level_question_types WHERE question_type=? ORDER BY jlpt_level", (code,))]
                    inventory = {(level, difficulty): count for level, difficulty, count in connection.execute(
                        "SELECT jlpt_level,difficulty,count(*) FROM questions WHERE question_type=? GROUP BY jlpt_level,difficulty", (code,))}
                    cells = [(level, difficulty) for level in levels for difficulty in range(1, 6)]
                    total = sum(inventory.values())
                    target = len(cells) * questions_per_cell if questions_per_cell is not None else DEFAULT_QUESTIONS_PER_TYPE
                    while total < target:
                        cell = min(cells, key=lambda value: (inventory.get(value, 0), value))
                        level, difficulty = cell
                        serial = 1
                        while f"{PREFIX} · {topic_name} · {level} · {TYPE_NAMES[code]} · Mức {difficulty} · Mẫu {serial:03d}" in existing:
                            serial += 1
                        marker = insert_question(connection, topic, topic_name, level, code, category, option_count, difficulty, serial, assets)
                        existing.add(marker)
                        inventory[cell] = inventory.get(cell, 0) + 1
                        total += 1
                        created += 1
                progress(f"Prepared {topic_name}: {created:,} new standalone questions", flush=True)
            # Chỉ kiểm tra câu vừa tạo; câu cũ có thể đã được admin sửa hoặc tắt.
            ready = connection.execute("SELECT count(*) FROM bank_ready_questions WHERE entry_id>? AND jlpt_options_valid=1", (first_id,)).fetchone()[0]
            if ready != created:
                raise ValueError(f"Readiness failed: {ready}/{created} new standalone questions")
            if connection.execute("PRAGMA foreign_key_check").fetchone() or connection.execute("PRAGMA integrity_check").fetchone() != ('ok',):
                raise ValueError("Database validation failed; seed rolled back.")
            return {"created_questions": created, "questions_per_type": DEFAULT_QUESTIONS_PER_TYPE if questions_per_cell is None else None,
                    "questions_per_cell": questions_per_cell, "media_root": str(media_root)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", nargs="?", type=Path, default=DEFAULT_DATABASE)
    parser.add_argument("--media-root", type=Path, default=DEFAULT_MEDIA_ROOT)
    parser.add_argument("--questions-per-cell", type=int, default=None, help="1–100 standalone questions per level/type/difficulty.")
    args = parser.parse_args()
    try:
        result = seed(args.database, args.media_root, args.questions_per_cell)
    except (OSError, sqlite3.Error, ValueError) as error:
        parser.exit(1, f"Seed failed: {error}\n")
    print(json.dumps(result, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
