PRAGMA foreign_keys = ON;
BEGIN;

CREATE TABLE users (
    id INTEGER PRIMARY KEY,
    username TEXT NOT NULL COLLATE NOCASE UNIQUE CHECK (length(trim(username)) > 0),
    display_name TEXT NOT NULL CHECK (length(trim(display_name)) > 0),
    -- Lưu chuỗi băm mật khẩu đã mã hóa, gồm thuật toán, tham số và salt.
    password_hash TEXT NOT NULL CHECK (length(password_hash) > 0),
    role TEXT NOT NULL DEFAULT 'user' CHECK (role IN ('user', 'admin'))
) STRICT;

CREATE TABLE user_sessions (
    id INTEGER PRIMARY KEY,
    user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    token_hash BLOB NOT NULL UNIQUE CHECK (length(token_hash) = 32),
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    expires_at INTEGER NOT NULL,
    revoked_at INTEGER,
    CHECK (created_at >= 0 AND expires_at = created_at + 86400
           AND expires_at <= 9007199254740991),
    CHECK (revoked_at IS NULL OR revoked_at BETWEEN created_at AND 9007199254740991)
) STRICT;

CREATE INDEX user_sessions_user ON user_sessions(user_id);

CREATE TRIGGER user_sessions_revoke_once
BEFORE UPDATE ON user_sessions
WHEN NEW.id IS NOT OLD.id OR NEW.user_id IS NOT OLD.user_id
  OR NEW.token_hash IS NOT OLD.token_hash OR NEW.created_at IS NOT OLD.created_at
  OR NEW.expires_at IS NOT OLD.expires_at
  OR (OLD.revoked_at IS NOT NULL AND NEW.revoked_at IS NOT OLD.revoked_at)
BEGIN
    SELECT RAISE(ABORT, 'Session can only be revoked once');
END;

CREATE TABLE topics (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL UNIQUE CHECK (length(trim(name)) > 0)
) STRICT;

-- Nhóm phân loại mô tả dạng câu. Mã phần xác định từng phần thi có thời lượng riêng.
CREATE TABLE jlpt_question_types (
    code TEXT PRIMARY KEY,
    category TEXT NOT NULL CHECK (category IN ('vocabulary', 'grammar', 'reading', 'listening')),
    position INTEGER NOT NULL UNIQUE CHECK (position > 0),
    option_count INTEGER NOT NULL DEFAULT 4 CHECK (option_count IN (3, 4)),
    selection_unit TEXT NOT NULL DEFAULT 'question' CHECK (selection_unit IN ('question', 'group'))
) STRICT;

CREATE TABLE jlpt_level_question_types (
    jlpt_level TEXT NOT NULL CHECK (jlpt_level IN ('N1', 'N2', 'N3', 'N4', 'N5')),
    question_type TEXT NOT NULL REFERENCES jlpt_question_types(code),
    PRIMARY KEY (jlpt_level, question_type)
) STRICT;

CREATE TABLE jlpt_test_sections (
    jlpt_level TEXT NOT NULL CHECK (jlpt_level IN ('N1', 'N2', 'N3', 'N4', 'N5')),
    position INTEGER NOT NULL CHECK (position > 0),
    section_code TEXT NOT NULL,
    duration_seconds INTEGER NOT NULL CHECK (duration_seconds > 0),
    PRIMARY KEY (jlpt_level, position),
    UNIQUE (jlpt_level, section_code)
) STRICT;

INSERT INTO jlpt_question_types(code, category, position) VALUES
    ('kanji_reading', 'vocabulary', 1), ('orthography', 'vocabulary', 2),
    ('word_formation', 'vocabulary', 3), ('contextual_expression', 'vocabulary', 4),
    ('paraphrase', 'vocabulary', 5), ('usage', 'vocabulary', 6),
    ('grammar_form', 'grammar', 7), ('sentence_composition', 'grammar', 8), ('text_grammar', 'grammar', 9),
    ('reading_short', 'reading', 10), ('reading_medium', 'reading', 11), ('reading_long', 'reading', 12),
    ('reading_integrated', 'reading', 13), ('reading_thematic', 'reading', 14), ('reading_information', 'reading', 15),
    ('listening_task', 'listening', 16), ('listening_points', 'listening', 17), ('listening_outline', 'listening', 18),
    ('listening_utterance', 'listening', 19), ('listening_quick', 'listening', 20), ('listening_integrated', 'listening', 21);

UPDATE jlpt_question_types SET option_count = 3
WHERE code IN ('listening_utterance', 'listening_quick');

UPDATE jlpt_question_types SET selection_unit = 'group'
WHERE category IN ('reading', 'listening') OR code = 'text_grammar';

-- https://www.jlpt.jp/e/guideline/testsections.html
WITH levels(jlpt_level) AS (VALUES ('N1'), ('N2'), ('N3'), ('N4'), ('N5'))
INSERT INTO jlpt_level_question_types
SELECT jlpt_level, code
FROM levels CROSS JOIN jlpt_question_types
WHERE CASE code
    WHEN 'orthography' THEN jlpt_level <> 'N1'
    WHEN 'word_formation' THEN jlpt_level = 'N2'
    WHEN 'usage' THEN jlpt_level <> 'N5'
    WHEN 'reading_long' THEN jlpt_level IN ('N1', 'N3')
    WHEN 'reading_integrated' THEN jlpt_level IN ('N1', 'N2')
    WHEN 'reading_thematic' THEN jlpt_level IN ('N1', 'N2')
    WHEN 'listening_outline' THEN jlpt_level IN ('N1', 'N2', 'N3')
    WHEN 'listening_utterance' THEN jlpt_level IN ('N3', 'N4', 'N5')
    WHEN 'listening_integrated' THEN jlpt_level IN ('N1', 'N2')
    ELSE 1 END;

WITH timings(jlpt_level, position, section_code, minutes) AS (
    VALUES ('N1', 1, 'knowledge_reading', 110), ('N1', 2, 'listening', 55),
           ('N2', 1, 'knowledge_reading', 105), ('N2', 2, 'listening', 50),
           ('N3', 1, 'vocabulary', 30), ('N3', 2, 'grammar_reading', 70), ('N3', 3, 'listening', 40),
           ('N4', 1, 'vocabulary', 25), ('N4', 2, 'grammar_reading', 55), ('N4', 3, 'listening', 35),
           ('N5', 1, 'vocabulary', 20), ('N5', 2, 'grammar_reading', 40), ('N5', 3, 'listening', 30)
)
INSERT INTO jlpt_test_sections SELECT jlpt_level, position, section_code, minutes * 60 FROM timings;

-- ID và khóa lưu trữ nhận diện từng phiên bản tệp cố định cả sau khi công bố.
CREATE TABLE assets (
    id TEXT PRIMARY KEY CHECK (length(trim(id)) > 0),
    kind TEXT NOT NULL CHECK (kind IN ('image', 'audio')),
    storage_key TEXT NOT NULL UNIQUE CHECK (length(trim(storage_key)) > 0),
    media_type TEXT NOT NULL CHECK (media_type LIKE kind || '/_%'),
    sha256 TEXT NOT NULL CHECK (length(sha256) = 64 AND sha256 NOT GLOB '*[^0-9a-f]*'),
    byte_size INTEGER NOT NULL CHECK (byte_size > 0)
) STRICT;

CREATE TRIGGER assets_new_version
BEFORE INSERT ON assets
WHEN EXISTS (SELECT 1 FROM assets WHERE id = NEW.id OR storage_key = NEW.storage_key)
BEGIN
    SELECT RAISE(ABORT, 'Asset version and storage key already exist');
END;

CREATE TRIGGER assets_immutable_update BEFORE UPDATE ON assets
BEGIN
    SELECT RAISE(ABORT, 'Create a new asset version');
END;

CREATE TRIGGER assets_immutable_delete BEFORE DELETE ON assets
BEGIN
    SELECT RAISE(ABORT, 'Asset versions must be retained');
END;

CREATE TABLE question_groups (
    id INTEGER PRIMARY KEY,
    instructions_json TEXT NOT NULL DEFAULT '{"blocks":[]}'
        CHECK (CASE WHEN json_valid(instructions_json)
                    THEN json_type(instructions_json, '$.blocks') IS 'array' ELSE 0 END),
    transcript TEXT,
    difficulty INTEGER CHECK (difficulty BETWEEN 1 AND 5),
    is_active INTEGER NOT NULL DEFAULT 1 CHECK (is_active IN (0, 1))
) STRICT;

CREATE TABLE stimuli (
    group_id INTEGER NOT NULL REFERENCES question_groups(id),
    position INTEGER NOT NULL CHECK (position > 0),
    label TEXT,
    content_json TEXT NOT NULL CHECK (CASE WHEN json_valid(content_json)
                                      THEN json_type(content_json, '$.blocks') IS 'array'
                                          AND json_array_length(content_json, '$.blocks') > 0
                                      ELSE 0 END),
    PRIMARY KEY (group_id, position)
) STRICT;

