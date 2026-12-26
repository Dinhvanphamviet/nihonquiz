-- Kho câu đơn của Việt. Không dựng view hoặc payload tương thích nhóm.
CREATE TABLE bank_question_ids (id INTEGER PRIMARY KEY) STRICT;

CREATE TABLE bank_question_details (
    id INTEGER PRIMARY KEY REFERENCES questions(entry_id) DEFERRABLE INITIALLY DEFERRED,
    instructions_json TEXT NOT NULL DEFAULT '{"blocks":[]}'
        CHECK (CASE WHEN json_valid(instructions_json)
                    THEN json_type(instructions_json, '$.blocks') IS 'array' ELSE 0 END),
    transcript TEXT,
    difficulty INTEGER CHECK (difficulty BETWEEN 1 AND 5),
    is_active INTEGER NOT NULL DEFAULT 1 CHECK (is_active IN (0, 1))
) STRICT;

CREATE TABLE stimuli (
    entry_id INTEGER NOT NULL REFERENCES questions(entry_id) DEFERRABLE INITIALLY DEFERRED,
    position INTEGER NOT NULL CHECK (position > 0),
    label TEXT,
    content_json TEXT NOT NULL CHECK (CASE WHEN json_valid(content_json)
                                      THEN json_type(content_json, '$.blocks') IS 'array'
                                          AND json_array_length(content_json, '$.blocks') > 0
                                      ELSE 0 END),
    PRIMARY KEY (entry_id, position)
) STRICT;

