"""Bổ sung kho mẫu lặp lại an toàn, mặc định tối đa 50 câu mỗi dạng trong DB hiện có."""

import argparse
from contextlib import closing
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import random
import sqlite3


SQL_DIR = Path(__file__).resolve().parent
DEFAULT_DATABASE = SQL_DIR.parent / "data" / "nihonquiz.sqlite"
DEFAULT_MEDIA_ROOT = SQL_DIR.parent / "data" / "media"
PREFIX = "NihonQuiz mock v1"
LEGACY_TOPICS = (
    "Đời sống hằng ngày", "Gia đình và bạn bè", "Trường học", "Công việc",
    "Mua sắm", "Ăn uống", "Du lịch", "Giao thông", "Sức khỏe",
    "Văn hóa Nhật Bản", "Thiên nhiên và môi trường", "Công nghệ",
)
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


def group_size(code, unit, serial):
    """Giữ quy tắc nhóm 1/2/3 câu của các mẫu đã có."""
    return 1 if unit == "question" or serial % 2 else 2 + (code in ("reading_long", "listening_integrated"))


def capped_group_plan(connection, kinds, existing):
    """Chỉ bù phần thiếu; tính cả câu tự nhập/tắt và không phụ thuộc nhãn còn đủ hay không."""
    inventory = {}
    for level, code, difficulty, count in connection.execute("""SELECT jlpt_level,question_type,difficulty,count(*)
            FROM questions GROUP BY jlpt_level,question_type,difficulty"""):
        inventory.setdefault(code, {})[level, difficulty] = count
    by_type = {}
    for kind in kinds:
        by_type.setdefault(kind[1], []).append(kind)
    for code, entries in by_type.items():
        cells = inventory.get(code, {}).copy()
        total = sum(cells.values())
        while total < DEFAULT_QUESTIONS_PER_TYPE:
            remaining = DEFAULT_QUESTIONS_PER_TYPE - total
            candidates = []
            for level, _, category, option_count, unit in entries:
                topic_name = next(name for name, value in TOPIC_CATEGORIES.items() if value == category)
                for difficulty in range(1, 6):
                    serial = 1
                    while True:
                        marker = f"{PREFIX} · {topic_name} · {level} · {TYPE_NAMES[code]} · Mức {difficulty} · Mẫu {serial:03d}"
                        size = group_size(code, unit, serial)
                        if marker not in existing and size <= remaining:
                            break
                        serial += 1
                    count = cells.get((level, difficulty), 0)
                    level_count = sum(n for (current, _), n in cells.items() if current == level)
                    # Phủ các ô cấp/độ khó trước, sau đó thêm nhóm nhiều câu nếu còn chỗ.
                    priority = (count > 0, level_count, count, size if count == 0 else -size, level, difficulty)
                    candidates.append((priority, (level, code, category, option_count, unit, difficulty, serial), size))
            _, item, size = min(candidates, key=lambda candidate: candidate[0])
            yield item
            cells[item[0], item[5]] = cells.get((item[0], item[5]), 0) + size
            total += size


def insert_group(connection, topic_id, topic_name, level, code, category, option_count, unit, difficulty, serial, assets):
    marker = f"{PREFIX} · {topic_name} · {level} · {TYPE_NAMES[code]} · Mức {difficulty} · Mẫu {serial:03d}"
    # Every group-based type has singleton and multi-question examples.
    size = group_size(code, unit, serial)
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