CREATE TABLE questions (
    id INTEGER PRIMARY KEY,
    group_id INTEGER NOT NULL REFERENCES question_groups(id),
    position INTEGER NOT NULL CHECK (position > 0),
    topic_id INTEGER NOT NULL REFERENCES topics(id),
    jlpt_level TEXT,
    question_type TEXT,
    difficulty INTEGER NOT NULL CHECK (difficulty BETWEEN 1 AND 5),
    prompt_json TEXT NOT NULL CHECK (CASE WHEN json_valid(prompt_json)
                                     THEN json_type(prompt_json, '$.blocks') IS 'array' ELSE 0 END),
    target_ref_id TEXT CHECK (length(trim(target_ref_id)) > 0),
    correct_option_position INTEGER NOT NULL CHECK (correct_option_position > 0),
    is_active INTEGER NOT NULL DEFAULT 1 CHECK (is_active IN (0, 1)),
    CHECK ((jlpt_level IS NULL) = (question_type IS NULL)),
    UNIQUE (group_id, position),
    FOREIGN KEY (jlpt_level, question_type) REFERENCES jlpt_level_question_types,
    FOREIGN KEY (id, correct_option_position) REFERENCES question_options(question_id, position)
        DEFERRABLE INITIALLY DEFERRED
) STRICT;

CREATE TABLE question_options (
    question_id INTEGER NOT NULL REFERENCES questions(id),
    position INTEGER NOT NULL CHECK (position > 0),
    presentation TEXT NOT NULL DEFAULT 'content' CHECK (presentation IN ('content', 'number_only')),
    content_json TEXT,
    CHECK (CASE WHEN presentation = 'number_only' THEN content_json IS NULL
                WHEN json_valid(content_json) THEN json_type(content_json, '$.blocks') IS 'array'
                    AND json_array_length(content_json, '$.blocks') > 0
                ELSE 0 END),
    PRIMARY KEY (question_id, position)
) STRICT;

CREATE VIEW bank_group_documents(group_id, source, question_id, document) AS
SELECT id, 'instructions', NULL, instructions_json FROM question_groups
UNION ALL SELECT group_id, 'stimulus', NULL, content_json FROM stimuli
UNION ALL SELECT group_id, 'prompt', id, prompt_json FROM questions
UNION ALL SELECT q.group_id, 'option', q.id, o.content_json
          FROM question_options AS o JOIN questions AS q ON q.id = o.question_id
          WHERE o.content_json IS NOT NULL;

-- Tách các nút tài liệu để kiểm tra tham chiếu và media khi công bố.
CREATE VIEW bank_group_nodes AS
WITH nodes AS (
    SELECT d.group_id, d.source, d.question_id, j.path AS parent_path,
           json_type(d.document, j.path) AS parent_type,
           CASE WHEN j.type = 'object' THEN j.value END AS node
    FROM bank_group_documents AS d, json_tree(d.document, '$.blocks') AS j
    WHERE j.type = 'object'
)
SELECT group_id, source, question_id, node, parent_path, parent_type,
       json_extract(node, '$.type') AS node_type,
       json_extract(node, '$.id') AS ref_id,
       json_extract(node, '$.asset_version_id') AS asset_id
FROM nodes;

-- Mục tạo đề chỉ lấy nhóm đủ điều kiện sử dụng. View lọc kho trước khi C áp dụng cấu hình của
-- từng phòng.
CREATE VIEW bank_ready_groups AS
WITH classified AS (
    SELECT group_id, min(jlpt_level) AS jlpt_level, min(question_type) AS question_type,
           CASE WHEN min(topic_id) = max(topic_id) THEN min(topic_id) END AS topic_id,
           count(*) AS question_count,
           sum(difficulty = 1) AS easy_count, sum(difficulty = 2) AS level_2_count,
           sum(difficulty = 3) AS medium_count, sum(difficulty = 4) AS level_4_count,
           sum(difficulty = 5) AS hard_count, min(difficulty) AS minimum_question_difficulty
    FROM questions GROUP BY group_id
    HAVING min(is_active) = 1 AND max(position) = count(*)
       AND (count(jlpt_level) = 0 OR count(jlpt_level) = count(*))
       AND min(jlpt_level) IS max(jlpt_level) AND min(question_type) IS max(question_type)
)
SELECT c.*, t.category, t.position AS type_position, t.selection_unit,
       CASE WHEN t.selection_unit = 'group' THEN g.difficulty
            WHEN t.selection_unit = 'question' AND c.question_count = 1
            THEN c.minimum_question_difficulty END AS selection_difficulty,
       t.option_count IS NOT NULL AND NOT EXISTS (
           SELECT 1 FROM questions AS q JOIN question_options AS o ON o.question_id = q.id
           WHERE q.group_id = c.group_id
           GROUP BY q.id
           HAVING count(*) <> t.option_count OR (
               t.option_count = 3 AND sum(o.presentation = 'number_only') <> t.option_count
           )
       ) AS jlpt_options_valid
FROM classified AS c JOIN question_groups AS g ON g.id = c.group_id
LEFT JOIN jlpt_question_types AS t ON t.code = c.question_type
WHERE g.is_active = 1
  AND NOT EXISTS (
      SELECT 1 FROM questions AS q WHERE q.group_id = c.group_id AND (
          NOT EXISTS (
              SELECT count(*) FROM question_options AS o WHERE o.question_id = q.id
              HAVING count(o.position) >= 2
                 AND max(o.position) = count(o.position)
                 AND sum(o.position = q.correct_option_position) = 1
                 AND (q.question_type IS NOT 'sentence_composition'
                      OR (count(o.position) = 4 AND sum(o.presentation = 'content') = 4))
          )
          OR (q.target_ref_id IS NOT NULL AND NOT EXISTS (
              SELECT 1 FROM bank_group_nodes AS n WHERE n.group_id = c.group_id
                AND (n.source = 'stimulus' OR (n.source = 'prompt' AND n.question_id = q.id))
                AND n.ref_id = q.target_ref_id AND n.node_type IN ('marked_text', 'blank', 'star')
                AND (q.question_type IS NOT 'sentence_composition'
                     OR (n.source = 'prompt' AND n.node_type = 'star'))
                AND (q.question_type IS NOT 'text_grammar'
                     OR (n.source = 'stimulus' AND n.node_type = 'blank'))
          ))
          OR (q.question_type IN ('sentence_composition', 'text_grammar') AND q.target_ref_id IS NULL)
          OR (q.question_type = 'sentence_composition' AND NOT EXISTS (
              SELECT count(*) FROM bank_group_nodes AS n
              WHERE n.group_id = q.group_id AND n.question_id = q.id AND n.source = 'prompt' AND n.node_type IN ('blank', 'star')
              HAVING count(*) = 4 AND sum(n.node_type = 'star') = 1
                 AND min(n.parent_path) = max(n.parent_path) AND min(n.parent_type = 'array') = 1
          ))
          OR (t.category IS NOT 'listening' AND json_array_length(q.prompt_json, '$.blocks') = 0)
      )
  )
  AND NOT EXISTS (
      SELECT 1 FROM bank_group_documents AS d, json_each(d.document, '$.blocks') AS b
      WHERE d.group_id = c.group_id AND b.type <> 'object'
  )
  AND NOT EXISTS (
      SELECT 1 FROM bank_group_nodes AS n WHERE n.group_id = c.group_id AND (
          n.node_type IS NULL
          OR n.node_type NOT IN ('paragraph', 'text', 'marked_text', 'blank', 'star', 'ruby',
                                 'line_break', 'table', 'table_row', 'table_cell', 'image', 'audio')
          OR (n.node_type IN ('marked_text', 'blank', 'star')
              AND (json_type(n.node, '$.id') IS NOT 'text' OR length(trim(n.ref_id)) = 0))
          OR (n.node_type IN ('text', 'marked_text') AND json_type(n.node, '$.text') IS NOT 'text')
          OR (n.node_type = 'ruby'
              AND (json_type(n.node, '$.base') IS NOT 'text'
                   OR json_type(n.node, '$.reading') IS NOT 'text'))
          OR (n.node_type IN ('paragraph', 'table', 'table_row', 'table_cell') AND (
              json_type(n.node, '$.children') IS NOT 'array'
              OR EXISTS (SELECT 1 FROM json_each(n.node, '$.children') WHERE type <> 'object')
          ))
          OR (n.node_type IN ('image', 'audio') AND NOT EXISTS (
              SELECT 1 FROM assets AS a WHERE a.id = n.asset_id AND a.kind = n.node_type
                AND json_type(n.node, '$.asset_version_id') = 'text'
          ))
      )
  )
  AND NOT EXISTS (
      SELECT 1 FROM bank_group_nodes AS n
      WHERE n.group_id = c.group_id AND n.node_type IN ('marked_text', 'blank', 'star')
      GROUP BY n.ref_id HAVING count(*) > 1
  )
  AND (t.category IS NOT 'listening' OR EXISTS (
      SELECT 1 FROM bank_group_nodes AS n WHERE n.group_id = c.group_id
        AND n.source IN ('stimulus', 'prompt') AND n.node_type = 'audio'
  ))
  AND (c.question_type IS NOT 'listening_utterance' OR EXISTS (
      SELECT 1 FROM bank_group_nodes AS n WHERE n.group_id = c.group_id
        AND n.source IN ('stimulus', 'prompt') AND n.node_type = 'image'
  ))
  AND (t.category IS NOT 'reading' OR (
      SELECT count(*) FROM stimuli AS s WHERE s.group_id = c.group_id
  ) >= CASE c.question_type WHEN 'reading_integrated' THEN 2 ELSE 1 END);