CREATE TABLE questions (
    id INTEGER PRIMARY KEY,
    entry_id INTEGER NOT NULL REFERENCES bank_question_ids(id),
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
    UNIQUE (entry_id), CHECK (position = 1),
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

CREATE VIEW bank_question_documents(entry_id, source, question_id, document) AS
SELECT id, 'instructions', NULL, instructions_json FROM bank_question_details
UNION ALL SELECT entry_id, 'stimulus', NULL, content_json FROM stimuli
UNION ALL SELECT entry_id, 'prompt', id, prompt_json FROM questions
UNION ALL SELECT q.entry_id, 'option', q.id, o.content_json
          FROM question_options AS o JOIN questions AS q ON q.id = o.question_id
          WHERE o.content_json IS NOT NULL;

-- Tách các nút tài liệu để kiểm tra tham chiếu và media khi công bố.
CREATE VIEW bank_question_nodes AS
WITH nodes AS (
    SELECT d.entry_id, d.source, d.question_id, j.path AS parent_path,
           json_type(d.document, j.path) AS parent_type,
           CASE WHEN j.type = 'object' THEN j.value END AS node
    FROM bank_question_documents AS d, json_tree(d.document, '$.blocks') AS j
    WHERE j.type = 'object'
)
SELECT entry_id, source, question_id, node, parent_path, parent_type,
       json_extract(node, '$.type') AS node_type,
       json_extract(node, '$.id') AS ref_id,
       json_extract(node, '$.asset_version_id') AS asset_id
FROM nodes;

-- Điều kiện công bố cho một câu và ngữ liệu riêng của câu đó.
CREATE VIEW bank_ready_questions AS
WITH classified AS (
    SELECT entry_id, jlpt_level, question_type FROM questions WHERE is_active = 1
)
SELECT c.entry_id,
       t.option_count IS NOT NULL AND NOT EXISTS (
           SELECT 1 FROM questions AS q JOIN question_options AS o ON o.question_id = q.id
           WHERE q.entry_id = c.entry_id
           GROUP BY q.id
           HAVING count(*) <> t.option_count OR (
               t.option_count = 3 AND sum(o.presentation = 'number_only') <> t.option_count
           )
       ) AS jlpt_options_valid
FROM classified AS c JOIN bank_question_details AS g ON g.id = c.entry_id
LEFT JOIN jlpt_question_types AS t ON t.code = c.question_type
WHERE g.is_active = 1
  AND NOT EXISTS (
      SELECT 1 FROM questions AS q WHERE q.entry_id = c.entry_id AND (
          NOT EXISTS (
              SELECT count(*) FROM question_options AS o WHERE o.question_id = q.id
              HAVING count(o.position) >= 2
                 AND max(o.position) = count(o.position)
                 AND sum(o.position = q.correct_option_position) = 1
                 AND (q.question_type IS NOT 'sentence_composition'
                      OR (count(o.position) = 4 AND sum(o.presentation = 'content') = 4))
          )
          OR (q.target_ref_id IS NOT NULL AND NOT EXISTS (
              SELECT 1 FROM bank_question_nodes AS n WHERE n.entry_id = c.entry_id
                AND (n.source = 'stimulus' OR (n.source = 'prompt' AND n.question_id = q.id))
                AND n.ref_id = q.target_ref_id AND n.node_type IN ('marked_text', 'blank', 'star')
                AND (q.question_type IS NOT 'sentence_composition'
                     OR (n.source = 'prompt' AND n.node_type = 'star'))
                AND (q.question_type IS NOT 'text_grammar'
                     OR (n.source = 'stimulus' AND n.node_type = 'blank'))
          ))
          OR (q.question_type IN ('sentence_composition', 'text_grammar') AND q.target_ref_id IS NULL)
          OR (q.question_type = 'sentence_composition' AND NOT EXISTS (
              SELECT count(*) FROM bank_question_nodes AS n
              WHERE n.entry_id = q.entry_id AND n.question_id = q.id AND n.source = 'prompt' AND n.node_type IN ('blank', 'star')
              HAVING count(*) = 4 AND sum(n.node_type = 'star') = 1
                 AND min(n.parent_path) = max(n.parent_path) AND min(n.parent_type = 'array') = 1
          ))
          OR (t.category IS NOT 'listening' AND json_array_length(q.prompt_json, '$.blocks') = 0)
      )
  )
  AND NOT EXISTS (
      SELECT 1 FROM bank_question_documents AS d, json_each(d.document, '$.blocks') AS b
      WHERE d.entry_id = c.entry_id AND b.type <> 'object'
  )
  AND NOT EXISTS (
      SELECT 1 FROM bank_question_nodes AS n WHERE n.entry_id = c.entry_id AND (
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
      SELECT 1 FROM bank_question_nodes AS n
      WHERE n.entry_id = c.entry_id AND n.node_type IN ('marked_text', 'blank', 'star')
      GROUP BY n.ref_id HAVING count(*) > 1
  )
  AND (t.category IS NOT 'listening' OR EXISTS (
      SELECT 1 FROM bank_question_nodes AS n WHERE n.entry_id = c.entry_id
        AND n.source IN ('stimulus', 'prompt') AND n.node_type = 'audio'
  ))
  AND (c.question_type IS NOT 'listening_utterance' OR EXISTS (
      SELECT 1 FROM bank_question_nodes AS n WHERE n.entry_id = c.entry_id
        AND n.source IN ('stimulus', 'prompt') AND n.node_type = 'image'
  ))
  AND (t.category IS NOT 'reading' OR (
      SELECT count(*) FROM stimuli AS s WHERE s.entry_id = c.entry_id
  ) >= CASE c.question_type WHEN 'reading_integrated' THEN 2 ELSE 1 END);


-- Câu đơn công khai: không chứa transcript hoặc đường dẫn lưu trữ.
CREATE VIEW bank_public_questions AS
SELECT q.entry_id, json_object(
    'position', q.position, 'jlpt_level', q.jlpt_level, 'question_type', q.question_type,
    'difficulty', q.difficulty, 'prompt', json(q.prompt_json), 'target_ref_id', q.target_ref_id,
    'correct_option_position', q.correct_option_position,
    'options', json((SELECT json_group_array(json(item)) FROM (
        SELECT json_object('position',o.position,'presentation',o.presentation,'content',json(o.content_json)) AS item
        FROM question_options o WHERE o.question_id=q.id ORDER BY o.position))),
    'instructions', json(d.instructions_json),
    'stimuli', json((SELECT json_group_array(json(item)) FROM (
        SELECT json_object('position',s.position,'label',s.label,'content',json(s.content_json)) AS item
        FROM stimuli s WHERE s.entry_id=q.entry_id ORDER BY s.position))),
    'assets', json((SELECT json_group_array(json(item)) FROM (
        SELECT json_object('id',a.id,'kind',a.kind,'media_type',a.media_type,'sha256',a.sha256,'byte_size',a.byte_size) AS item
        FROM assets a WHERE a.id IN (SELECT asset_id FROM bank_question_nodes n
            WHERE n.entry_id=q.entry_id AND n.node_type IN ('image','audio')) ORDER BY a.id)))
) AS payload_json
FROM questions q JOIN bank_question_details d ON d.id=q.entry_id;