def normalize_mock_topics(connection):
    """Reclassify owned mock rows only; retain topic IDs referenced by old exams.

    Snapshot payloads, exam settings, answers and media are never rewritten. A
    referenced topic's displayed name may change, just as with an admin rename.
    Ambiguous ownership or too many historical topic IDs aborts the transaction.
    """
    placeholders = ",".join("?" for _ in LEGACY_TOPICS)
    legacy = dict(connection.execute(f"SELECT id,name FROM topics WHERE name IN ({placeholders})", LEGACY_TOPICS))
    if not legacy:
        return {"normalized_groups": 0, "normalized_questions": 0, "removed_legacy_topics": 0}
    groups = connection.execute("""SELECT id,instructions_json FROM question_groups
        WHERE json_extract(instructions_json,'$.blocks[0].text') LIKE ? ORDER BY id""", (PREFIX + " · %",)).fetchall()
    connection.execute("CREATE TEMP TABLE nq_mock_topic_groups(group_id INTEGER PRIMARY KEY)")
    connection.executemany("INSERT INTO nq_mock_topic_groups VALUES (?)", ((row[0],) for row in groups))
    ids = tuple(legacy)
    placeholders = ",".join("?" for _ in ids)
    if connection.execute(f"""SELECT 1 FROM questions WHERE topic_id IN ({placeholders})
        AND group_id NOT IN (SELECT group_id FROM nq_mock_topic_groups) LIMIT 1""", ids).fetchone():
        raise ValueError("Legacy topics contain non-mock questions; refusing to reclassify user content.")
    if connection.execute(f"SELECT 1 FROM exams WHERE topic_id IN ({placeholders}) AND started_at IS NULL LIMIT 1", ids).fetchone():
        raise ValueError("A waiting exam uses a legacy topic; finish or resolve it before normalizing mock topics.")
    readiness_before = dict(connection.execute("""SELECT group_id,jlpt_options_valid FROM bank_ready_groups
        WHERE group_id IN (SELECT group_id FROM nq_mock_topic_groups)"""))
    fixed = dict(connection.execute("SELECT name,id FROM topics WHERE name IN (?,?,?,?)", TOPICS))
    required = [row[0] for row in connection.execute(
        f"SELECT DISTINCT topic_id FROM exams WHERE topic_id IN ({placeholders}) ORDER BY topic_id", ids)]
    missing = [name for name in TOPICS if name not in fixed]
    if len(required) > len(missing):
        raise ValueError("Historical topic references cannot fit four canonical topics without changing exams.")
    candidates = required + [key for key in legacy if key not in required]
    for name in missing:
        if candidates:
            topic_id = candidates.pop(0)
            connection.execute("UPDATE topics SET name=? WHERE id=?", (name, topic_id))
        else:
            topic_id = connection.execute("INSERT INTO topics(name) VALUES (?)", (name,)).lastrowid
        fixed[name] = topic_id
    category_names = {category: name for name, category in TOPIC_CATEGORIES.items()}
    counters = {}
    question_count = 0
    for group_id, instructions in groups:
        cells = connection.execute("""SELECT DISTINCT q.jlpt_level,q.question_type,t.category,q.difficulty
            FROM questions q LEFT JOIN jlpt_question_types t ON t.code=q.question_type WHERE q.group_id=?""", (group_id,)).fetchall()
        if len(cells) != 1 or cells[0][2] not in category_names:
            raise ValueError(f"Mock group {group_id} was edited or has mixed types; refusing to guess its category.")
        level, code, category, difficulty = cells[0]
        if code not in TYPE_NAMES or level not in ("N1", "N2", "N3", "N4", "N5"):
            raise ValueError(f"Invalid mock catalog for group {group_id}.")
        name = category_names[category]
        key = (level, code, difficulty)
        counters[key] = counters.get(key, 0) + 1
        doc = json.loads(instructions)
        doc["blocks"][0]["text"] = f"{PREFIX} · {name} · {level} · {TYPE_NAMES[code]} · Mức {difficulty} · Mẫu {counters[key]:03d}"
        connection.execute("UPDATE question_groups SET instructions_json=? WHERE id=?",
                           (json.dumps(doc, ensure_ascii=False, separators=(",", ":")), group_id))
        question_count += connection.execute("UPDATE questions SET topic_id=? WHERE group_id=?", (fixed[name], group_id)).rowcount
    removed = 0
    for topic_id in legacy:
        if topic_id not in fixed.values():
            removed += connection.execute("DELETE FROM topics WHERE id=?", (topic_id,)).rowcount
    readiness_after = dict(connection.execute("""SELECT group_id,jlpt_options_valid FROM bank_ready_groups
        WHERE group_id IN (SELECT group_id FROM nq_mock_topic_groups)"""))
    if readiness_after != readiness_before:
        raise ValueError("Normalization changed readiness; seed rolled back.")
    return {"normalized_groups": len(groups), "normalized_questions": question_count, "removed_legacy_topics": removed}