-- Bản chụp chuẩn phía server. Các view công khai bên dưới chỉ lấy những trường được liệt kê.
-- Gom nội dung nhóm, câu, phương án và media thành JSON. C chép JSON này vào snapshot để bài đã
-- phát không phụ thuộc chỉnh sửa về sau trong kho.
CREATE VIEW bank_group_payloads AS
SELECT g.group_id, json_object(
    'instructions', json(b.instructions_json),
    'transcript', b.transcript,
    'stimuli', json((SELECT json_group_array(json(entry)) FROM (
        SELECT json_object('position', s.position, 'label', s.label, 'content', json(s.content_json)) AS entry
        FROM stimuli AS s WHERE s.group_id = g.group_id ORDER BY s.position
    ))),
    'questions', json((SELECT json_group_array(json(entry)) FROM (
        SELECT json_object(
            'id', q.id, 'position', q.position, 'jlpt_level', q.jlpt_level, 'question_type', q.question_type,
            'difficulty', q.difficulty, 'prompt', json(q.prompt_json), 'target_ref_id', q.target_ref_id,
            'correct_option_position', q.correct_option_position,
            'options', json((SELECT json_group_array(json(option_entry)) FROM (
                SELECT json_object('position', o.position, 'presentation', o.presentation,
                                   'content', json(o.content_json)) AS option_entry
                FROM question_options AS o WHERE o.question_id = q.id ORDER BY o.position
            )))
        ) AS entry
        FROM questions AS q WHERE q.group_id = g.group_id ORDER BY q.position
    ))),
    'assets', json((SELECT json_group_array(json(entry)) FROM (
        SELECT json_object('id', a.id, 'kind', a.kind, 'storage_key', a.storage_key,
                           'media_type', a.media_type, 'sha256', a.sha256, 'byte_size', a.byte_size) AS entry
        FROM assets AS a WHERE a.id IN (
            SELECT json_extract(node, '$.asset_version_id') FROM (
                SELECT j.value AS node FROM json_tree(b.instructions_json, '$.blocks') AS j WHERE j.type = 'object'
                UNION ALL
                SELECT j.value FROM stimuli AS s, json_tree(s.content_json, '$.blocks') AS j
                WHERE s.group_id = b.id AND j.type = 'object'
                UNION ALL
                SELECT j.value FROM questions AS q, json_tree(q.prompt_json, '$.blocks') AS j
                WHERE q.group_id = b.id AND j.type = 'object'
                UNION ALL
                SELECT j.value FROM questions AS q JOIN question_options AS o ON o.question_id = q.id,
                     json_tree(o.content_json, '$.blocks') AS j WHERE q.group_id = b.id AND j.type = 'object'
            ) WHERE json_extract(node, '$.type') IN ('image', 'audio')
        ) ORDER BY a.id
    ))),
    'group_difficulty', b.difficulty
) AS payload_json
FROM bank_ready_groups AS g JOIN question_groups AS b ON b.id = g.group_id;

-- Một dòng lưu cấu hình chung của phòng hoặc bài luyện tập. started_at và closed_at dùng để suy
-- ra trạng thái. deadline_at lấy giờ bắt đầu cộng thời lượng.
CREATE TABLE exams (
    id INTEGER PRIMARY KEY,
    mode TEXT NOT NULL CHECK (mode IN ('room', 'practice')),
    room_code TEXT COLLATE NOCASE UNIQUE,
    owner_id INTEGER NOT NULL REFERENCES users(id),
    topic_id INTEGER REFERENCES topics(id),
    exam_format TEXT NOT NULL DEFAULT 'custom' CHECK (exam_format IN ('custom', 'jlpt')),
    jlpt_level TEXT CHECK (jlpt_level IN ('N1', 'N2', 'N3', 'N4', 'N5')),
    selection_mode TEXT NOT NULL DEFAULT 'total' CHECK (selection_mode IN ('total', 'by_type')),
    easy_count INTEGER NOT NULL DEFAULT 0 CHECK (easy_count >= 0),
    level_2_count INTEGER NOT NULL DEFAULT 0 CHECK (level_2_count >= 0),
    medium_count INTEGER NOT NULL DEFAULT 0 CHECK (medium_count >= 0),
    level_4_count INTEGER NOT NULL DEFAULT 0 CHECK (level_4_count >= 0),
    hard_count INTEGER NOT NULL DEFAULT 0 CHECK (hard_count >= 0),
    published_question_count INTEGER CHECK (published_question_count > 0),
    question_count INTEGER GENERATED ALWAYS AS (
        CASE selection_mode WHEN 'by_type' THEN published_question_count
        ELSE easy_count + level_2_count + medium_count + level_4_count + hard_count END
    ) VIRTUAL,
    duration_seconds INTEGER NOT NULL CHECK (duration_seconds > 0),
    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    started_at INTEGER,
    deadline_at INTEGER GENERATED ALWAYS AS (started_at + duration_seconds) VIRTUAL,
    closed_at INTEGER,
    CHECK (
        (selection_mode = 'total' AND question_count > 0 AND published_question_count IS NULL)
        OR (selection_mode = 'by_type' AND exam_format = 'custom' AND jlpt_level IS NOT NULL
            AND easy_count + level_2_count + medium_count + level_4_count + hard_count = 0)
    ),
    CHECK (started_at IS NOT NULL OR published_question_count IS NULL),
    CHECK (exam_format = 'custom' OR jlpt_level IS NOT NULL),
    CHECK ((mode = 'room' AND room_code IS NOT NULL AND length(trim(room_code)) > 0)
        OR (mode = 'practice' AND room_code IS NULL)),
    CHECK (started_at IS NULL OR started_at >= created_at),
    CHECK (closed_at IS NULL OR (started_at IS NOT NULL AND closed_at >= started_at))
) STRICT;

-- Chỉ lập chỉ mục cho bài đã mở nhưng chưa đóng, đúng tập mà timer dùng để tìm bài hết giờ.
CREATE INDEX exams_due ON exams(deadline_at)
    WHERE started_at IS NOT NULL AND closed_at IS NULL;

-- NULL chấp nhận mọi độ khó. Đơn vị chọn của mỗi dạng lấy từ danh mục.
-- Mỗi dòng là số lượng của một dạng câu và độ khó tùy chọn. Ví dụ difficulty NULL nghĩa là có thể
-- lấy từ bất kỳ độ khó nào còn phù hợp.
CREATE TABLE exam_type_quotas (
    exam_id INTEGER NOT NULL REFERENCES exams(id),
    question_type TEXT NOT NULL REFERENCES jlpt_question_types(code),
    difficulty INTEGER CHECK (difficulty BETWEEN 1 AND 5),
    quantity INTEGER NOT NULL CHECK (quantity > 0)
) STRICT;

CREATE UNIQUE INDEX exam_type_quotas_key
    ON exam_type_quotas(exam_id, question_type, coalesce(difficulty, 0));

-- Kho đủ điều kiện trước khi áp dụng số lượng phòng yêu cầu. Mỗi dòng đại diện cho một đơn vị có thể chọn.
CREATE VIEW exam_available_units AS
SELECT e.id AS exam_id, g.*
FROM exams AS e JOIN bank_ready_groups AS g ON g.jlpt_level = e.jlpt_level
WHERE e.selection_mode = 'by_type' AND e.started_at IS NULL
  AND (e.topic_id IS NULL OR g.topic_id = e.topic_id)
  AND (g.selection_unit = 'group' OR g.question_count = 1);

CREATE VIEW exam_available_types AS
SELECT exam_id, question_type, selection_unit, count(*) AS available_count,
       count(CASE WHEN selection_difficulty = 1 THEN 1 END) AS level_1_count,
       count(CASE WHEN selection_difficulty = 2 THEN 1 END) AS level_2_count,
       count(CASE WHEN selection_difficulty = 3 THEN 1 END) AS level_3_count,
       count(CASE WHEN selection_difficulty = 4 THEN 1 END) AS level_4_count,
       count(CASE WHEN selection_difficulty = 5 THEN 1 END) AS level_5_count,
       count(*) - count(selection_difficulty) AS unrated_count
FROM exam_available_units
GROUP BY exam_id, question_type, selection_unit;

-- Yêu cầu không giới hạn độ khó chỉ dùng phần kho còn lại sau khi dành đủ cho yêu cầu có độ khó cụ thể của cùng dạng.
-- Bảo toàn phần kho cho quota khó chọn trước. Ví dụ có 5 đơn vị, trong đó đã dành 2 cho quota độ
-- khó cố định, quota bất kỳ chỉ còn tối đa 3 đơn vị.
CREATE VIEW exam_type_quota_shortages AS
WITH remaining AS (
    SELECT q.exam_id, q.question_type, q.difficulty AS difficulty, t.selection_unit,
           q.quantity AS required_count,
           max(0, (
               SELECT count(*) FROM exam_available_units AS a
               WHERE a.exam_id = q.exam_id AND a.question_type = q.question_type
                 AND (q.difficulty IS NULL OR a.selection_difficulty = q.difficulty)
           ) - CASE WHEN q.difficulty IS NULL THEN (
                   SELECT coalesce(sum(fixed.quantity), 0) FROM exam_type_quotas AS fixed
                   WHERE fixed.exam_id = q.exam_id AND fixed.question_type = q.question_type
                     AND fixed.difficulty IS NOT NULL
               ) ELSE 0 END) AS available_count
    FROM exam_type_quotas AS q JOIN exams AS e ON e.id = q.exam_id
    JOIN jlpt_question_types AS t ON t.code = q.question_type
    WHERE e.started_at IS NULL
)
SELECT * FROM remaining WHERE required_count > available_count;

-- Lưu bố cục đã chốt theo thứ tự phần. Tầng server dùng thời lượng từng phần để xác định phần nào
-- đang mở.
CREATE TABLE exam_sections (
    exam_id INTEGER NOT NULL REFERENCES exams(id),
    position INTEGER NOT NULL CHECK (position > 0),
    section_code TEXT NOT NULL CHECK (section_code IN (
        'custom', 'knowledge_reading', 'vocabulary', 'grammar_reading', 'listening'
    )),
    duration_seconds INTEGER NOT NULL CHECK (duration_seconds > 0),
    PRIMARY KEY (exam_id, position),
    UNIQUE (exam_id, section_code)
) STRICT;

-- Chép nguyên nhóm. Mỗi nhóm xuất hiện tối đa một lần trong một đề.
-- Snapshot gốc được dùng cho chủ phòng và thành viên không có đề riêng. Lưu cả JSON nội dung,
-- không chỉ ID nhóm từ kho.
CREATE TABLE exam_groups (
    exam_id INTEGER NOT NULL,
    section_position INTEGER NOT NULL,
    position INTEGER NOT NULL CHECK (position > 0),
    group_id INTEGER NOT NULL REFERENCES question_groups(id),
    payload_json TEXT NOT NULL CHECK (CASE WHEN json_valid(payload_json)
                                     THEN json_type(payload_json, '$.questions') IS 'array' ELSE 0 END),
    PRIMARY KEY (exam_id, section_position, position),
    UNIQUE (exam_id, group_id),
    FOREIGN KEY (exam_id, section_position) REFERENCES exam_sections(exam_id, position)
        ON DELETE RESTRICT
) STRICT;

CREATE VIEW jlpt_section_categories AS
SELECT 'knowledge_reading' AS section_code, 'vocabulary' AS category
UNION ALL SELECT 'knowledge_reading', 'grammar'
UNION ALL SELECT 'knowledge_reading', 'reading'
UNION ALL SELECT 'vocabulary', 'vocabulary'
UNION ALL SELECT 'grammar_reading', 'grammar'
UNION ALL SELECT 'grammar_reading', 'reading'
UNION ALL SELECT 'listening', 'listening';

-- Tầng bốc đề dùng dữ liệu nhóm ứng viên để so số câu theo độ khó, cấp JLPT, chủ đề và phần thi
-- mà nhóm có thể thuộc về.
CREATE VIEW exam_group_candidates AS
SELECT e.id AS exam_id, s.position AS section_position, g.*
FROM exams AS e JOIN exam_sections AS s ON s.exam_id = e.id
CROSS JOIN bank_ready_groups AS g
WHERE e.started_at IS NULL
  AND (e.topic_id IS NULL OR g.topic_id = e.topic_id)
  AND (e.jlpt_level IS NULL OR g.jlpt_level = e.jlpt_level)
  AND (e.exam_format <> 'jlpt' OR g.jlpt_options_valid)
  AND e.selection_mode = 'total'
  AND (s.section_code = 'custom' OR EXISTS (
      SELECT 1 FROM jlpt_section_categories AS m
      WHERE m.section_code = s.section_code AND m.category = g.category
  ))
UNION ALL
SELECT s.exam_id, s.position, g.group_id, g.jlpt_level, g.question_type, g.topic_id,
       g.question_count, g.easy_count, g.level_2_count, g.medium_count, g.level_4_count,
       g.hard_count, g.minimum_question_difficulty, g.category, g.type_position,
       g.selection_unit, g.selection_difficulty, g.jlpt_options_valid
FROM exam_available_units AS g JOIN exam_sections AS s ON s.exam_id = g.exam_id
WHERE s.section_code = 'custom' AND EXISTS (
    SELECT 1 FROM exam_type_quotas AS q
    WHERE q.exam_id = g.exam_id AND q.question_type = g.question_type
      AND (q.difficulty IS NULL OR q.difficulty = g.selection_difficulty)
);

-- Dùng khi chuyển bài sang trạng thái đang thi. Điểm dựa trên đề đã công bố, nên lần sửa kho sau đó không làm đổi điểm.
CREATE VIEW exam_selected_units AS
SELECT g.exam_id, b.question_type, b.selection_difficulty AS difficulty
FROM exam_groups AS g JOIN bank_ready_groups AS b ON b.group_id = g.group_id
WHERE b.selection_unit = 'group' OR (b.selection_unit = 'question' AND b.question_count = 1);

-- Độ lệch đầu mỗi phần được tính từ giờ bắt đầu bài thi.
CREATE VIEW exam_section_payload AS
SELECT s.exam_id, s.position, s.section_code, s.duration_seconds,
       coalesce(sum(s.duration_seconds) OVER (
           PARTITION BY s.exam_id ORDER BY s.position ROWS BETWEEN UNBOUNDED PRECEDING AND 1 PRECEDING
       ), 0) AS start_offset_seconds
FROM exam_sections AS s JOIN exams AS e ON e.id = s.exam_id
WHERE e.started_at IS NOT NULL;

CREATE VIEW exam_questions AS
SELECT g.exam_id, g.section_position, g.position AS group_position, g.group_id,
       row_number() OVER (PARTITION BY g.exam_id ORDER BY g.section_position, g.position,
                          json_extract(q.value, '$.position')) AS position,
       json_extract(q.value, '$.id') AS question_id,
       json_extract(q.value, '$.position') AS position_in_group,
       json_extract(q.value, '$.jlpt_level') AS jlpt_level,
       json_extract(q.value, '$.question_type') AS question_type,
       json_extract(q.value, '$.difficulty') AS difficulty,
       json_extract(q.value, '$.prompt') AS prompt_json,
       json_extract(q.value, '$.target_ref_id') AS target_ref_id,
       json_extract(q.value, '$.options') AS options_json,
       json_extract(q.value, '$.correct_option_position') AS correct_option_position
FROM exam_groups AS g, json_each(g.payload_json, '$.questions') AS q;

-- Kiểm tra tư cách thành viên ở C trước khi đọc các view dữ liệu công khai.
CREATE VIEW exam_payload AS
SELECT q.exam_id, q.position, q.section_position, q.group_position, q.position_in_group,
       q.jlpt_level, q.question_type, q.prompt_json, q.target_ref_id, q.options_json
FROM exam_questions AS q JOIN exams AS e ON e.id = q.exam_id
WHERE e.started_at IS NOT NULL;

CREATE VIEW exam_group_payload AS
SELECT g.exam_id, g.section_position, g.position AS group_position,
       json_extract(g.payload_json, '$.instructions') AS instructions_json,
       json_extract(g.payload_json, '$.stimuli') AS stimuli_json,
       json_extract(g.payload_json, '$.assets') AS assets_json
FROM exam_groups AS g JOIN exams AS e ON e.id = g.exam_id
WHERE e.started_at IS NOT NULL;