def seed(database, media_root, groups_per_cell=None, progress=print, normalize_legacy_topics=False):
    database = Path(database).resolve()
    media_root = Path(media_root).resolve()
    if not database.is_file():
        raise ValueError(f"Existing database required: {database}")
    if groups_per_cell is not None and not 1 <= groups_per_cell <= 100:
        raise ValueError("groups-per-cell must be between 1 and 100")
    with closing(sqlite3.connect(f"{database.as_uri()}?mode=rw", uri=True, timeout=10)) as connection:
        connection.execute("PRAGMA foreign_keys=ON")
        if connection.execute("PRAGMA user_version").fetchone()[0] not in (6, 7):
            raise ValueError("Schema version 6 or 7 is required; this script does not migrate databases.")
        backup = None
        if normalize_legacy_topics:
            folder = database.parent / "backups"
            folder.mkdir(exist_ok=True)
            stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
            backup = folder / f"{database.stem}-before-topics-{stamp}.sqlite"
            backup.touch(exist_ok=False)
            with closing(sqlite3.connect(backup)) as target:
                connection.backup(target)
                if target.execute("PRAGMA integrity_check").fetchall() != [("ok",)]:
                    raise ValueError("Backup integrity check failed; seed was not started.")
        connection.execute("BEGIN IMMEDIATE")
        try:
            refreshed_views = refresh_bank_views(connection)
            normalized = normalize_mock_topics(connection) if normalize_legacy_topics else {}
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
                topic_kinds = [kind for kind in kinds if kind[2] == TOPIC_CATEGORIES[topic_name]]
                if groups_per_cell is None:
                    plan = capped_group_plan(connection, topic_kinds, existing)
                else:
                    # Chế độ kho lớn chỉ chạy khi người gọi chủ động yêu cầu.
                    plan = ((*kind, difficulty, serial) for kind in topic_kinds
                            for difficulty in range(1, 6) for serial in range(1, groups_per_cell + 1))
                for level, code, category, option_count, unit, difficulty, serial in plan:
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
                    "questions_per_type": DEFAULT_QUESTIONS_PER_TYPE if groups_per_cell is None else None,
                    "groups_per_cell": groups_per_cell,
                    "seed_topics": len(TOPICS), "level_type_pairs": len(kinds), "media_root": str(media_root),
                    "backup": str(backup) if backup else None, **normalized,
                    "refreshed_views": [name for name in refreshed_views if name != "exams_validate_start"],
                    "refreshed_triggers": [name for name in refreshed_views if name == "exams_validate_start"]}
        except BaseException:
            connection.rollback()
            raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", nargs="?", type=Path, default=DEFAULT_DATABASE)
    parser.add_argument("--media-root", type=Path, default=DEFAULT_MEDIA_ROOT)
    parser.add_argument("--groups-per-cell", type=int, default=None,
                        help="Explicit large-bank mode: 1–100 groups per level/type/difficulty; overrides the default 50-question-per-type cap.")
    parser.add_argument("--normalize-legacy-topics", action="store_true", help="Back up, then reclassify old owned mock topics into the four JLPT categories; keep exam rows/snapshots.")
    args = parser.parse_args()
    try:
        result = seed(args.database, args.media_root, args.groups_per_cell, normalize_legacy_topics=args.normalize_legacy_topics)
    except (OSError, sqlite3.Error, ValueError) as error:
        parser.exit(1, f"Seed failed: {error}\n")
    print(json.dumps(result, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