-- Chỉ truy vấn sau khi xác nhận người dùng được phép xem lại bài.
CREATE VIEW exam_group_review AS
SELECT g.exam_id, g.section_position, g.position AS group_position,
       json_extract(g.payload_json, '$.transcript') AS transcript
FROM exam_groups AS g JOIN exams AS e ON e.id = g.exam_id
WHERE e.closed_at IS NOT NULL;

-- Trong phòng chưa bắt đầu, lượt làm đồng thời là bản ghi thành viên phòng chờ.
-- Cặp exam_id và user_id chỉ có một dòng. Khi phòng còn chờ, dòng này là thành viên phòng. Khi
-- thi, nó giữ thời điểm nộp và phiên bản đáp án.
CREATE TABLE attempts (
    -- Lượt của chủ bài còn ngăn REPLACE xóa dòng đề thi đang được tham chiếu.
    exam_id INTEGER NOT NULL REFERENCES exams(id) ON DELETE RESTRICT,
    user_id INTEGER NOT NULL REFERENCES users(id),
    joined_at INTEGER NOT NULL DEFAULT (unixepoch()),
    submitted_at INTEGER,
    submit_reason TEXT CHECK (submit_reason IN ('manual', 'timeout', 'room_closed')),
    answers_revision INTEGER NOT NULL DEFAULT 0 CHECK (answers_revision BETWEEN 0 AND 9007199254740991),
    CHECK ((submitted_at IS NULL) = (submit_reason IS NULL)),
    PRIMARY KEY (exam_id, user_id)
) STRICT;

CREATE INDEX attempts_user_history ON attempts(user_id, submitted_at);

-- Chỉ lưu bản chụp riêng cho thành viên nhận bộ đề khác bản gốc.
-- Bản đề riêng gắn cả mã phòng và người làm. Hai người trong một phòng có thể dùng nhóm khác nhau
-- ở cùng vị trí.
CREATE TABLE room_attempt_groups (
    exam_id INTEGER NOT NULL,
    user_id INTEGER NOT NULL,
    section_position INTEGER NOT NULL,
    position INTEGER NOT NULL CHECK (position > 0),
    group_id INTEGER NOT NULL REFERENCES question_groups(id),
    payload_json TEXT NOT NULL CHECK (CASE WHEN json_valid(payload_json)
                                     THEN json_type(payload_json, '$.questions') IS 'array' ELSE 0 END),
    PRIMARY KEY (exam_id, user_id, section_position, position),
    UNIQUE (exam_id, user_id, group_id),
    FOREIGN KEY (exam_id, user_id) REFERENCES attempts(exam_id, user_id),
    FOREIGN KEY (exam_id, section_position) REFERENCES exam_sections(exam_id, position)
) STRICT;

CREATE INDEX room_attempt_groups_bank_group ON room_attempt_groups(group_id);

-- Vẫn có thể ghi đề riêng khi phòng chưa bắt đầu. Sau khi bắt đầu, các trigger tại đây khóa việc
-- thêm, sửa hoặc xóa nội dung đã phát.
CREATE TRIGGER room_attempt_groups_insert_draft BEFORE INSERT ON room_attempt_groups
WHEN NOT EXISTS (
    SELECT 1 FROM exams WHERE id = NEW.exam_id AND mode = 'room' AND started_at IS NULL
)
BEGIN
    SELECT RAISE(ABORT, 'Room attempt snapshot is locked');
END;

CREATE TRIGGER room_attempt_groups_update_locked BEFORE UPDATE ON room_attempt_groups
BEGIN
    SELECT RAISE(ABORT, 'Room attempt snapshot is immutable');
END;

CREATE TRIGGER room_attempt_groups_delete_draft BEFORE DELETE ON room_attempt_groups
WHEN EXISTS (SELECT 1 FROM exams WHERE id = OLD.exam_id AND started_at IS NOT NULL)
BEGIN
    SELECT RAISE(ABORT, 'Room attempt snapshot is locked');
END;

-- Lượt luyện tập, phòng cũ và thành viên dùng đề gốc đều đọc từ exam_groups.
-- Bước 1: Dùng toàn bộ snapshot riêng nếu người làm có đề riêng.
-- Bước 2: Nếu không có snapshot riêng thì dùng snapshot gốc. Điều kiện NOT EXISTS tránh trộn hai
-- đề vào một lượt.
CREATE VIEW attempt_groups AS
SELECT exam_id, user_id, section_position, position, group_id, payload_json
FROM room_attempt_groups
UNION ALL
SELECT g.exam_id, a.user_id, g.section_position, g.position, g.group_id, g.payload_json
FROM attempts AS a JOIN exam_groups AS g ON g.exam_id = a.exam_id
WHERE NOT EXISTS (
    SELECT 1 FROM room_attempt_groups AS own WHERE own.exam_id = a.exam_id AND own.user_id = a.user_id
);

-- Tách từng câu từ JSON và đánh số lại theo phần, nhóm, câu của đúng người. Câu số 1 của hai
-- thành viên có thể là hai câu khác nhau.
CREATE VIEW attempt_questions AS
SELECT g.exam_id, g.user_id, g.section_position,
       row_number() OVER (PARTITION BY g.exam_id, g.user_id
           ORDER BY g.section_position, g.position, json_extract(q.value, '$.position')) AS position,
       json_extract(q.value, '$.options') AS options_json
FROM attempt_groups AS g CROSS JOIN json_each(g.payload_json, '$.questions') AS q;

-- Giữ các câu thuộc phần đang mở theo đồng hồ SQLite. Ví dụ phần trước dài 600 giây thì khi tròn
-- 600 giây, câu phần trước không còn nằm trong view.
CREATE VIEW open_attempt_questions AS
SELECT q.exam_id, q.user_id, q.position, q.options_json
FROM attempt_questions AS q
JOIN exam_section_payload AS s ON s.exam_id = q.exam_id AND s.position = q.section_position
JOIN exams AS e ON e.id = q.exam_id
WHERE e.closed_at IS NULL
  AND unixepoch() - e.started_at >= s.start_offset_seconds
  AND unixepoch() - e.started_at < s.start_offset_seconds + s.duration_seconds;

-- Mỗi lựa chọn thuộc đúng bài, người và vị trí câu. Đổi lựa chọn cập nhật cùng dòng, còn bỏ chọn
-- thì xóa dòng.
CREATE TABLE answers (
    exam_id INTEGER NOT NULL,
    user_id INTEGER NOT NULL,
    position INTEGER NOT NULL,
    selected_option_position INTEGER NOT NULL CHECK (selected_option_position > 0),
    PRIMARY KEY (exam_id, user_id, position),
    FOREIGN KEY (exam_id, user_id) REFERENCES attempts(exam_id, user_id)
) STRICT;

-- Danh sách chỉ lấy phòng thi, ghép tên chủ và đếm thành viên từ attempts. Ưu tiên finished khi
-- có closed_at, rồi đến running và waiting.
CREATE VIEW room_list AS
SELECT e.id AS exam_id, e.room_code, e.owner_id, u.display_name AS owner_name,
       e.question_count, e.duration_seconds, e.deadline_at,
       (SELECT count(*) FROM attempts AS a WHERE a.exam_id = e.id) AS member_count,
       CASE WHEN e.closed_at IS NOT NULL THEN 'finished'
            WHEN e.started_at IS NOT NULL THEN 'running'
            ELSE 'waiting' END AS status, e.jlpt_level, e.exam_format, e.selection_mode
FROM exams AS e JOIN users AS u ON u.id = e.owner_id
WHERE e.mode = 'room';

-- Lượt còn mở cần đồng thời chưa nộp, phòng chưa đóng, đã bắt đầu và chưa tới hạn.
CREATE VIEW open_attempts AS
SELECT a.exam_id, a.user_id
FROM attempts AS a JOIN exams AS e ON e.id = a.exam_id
WHERE a.submitted_at IS NULL AND e.closed_at IS NULL
  AND e.started_at <= unixepoch() AND unixepoch() < e.deadline_at;

-- Đọc kết quả lượt đã nộp. View đánh số câu theo bản đề của từng người rồi đếm những lựa chọn
-- khớp đáp án đúng; câu bỏ trống không có dòng answers để ghép.
CREATE VIEW attempt_history AS
SELECT a.exam_id, a.user_id, e.mode, e.room_code, e.started_at,
       a.submitted_at, a.submit_reason, e.question_count,
       (SELECT count(*)
        FROM (
            -- Lọc đúng bài này rồi đánh số câu từ bản chụp theo cùng thứ tự với exam_questions.
            SELECT row_number() OVER (
                       ORDER BY g.section_position, g.position, json_extract(item.value, '$.position')
                   ) AS position,
                   json_extract(item.value, '$.correct_option_position') AS correct_option_position
            FROM attempt_groups AS g CROSS JOIN json_each(g.payload_json, '$.questions') AS item
            WHERE g.exam_id = a.exam_id AND g.user_id = a.user_id
        ) AS q
        JOIN answers AS ans ON ans.exam_id = a.exam_id AND ans.user_id = a.user_id
                           AND ans.position = q.position
        WHERE ans.selected_option_position = q.correct_option_position) AS correct_count
FROM attempts AS a JOIN exams AS e ON e.id = a.exam_id
WHERE a.submitted_at IS NOT NULL;

-- Chỉ có kết quả phòng đã đóng. C còn kiểm tư cách thành viên trước khi gọi truy vấn này.
CREATE VIEW room_results AS
SELECT h.*, u.display_name
FROM attempt_history AS h
JOIN exams AS e ON e.id = h.exam_id
JOIN users AS u ON u.id = h.user_id
WHERE e.mode = 'room' AND e.closed_at IS NOT NULL;

CREATE TRIGGER exams_insert_draft
BEFORE INSERT ON exams
WHEN NEW.started_at IS NOT NULL OR NEW.closed_at IS NOT NULL
BEGIN
    SELECT RAISE(ABORT, 'Create exam before starting');
END;

-- Sau khi tạo dòng exams, SQLite tự thêm một lượt cho chủ bài. Trong phòng chờ, đó là thành viên
-- đầu tiên.
CREATE TRIGGER exams_enroll_owner
AFTER INSERT ON exams
BEGIN
    INSERT INTO attempts(exam_id, user_id, joined_at)
    VALUES(NEW.id, NEW.owner_id, NEW.created_at);
END;

-- Khóa các thay đổi làm lệch cấu hình đã công bố. Ví dụ sau khi bắt đầu, không thể đổi thời lượng
-- hoặc dời giờ bắt đầu.
CREATE TRIGGER exams_update_state
BEFORE UPDATE ON exams
WHEN NEW.id IS NOT OLD.id OR NEW.mode IS NOT OLD.mode
  OR NEW.owner_id IS NOT OLD.owner_id OR NEW.room_code IS NOT OLD.room_code
  OR NEW.created_at IS NOT OLD.created_at
  OR (OLD.started_at IS NOT NULL AND (
      NEW.started_at IS NOT OLD.started_at OR NEW.topic_id IS NOT OLD.topic_id
      OR NEW.exam_format IS NOT OLD.exam_format OR NEW.jlpt_level IS NOT OLD.jlpt_level
      OR NEW.selection_mode IS NOT OLD.selection_mode OR NEW.easy_count IS NOT OLD.easy_count
      OR NEW.level_2_count IS NOT OLD.level_2_count OR NEW.medium_count IS NOT OLD.medium_count
      OR NEW.level_4_count IS NOT OLD.level_4_count OR NEW.hard_count IS NOT OLD.hard_count
      OR NEW.duration_seconds IS NOT OLD.duration_seconds))
  OR (NEW.published_question_count IS NOT OLD.published_question_count AND (
      OLD.started_at IS NULL OR OLD.published_question_count IS NOT NULL
      OR NEW.selection_mode <> 'by_type' OR NEW.published_question_count IS NULL
  ))
  OR ((NEW.jlpt_level IS NOT OLD.jlpt_level OR NEW.selection_mode IS NOT OLD.selection_mode)
      AND EXISTS (
          SELECT 1 FROM exam_type_quotas AS q WHERE q.exam_id = OLD.id
            AND (NEW.selection_mode <> 'by_type' OR NOT EXISTS (
                SELECT 1 FROM jlpt_level_question_types AS t
                WHERE t.jlpt_level = NEW.jlpt_level AND t.question_type = q.question_type
            ))
      ))
  OR (OLD.closed_at IS NOT NULL AND NEW.closed_at IS NOT OLD.closed_at)
  OR (NEW.started_at IS NOT NULL AND NEW.started_at > unixepoch())
  OR (NEW.closed_at IS NOT NULL AND NEW.closed_at > unixepoch())
BEGIN
    SELECT RAISE(ABORT, 'Invalid exam state change');
END;

-- Chạy khi started_at đổi từ NULL sang có giờ. Nếu một điều kiện không đạt, thao tác bắt đầu bị
-- hủy trước khi phòng được chuyển sang running.
CREATE TRIGGER exams_validate_start
BEFORE UPDATE OF started_at ON exams
WHEN OLD.started_at IS NULL AND NEW.started_at IS NOT NULL
BEGIN
-- Bước 1: Đảm bảo mốc bắt đầu không sớm hơn lúc thành viên tham gia.
    SELECT RAISE(ABORT, 'Start time predates enrollment')
    WHERE EXISTS (
        SELECT 1 FROM attempts WHERE exam_id = OLD.id AND joined_at > NEW.started_at
    );

-- Bước 2: Kiểm kho theo dạng câu nếu dùng chế độ đó, rồi đối chiếu bố cục các phần với thời lượng
-- và cấu hình.
    SELECT RAISE(ABORT, 'Per-type quotas exceed current question bank inventory')
    WHERE NEW.selection_mode = 'by_type' AND NEW.jlpt_level IS OLD.jlpt_level
      AND NEW.topic_id IS OLD.topic_id AND EXISTS (
          SELECT 1 FROM exam_type_quota_shortages WHERE exam_id = OLD.id
      );

    SELECT RAISE(ABORT, 'Section layout does not match exam configuration')
    WHERE NOT EXISTS (
        SELECT count(*) FROM exam_sections WHERE exam_id = OLD.id
        HAVING sum(duration_seconds) = NEW.duration_seconds
           AND count(*) = CASE NEW.exam_format WHEN 'custom' THEN 1 ELSE (
               SELECT count(*) FROM jlpt_test_sections WHERE jlpt_level = NEW.jlpt_level
           ) END
    )
    OR EXISTS (
        SELECT 1 FROM exam_sections AS s WHERE s.exam_id = OLD.id AND (
            (NEW.exam_format = 'custom' AND (s.position <> 1 OR s.section_code <> 'custom'))
            OR (NEW.exam_format = 'jlpt' AND NOT EXISTS (
                SELECT 1 FROM jlpt_test_sections AS expected
                WHERE expected.jlpt_level = NEW.jlpt_level AND expected.position = s.position
                  AND expected.section_code = s.section_code AND expected.duration_seconds = s.duration_seconds
            ))
            OR NOT EXISTS (
                SELECT count(*) FROM exam_groups AS g
                WHERE g.exam_id = OLD.id AND g.section_position = s.position
                HAVING max(g.position) = count(*)
            )
        )
    );

-- Bước 3: Kiểm bản đề gốc đã chép đúng nội dung nhóm ứng viên và nhóm còn hợp lệ với phần, chủ đề
-- và cấp N.
    SELECT RAISE(ABORT, 'Group snapshot is invalid or out of date')
    WHERE EXISTS (
        SELECT 1 FROM exam_groups AS g
        JOIN exam_sections AS s ON s.exam_id = g.exam_id AND s.position = g.section_position
        WHERE g.exam_id = OLD.id AND NOT EXISTS (
            SELECT 1 FROM bank_ready_groups AS b
            JOIN bank_group_payloads AS p ON p.group_id = b.group_id
            WHERE b.group_id = g.group_id AND p.payload_json = g.payload_json
              AND (NEW.topic_id IS NULL OR b.topic_id = NEW.topic_id)
              AND (NEW.jlpt_level IS NULL OR b.jlpt_level = NEW.jlpt_level)
              AND (s.section_code = 'custom' OR EXISTS (
                  SELECT 1 FROM jlpt_section_categories AS m
                  WHERE m.section_code = s.section_code AND m.category = b.category
              ))
        )
    );

-- Bước 4: Đếm lại từng mức độ khó hoặc từng dạng câu theo chế độ phòng yêu cầu.
    SELECT RAISE(ABORT, 'Question snapshot does not match difficulty quotas')
    WHERE NEW.selection_mode = 'total' AND NOT EXISTS (
        SELECT count(*) FROM exam_questions AS q WHERE q.exam_id = OLD.id
        HAVING count(*) = NEW.question_count
           AND sum(q.difficulty = 1) = NEW.easy_count
           AND sum(q.difficulty = 2) = NEW.level_2_count
           AND sum(q.difficulty = 3) = NEW.medium_count
           AND sum(q.difficulty = 4) = NEW.level_4_count
           AND sum(q.difficulty = 5) = NEW.hard_count
    );

    SELECT RAISE(ABORT, 'Group snapshot does not match per-type quotas')
    WHERE NEW.selection_mode = 'by_type' AND (
        -- Phần kiểm tra phía trên đã đối chiếu với kho. Chỉ tạo tập dữ liệu trung gian cho bài này.
        WITH selected AS MATERIALIZED (
            SELECT t.code AS question_type,
                   CASE WHEN t.selection_unit = 'group'
                        THEN json_extract(g.payload_json, '$.group_difficulty')
                        ELSE json_extract(g.payload_json, '$.questions[0].difficulty') END AS difficulty
            FROM exam_groups AS g JOIN jlpt_question_types AS t
              ON t.code = json_extract(g.payload_json, '$.questions[0].question_type')
            WHERE g.exam_id = OLD.id AND (t.selection_unit = 'group'
               OR (t.selection_unit = 'question' AND json_array_length(g.payload_json, '$.questions') = 1))
        )
        SELECT NOT EXISTS (SELECT 1 FROM exam_type_quotas WHERE exam_id = OLD.id)
        OR (SELECT count(*) FROM selected) <>
           (SELECT coalesce(sum(quantity), 0) FROM exam_type_quotas WHERE exam_id = OLD.id)
        OR (SELECT count(*) FROM exam_groups WHERE exam_id = OLD.id) <>
           (SELECT count(*) FROM selected)
        OR EXISTS (
            SELECT q.question_type FROM exam_type_quotas AS q WHERE q.exam_id = OLD.id
            GROUP BY q.question_type
            HAVING sum(q.quantity) <> (
                SELECT count(*) FROM selected AS s WHERE s.question_type = q.question_type
            )
        )
        OR EXISTS (
            SELECT 1 FROM exam_type_quotas AS q WHERE q.exam_id = OLD.id AND q.difficulty IS NOT NULL
              AND q.quantity > (
                  SELECT count(*) FROM selected AS s WHERE s.question_type = q.question_type
                    AND s.difficulty = q.difficulty
              )
        )
    );

-- Bước 5: Với đề JLPT, kiểm thêm số phương án, kiểu hiển thị và thứ tự dạng câu trong từng phần.
    SELECT RAISE(ABORT, 'Option count or presentation does not match JLPT question type')
    WHERE NEW.exam_format = 'jlpt' AND EXISTS (
        -- Đã đối chiếu bản chụp với kho ở trên, nên bước này dùng ngay bản chụp để khỏi quét kho lần nữa.
        SELECT 1 FROM exam_groups AS g, json_each(g.payload_json, '$.questions') AS q
        LEFT JOIN jlpt_question_types AS t ON t.code = json_extract(q.value, '$.question_type')
        WHERE g.exam_id = OLD.id AND (
            t.code IS NULL OR json_array_length(q.value, '$.options') <> t.option_count
            OR (t.option_count = 3 AND EXISTS (
                SELECT 1 FROM json_each(q.value, '$.options') AS o
                WHERE json_extract(o.value, '$.presentation') IS NOT 'number_only'
            ))
        )
    );

    SELECT RAISE(ABORT, 'JLPT question types must follow section order')
    WHERE NEW.exam_format = 'jlpt' AND EXISTS (
        SELECT 1 FROM (
            SELECT t.position AS type_position, lag(t.position) OVER (
                PARTITION BY g.section_position ORDER BY g.position
            ) AS previous_type
            FROM exam_groups AS g JOIN jlpt_question_types AS t
              ON t.code = json_extract(g.payload_json, '$.questions[0].question_type')
            WHERE g.exam_id = OLD.id
        ) WHERE type_position < previous_type
    );
END;

-- Chế độ theo dạng câu có thể đếm theo nhóm. Khi bắt đầu, cộng số câu thực tế trong JSON của các
-- nhóm để khóa tổng câu dùng cho kết quả.
CREATE TRIGGER exams_record_question_count
AFTER UPDATE OF started_at ON exams
WHEN OLD.started_at IS NULL AND NEW.started_at IS NOT NULL AND NEW.selection_mode = 'by_type'
BEGIN
    UPDATE exams SET published_question_count = (
        SELECT sum(json_array_length(payload_json, '$.questions'))
        FROM exam_groups WHERE exam_id = NEW.id
    ) WHERE id = NEW.id;
END;

CREATE TRIGGER exam_type_quotas_insert_draft BEFORE INSERT ON exam_type_quotas
WHEN NOT EXISTS (
    SELECT 1 FROM exams AS e JOIN jlpt_level_question_types AS t ON t.jlpt_level = e.jlpt_level
    WHERE e.id = NEW.exam_id AND t.question_type = NEW.question_type
      AND e.selection_mode = 'by_type' AND e.started_at IS NULL
)
BEGIN
    SELECT RAISE(ABORT, 'Question type is unavailable or exam quotas are locked');
END;

CREATE TRIGGER exam_type_quotas_update_draft BEFORE UPDATE ON exam_type_quotas
WHEN EXISTS (SELECT 1 FROM exams WHERE id = OLD.exam_id AND started_at IS NOT NULL)
  OR NOT EXISTS (
      SELECT 1 FROM exams AS e JOIN jlpt_level_question_types AS t ON t.jlpt_level = e.jlpt_level
      WHERE e.id = NEW.exam_id AND t.question_type = NEW.question_type
        AND e.selection_mode = 'by_type' AND e.started_at IS NULL
  )
BEGIN
    SELECT RAISE(ABORT, 'Question type is unavailable or exam quotas are locked');
END;

CREATE TRIGGER exam_type_quotas_check_insert AFTER INSERT ON exam_type_quotas
WHEN EXISTS (
    SELECT 1 FROM exam_type_quota_shortages AS s
    WHERE s.exam_id = NEW.exam_id AND s.question_type = NEW.question_type
)
BEGIN
    SELECT RAISE(ABORT, 'Per-type quotas exceed current question bank inventory');
END;

CREATE TRIGGER exam_type_quotas_check_update AFTER UPDATE ON exam_type_quotas
WHEN EXISTS (
    SELECT 1 FROM exam_type_quota_shortages AS s
    WHERE s.exam_id = NEW.exam_id AND s.question_type = NEW.question_type
)
BEGIN
    SELECT RAISE(ABORT, 'Per-type quotas exceed current question bank inventory');
END;

CREATE TRIGGER exam_type_quotas_delete_draft BEFORE DELETE ON exam_type_quotas
WHEN EXISTS (SELECT 1 FROM exams WHERE id = OLD.exam_id AND started_at IS NOT NULL)
BEGIN
    SELECT RAISE(ABORT, 'Exam quotas are locked');
END;

CREATE TRIGGER exam_sections_insert_draft BEFORE INSERT ON exam_sections
WHEN EXISTS (SELECT 1 FROM exams WHERE id = NEW.exam_id AND started_at IS NOT NULL)
BEGIN
    SELECT RAISE(ABORT, 'Section layout is locked');
END;

CREATE TRIGGER exam_sections_update_draft BEFORE UPDATE ON exam_sections
WHEN EXISTS (SELECT 1 FROM exams WHERE id IN (OLD.exam_id, NEW.exam_id) AND started_at IS NOT NULL)
BEGIN
    SELECT RAISE(ABORT, 'Section layout is locked');
END;

CREATE TRIGGER exam_sections_delete_draft BEFORE DELETE ON exam_sections
WHEN EXISTS (SELECT 1 FROM exams WHERE id = OLD.exam_id AND started_at IS NOT NULL)
BEGIN
    SELECT RAISE(ABORT, 'Section layout is locked');
END;

CREATE TRIGGER exam_groups_insert_draft BEFORE INSERT ON exam_groups
WHEN EXISTS (SELECT 1 FROM exams WHERE id = NEW.exam_id AND started_at IS NOT NULL)
BEGIN
    SELECT RAISE(ABORT, 'Group snapshot is locked');
END;

CREATE TRIGGER exam_groups_update_draft BEFORE UPDATE ON exam_groups
WHEN EXISTS (SELECT 1 FROM exams WHERE id IN (OLD.exam_id, NEW.exam_id) AND started_at IS NOT NULL)
BEGIN
    SELECT RAISE(ABORT, 'Group snapshot is locked');
END;

CREATE TRIGGER exam_groups_delete_draft BEFORE DELETE ON exam_groups
WHEN EXISTS (SELECT 1 FROM exams WHERE id = OLD.exam_id AND started_at IS NOT NULL)
BEGIN
    SELECT RAISE(ABORT, 'Group snapshot is locked');
END;

-- Phần đang thi được xác định theo bố cục đã chốt của bài.
CREATE VIEW open_exam_questions AS
SELECT q.exam_id, q.position, q.options_json
FROM exam_questions AS q
JOIN exam_section_payload AS s ON s.exam_id = q.exam_id AND s.position = q.section_position
JOIN exams AS e ON e.id = q.exam_id
WHERE e.closed_at IS NULL
  AND unixepoch() - e.started_at >= s.start_offset_seconds
  AND unixepoch() - e.started_at < s.start_offset_seconds + s.duration_seconds;

-- Chỉ thêm lượt trước khi bài bắt đầu. Với luyện tập, người được thêm phải là chủ bài. Với phòng,
-- cho phép thêm thành viên theo điều kiện giờ tham gia.
CREATE TRIGGER attempts_join_waiting
BEFORE INSERT ON attempts
WHEN NEW.submitted_at IS NOT NULL OR NOT EXISTS (
    SELECT 1 FROM exams AS e
    WHERE e.id = NEW.exam_id AND e.started_at IS NULL
      AND NEW.joined_at BETWEEN e.created_at AND unixepoch()
      AND (e.mode = 'room' OR e.owner_id = NEW.user_id)
)
BEGIN
    SELECT RAISE(ABORT, 'Enrollment is closed or unavailable');
END;

-- Lượt đã nộp giữ nguyên. Ba lý do nộp có quy tắc thời điểm khác nhau: nộp tay trước hạn, hết giờ
-- tại deadline, chủ phòng đóng sớm tại giờ đóng.
CREATE TRIGGER attempts_submit_once
BEFORE UPDATE OF exam_id, user_id, joined_at, submitted_at, submit_reason ON attempts
WHEN OLD.submitted_at IS NOT NULL OR NEW.submitted_at IS NULL
  OR NEW.exam_id IS NOT OLD.exam_id OR NEW.user_id IS NOT OLD.user_id
  OR NEW.joined_at IS NOT OLD.joined_at
  OR NEW.answers_revision IS NOT OLD.answers_revision
  OR NOT EXISTS (
      SELECT 1 FROM exams AS e
      WHERE e.id = OLD.exam_id AND NEW.submitted_at BETWEEN e.started_at AND unixepoch()
        AND NEW.submitted_at >= OLD.joined_at
        AND (
          (NEW.submit_reason = 'manual' AND e.closed_at IS NULL
           AND NEW.submitted_at < e.deadline_at AND unixepoch() < e.deadline_at)
          OR (NEW.submit_reason = 'timeout' AND e.closed_at >= e.deadline_at
              AND NEW.submitted_at = e.deadline_at)
          OR (NEW.submit_reason = 'room_closed' AND e.mode = 'room'
              AND NEW.submitted_at = e.closed_at AND e.closed_at < e.deadline_at)
        )
  )
BEGIN
    SELECT RAISE(ABORT, 'Attempt cannot be submitted');
END;

-- Phiên bản chỉ tăng đúng một đơn vị trong lúc lượt còn mở. Client dùng số này để biết trang đáp
-- án đang đọc có bị cũ hay không.
CREATE TRIGGER attempts_revision_step
BEFORE UPDATE OF answers_revision ON attempts
WHEN NEW.answers_revision IS NOT OLD.answers_revision
  AND (NEW.answers_revision IS NOT OLD.answers_revision + 1 OR NOT EXISTS (
      SELECT 1 FROM open_attempts WHERE exam_id = OLD.exam_id AND user_id = OLD.user_id
  ))
BEGIN
    SELECT RAISE(ABORT, 'Invalid answer revision change');
END;

-- Thành viên thường có thể rời phòng khi còn chờ. Lượt của chủ phòng và lượt của phòng đã mở được
-- giữ lại.
CREATE TRIGGER attempts_delete_waiting
BEFORE DELETE ON attempts
WHEN EXISTS (
    SELECT 1 FROM exams
    WHERE id = OLD.exam_id AND (started_at IS NOT NULL OR owner_id = OLD.user_id)
)
BEGIN
    SELECT RAISE(ABORT, 'Attempt is locked');
END;

-- Đóng bài lần đầu sẽ chốt các lượt vẫn còn mở trong cùng giao dịch, kể cả client đã ngắt kết
-- nối.
CREATE TRIGGER exams_finalize_remaining
AFTER UPDATE OF closed_at ON exams
WHEN OLD.closed_at IS NULL AND NEW.closed_at IS NOT NULL
BEGIN
    SELECT RAISE(ABORT, 'An unfinished practice cannot close before its deadline')
    WHERE NEW.mode = 'practice' AND NEW.closed_at < NEW.deadline_at
      AND EXISTS (SELECT 1 FROM attempts WHERE exam_id = NEW.id AND submitted_at IS NULL);

    SELECT RAISE(ABORT, 'Close time predates a submission')
    WHERE EXISTS (
        SELECT 1 FROM attempts WHERE exam_id = NEW.id AND submitted_at > NEW.closed_at
    );

-- Nếu timer chạy muộn, giờ nộp tự động vẫn là deadline. Ví dụ đóng tại 10:05:02 vì hết giờ lúc
-- 10:05:00 thì lượt được ghi nộp lúc 10:05:00.
    UPDATE attempts
    SET submitted_at = min(NEW.deadline_at, NEW.closed_at),
        submit_reason = CASE WHEN NEW.closed_at >= NEW.deadline_at THEN 'timeout'
                             ELSE 'room_closed' END
    WHERE exam_id = NEW.id AND submitted_at IS NULL;
END;

-- Khi ghi lần đầu, kiểm cả lượt còn mở và vị trí lựa chọn thuộc câu ở phần hiện hành của đúng
-- người.
CREATE TRIGGER answers_insert_open
BEFORE INSERT ON answers
BEGIN
    SELECT RAISE(ABORT, 'Attempt is not open for answers')
    WHERE NOT EXISTS (
        SELECT 1 FROM open_attempts WHERE exam_id = NEW.exam_id AND user_id = NEW.user_id
    );
    SELECT RAISE(ABORT, 'Selected option is unavailable in the active section')
    WHERE NOT EXISTS (
        SELECT 1 FROM open_attempt_questions AS q, json_each(q.options_json) AS o
        WHERE q.exam_id = NEW.exam_id AND q.user_id = NEW.user_id AND q.position = NEW.position
          AND json_extract(o.value, '$.position') = NEW.selected_option_position
    );
END;

-- Khi đổi đáp án, giữ nguyên khóa bài, người và câu. Kiểm lại phương án mới từ snapshot của người
-- làm trước khi ghi.
CREATE TRIGGER answers_update_open
BEFORE UPDATE ON answers
BEGIN
    SELECT RAISE(ABORT, 'Attempt is not open for answer changes')
    WHERE NEW.exam_id IS NOT OLD.exam_id OR NEW.user_id IS NOT OLD.user_id
      OR NEW.position IS NOT OLD.position OR NOT EXISTS (
          SELECT 1 FROM open_attempts WHERE exam_id = OLD.exam_id AND user_id = OLD.user_id
      );
    SELECT RAISE(ABORT, 'Selected option is unavailable in the active section')
    WHERE NOT EXISTS (
        SELECT 1 FROM open_attempt_questions AS q, json_each(q.options_json) AS o
        WHERE q.exam_id = NEW.exam_id AND q.user_id = NEW.user_id AND q.position = NEW.position
          AND json_extract(o.value, '$.position') = NEW.selected_option_position
    );
END;

-- Bỏ lựa chọn cũng phải kiểm lượt và phần đang mở. Nhờ đó không thể xóa đáp án của phần đã qua để
-- thay đổi điểm.
CREATE TRIGGER answers_delete_open
BEFORE DELETE ON answers
WHEN NOT EXISTS (
    SELECT 1 FROM open_attempts WHERE exam_id = OLD.exam_id AND user_id = OLD.user_id
) OR NOT EXISTS (
    SELECT 1 FROM open_attempt_questions
    WHERE exam_id = OLD.exam_id AND user_id = OLD.user_id AND position = OLD.position
)
BEGIN
    SELECT RAISE(ABORT, 'Attempt is not open for answer changes');
END;

-- Bản ghi mới, đổi lựa chọn thật sự và xóa lựa chọn đều làm tăng revision. Trigger UPDATE bên
-- dưới bỏ qua trường hợp giá trị thực tế giữ nguyên.
CREATE TRIGGER answers_insert_revision
AFTER INSERT ON answers
BEGIN
    UPDATE attempts SET answers_revision = answers_revision + 1
    WHERE exam_id = NEW.exam_id AND user_id = NEW.user_id;
END;

CREATE TRIGGER answers_update_revision
AFTER UPDATE OF selected_option_position ON answers
WHEN NEW.selected_option_position IS NOT OLD.selected_option_position
BEGIN
    UPDATE attempts SET answers_revision = answers_revision + 1
    WHERE exam_id = NEW.exam_id AND user_id = NEW.user_id;
END;

CREATE TRIGGER answers_delete_revision
AFTER DELETE ON answers
BEGIN
    UPDATE attempts SET answers_revision = answers_revision + 1
    WHERE exam_id = OLD.exam_id AND user_id = OLD.user_id;
END;

PRAGMA user_version = 7;
COMMIT;
