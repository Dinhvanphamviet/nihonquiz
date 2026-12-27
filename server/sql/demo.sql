PRAGMA foreign_keys = ON;
BEGIN IMMEDIATE;

-- Synthetic users. The values below are markers, unusable for authentication.
INSERT INTO users(id, username, display_name, password_hash) VALUES
    (1, 'demo_host', 'Chủ phòng mẫu', 'disabled-demo-account'),
    (2, 'demo_member', 'Thành viên mẫu', 'disabled-demo-account'),
    (3, 'demo_learner', 'Người luyện tập mẫu', 'disabled-demo-account');

INSERT INTO topics(id, name) VALUES
    (1, 'Từ vựng'), (2, 'Ngữ pháp'), (3, 'Đọc hiểu'), (4, 'Nghe hiểu');

INSERT INTO bank_question_ids(id) VALUES (1),(2),(3),(4),(5),(6),(30),(31),(32),(33),(34),(35),(36),(37);
INSERT INTO bank_question_details(id) SELECT id FROM bank_question_ids;
UPDATE bank_question_details SET transcript='お待たせしてすみません。1. いいえ、今来たところです。2. はい、お先に失礼します。3. どうぞ、いただきます。' WHERE id=32;

INSERT INTO assets(id, kind, storage_key, media_type, sha256, byte_size) VALUES
    ('demo-quick-v1', 'audio', 'demo-assets/quick-response-v1.wav', 'audio/wav',
     '4a77a42ec6e197a12d819d1c274975541ea8d7813126aea994cf75711681e07d', 415886),
    ('demo-library-v1', 'image', 'demo-assets/library-hours-v1.png', 'image/png',
     'd8b48b529d39c03aea3c9ee02dfb349db5f03beaf5931e8ee889bcc66db0b194', 13073);

INSERT INTO stimuli(entry_id, position, label, content_json) VALUES
    (30, 1, NULL, '{"blocks":[
        {"type":"paragraph","children":[{"type":"text","text":"昨日、"},
          {"type":"ruby","base":"田中","reading":"たなか"},
          {"type":"text","text":"さんに本を借りました。その本は日本語の本です。"}]},
        {"type":"paragraph","children":[
          {"type":"marked_text","id":"ref_1","label":"①","underline":true,"text":"その本"},
          {"type":"text","text":"はとても面白かったです。"}]}]}'),
    (32, 1, NULL, '{"blocks":[{"type":"audio","asset_version_id":"demo-quick-v1"}]}'),
    (33, 1, '市民図書館', '{"blocks":[{"type":"image","asset_version_id":"demo-library-v1",
         "alt":"市民図書館の開館時間。火～金 9:00～19:00、土・日 10:00～17:00、月 休館。"}]}'),
    (34, 1, NULL, '{"blocks":[{"type":"text",
         "text":"来週の土曜日、駅前で古本の市が開かれます。雨のときは市役所の中で行います。午前十時からで、入場は無料です。"}]}');

-- Mỗi câu đọc có ngữ liệu riêng.
INSERT INTO stimuli SELECT 35,position,label,content_json FROM stimuli WHERE entry_id=30;
INSERT INTO stimuli SELECT 36,position,label,content_json FROM stimuli WHERE entry_id=34;
INSERT INTO stimuli SELECT 37,position,label,content_json FROM stimuli WHERE entry_id=34;

WITH plain(id, entry_id, position, topic_id, jlpt_level, question_type, difficulty, prompt, target, correct) AS (
    VALUES
        (1, 1, 1, 1, 'N5', 'kanji_reading', 1, '「水」 được đọc thế nào?', NULL, 1),
        (2, 2, 1, 1, NULL, NULL, 1, '「犬」 có nghĩa là gì?', NULL, 2),
        (3, 3, 1, 1, NULL, NULL, 3, '「約束」 có nghĩa là gì?', NULL, 3),
        (4, 4, 1, 1, 'N2', 'paraphrase', 5, '「控えめ」 gần nghĩa với từ nào?', NULL, 4),
        (5, 5, 1, 2, 'N5', 'grammar_form', 1, 'Điền trợ từ: わたし＿学生です。', NULL, 4),
        (6, 6, 1, 2, 'N4', 'grammar_form', 3, 'Điền trợ từ: 日本へ行ったこと＿あります。', NULL, 2),
        (7, 30, 1, 3, 'N3', 'reading_short', 1, '①「その本」は何を指していますか。', 'ref_1', 1),
        (8, 30, 2, 3, 'N3', 'reading_short', 3, 'いつ本を借りましたか。', NULL, 2),
        (11, 33, 1, 3, 'N3', 'reading_information', 3, '図書館が休みの日はいつですか。', NULL, 3),
        (12, 34, 1, 3, 'N3', 'reading_short', 1, '市はいつ開かれますか。', NULL, 2),
        (13, 34, 2, 3, 'N3', 'reading_short', 3, '雨のとき、どこで開かれますか。', NULL, 3),
        (14, 34, 3, 3, 'N3', 'reading_short', 5, '入場料はいくらですか。', NULL, 1)
)
INSERT INTO questions
    (id, entry_id, position, topic_id, jlpt_level, question_type, difficulty,
     prompt_json, target_ref_id, correct_option_position)
SELECT id, CASE id WHEN 8 THEN 35 WHEN 13 THEN 36 WHEN 14 THEN 37 ELSE entry_id END, 1, topic_id, jlpt_level, question_type, difficulty,
       json_object('blocks', json_array(json_object('type', 'text', 'text', prompt))), target, correct
FROM plain;

UPDATE questions SET prompt_json=json_set(prompt_json, '$.explanation', 'Chữ 水 đứng riêng được đọc là みず, nghĩa là nước.') WHERE id=1;

INSERT INTO questions
    (id, entry_id, position, topic_id, jlpt_level, question_type, difficulty,
     prompt_json, target_ref_id, correct_option_position)
VALUES
    (9, 31, 1, 2, 'N3', 'sentence_composition', 3, '{"blocks":[
       {"type":"paragraph","children":[{"type":"text","text":"きのう"},
           {"type":"blank","id":"slot_1"},{"type":"blank","id":"slot_2"},
           {"type":"star","id":"slot_3","label":"★"},{"type":"blank","id":"slot_4"},
           {"type":"text","text":"。"}]}]}', 'slot_3', 2),
    (10, 32, 1, 4, 'N3', 'listening_quick', 1, '{"blocks":[]}', NULL, 1);

-- Mỗi câu đọc có ngữ liệu riêng.
WITH plain(question_id, position, text) AS (
    VALUES
        (1, 1, 'みず'), (1, 2, 'ひ'), (1, 3, 'つき'), (1, 4, 'はな'),
        (2, 1, 'Mèo'), (2, 2, 'Chó'), (2, 3, 'Chim'), (2, 4, 'Cá'),
        (3, 1, 'Dự báo'), (3, 2, 'Thời gian'), (3, 3, 'Lời hứa'), (3, 4, 'Biên lai'),
        (4, 1, '派手'), (4, 2, '強引'), (4, 3, '大胆'), (4, 4, '遠慮がち'),
        (5, 1, 'を'), (5, 2, 'で'), (5, 3, 'に'), (5, 4, 'は'),
        (6, 1, 'を'), (6, 2, 'が'), (6, 3, 'と'), (6, 4, 'で'),
        (7, 1, '田中さんに借りた本'), (7, 2, '自分で買った本'), (7, 3, '図書館で借りた本'), (7, 4, '友達にあげた本'),
        (8, 1, '今朝'), (8, 2, '昨日'), (8, 3, '明日'), (8, 4, '先週'),
        (9, 1, '買った'), (9, 2, '本を'), (9, 3, '読みました'), (9, 4, '友だちが'),
        (11, 1, '火曜日'), (11, 2, '水曜日'), (11, 3, '月曜日'), (11, 4, '日曜日'),
        (12, 1, '今週の土曜日'), (12, 2, '来週の土曜日'), (12, 3, '来週の日曜日'), (12, 4, '今週の日曜日'),
        (13, 1, '駅前'), (13, 2, '公園'), (13, 3, '市役所の中'), (13, 4, '本屋の中'),
        (14, 1, '無料'), (14, 2, '百円'), (14, 3, '五百円'), (14, 4, '千円')
)
INSERT INTO question_options(question_id, position, content_json)
SELECT question_id, position, json_object('blocks', json_array(json_object('type', 'text', 'text', text)))
FROM plain;

INSERT INTO question_options(question_id, position, presentation) VALUES
    (10, 1, 'number_only'), (10, 2, 'number_only'), (10, 3, 'number_only');

-- Room 10 demonstrates a finished room, room 11 is still waiting.
-- Practice 20 demonstrates a personal history entry.
INSERT INTO exams
    (id, mode, room_code, owner_id, topic_id, easy_count, medium_count, hard_count, duration_seconds)
VALUES
    (10, 'room', 'JP-101', 1, 1, 1, 1, 1, 600),
    (11, 'room', 'JP-102', 1, NULL, 2, 0, 0, 900),
    (20, 'practice', NULL, 3, 2, 1, 1, 0, 300);

INSERT INTO attempts(exam_id, user_id) VALUES (10, 2);

-- Waiting practice with structured reading, sentence composition, audio and an image.
INSERT INTO exams(id, mode, owner_id, jlpt_level, easy_count, medium_count, hard_count, duration_seconds)
VALUES (21, 'practice', 3, 'N3', 2, 3, 0, 900);

-- Waiting N3 room configured by type. One star question and two independent reading questions.
INSERT INTO exams(id, mode, room_code, owner_id, jlpt_level, selection_mode, duration_seconds)
VALUES (12, 'room', 'JP-103', 1, 'N3', 'by_type', 1800);
INSERT INTO exam_type_quotas(exam_id, question_type, difficulty, quantity) VALUES
    (12, 'sentence_composition', 3, 1),
    (12, 'reading_short', 1, 1),
    (12, 'reading_short', 3, 1);

INSERT INTO exam_sections(exam_id, position, section_code, duration_seconds)
SELECT id, 1, 'custom', duration_seconds FROM exams WHERE id IN (10, 20, 21);

-- Bốc câu đơn theo chỉ tiêu độ khó, không lặp trong một đề.
WITH ranked AS (
    SELECT c.exam_id, c.entry_id,
           row_number() OVER (PARTITION BY c.exam_id,c.selection_difficulty ORDER BY random()) AS pick,
           CASE c.selection_difficulty WHEN 1 THEN e.easy_count WHEN 3 THEN e.medium_count WHEN 5 THEN e.hard_count END AS quota
    FROM exam_question_candidates c JOIN exams e ON e.id=c.exam_id
    WHERE c.exam_id IN (10,20) AND c.entry_id<=6
)
INSERT INTO exam_snapshots(exam_id, section_position, position, entry_id, payload_json)
SELECT r.exam_id,1,row_number() OVER (PARTITION BY r.exam_id ORDER BY random()),r.entry_id,p.payload_json
FROM ranked r JOIN exam_snapshot_source p ON p.entry_id=r.entry_id WHERE r.pick<=r.quota;

INSERT INTO exam_snapshots(exam_id, section_position, position, entry_id, payload_json)
SELECT 21,1,row_number() OVER (ORDER BY q.id),q.entry_id,p.payload_json
FROM questions q JOIN exam_snapshot_source p ON p.entry_id=q.entry_id WHERE q.id BETWEEN 7 AND 11;

UPDATE exams SET started_at = unixepoch() WHERE id IN (10, 20);

-- The host gets all three questions right. The member changes one answer to the correct option.
INSERT INTO answers(exam_id, user_id, position, selected_option_position)
SELECT exam_id, 1, position, correct_option_position FROM exam_questions WHERE exam_id = 10;

INSERT INTO answers(exam_id, user_id, position, selected_option_position)
SELECT exam_id, 2, position, CASE correct_option_position WHEN 1 THEN 2 ELSE 1 END
FROM exam_questions WHERE exam_id = 10 AND position = 1;

INSERT INTO answers(exam_id, user_id, position, selected_option_position)
SELECT exam_id, 2, position, correct_option_position FROM exam_questions WHERE exam_id = 10 AND position = 1
ON CONFLICT(exam_id, user_id, position)
DO UPDATE SET selected_option_position = excluded.selected_option_position;

UPDATE attempts SET submitted_at = unixepoch(), submit_reason = 'manual'
WHERE exam_id = 10 AND user_id = 2 AND submitted_at IS NULL;

-- Closing a room submits any remaining attempts in the same SQLite statement.
UPDATE exams SET closed_at = unixepoch() WHERE id = 10 AND closed_at IS NULL;

INSERT INTO answers(exam_id, user_id, position, selected_option_position)
SELECT exam_id, 3, position, correct_option_position FROM exam_questions WHERE exam_id = 20 AND position = 1;

UPDATE attempts SET submitted_at = unixepoch(), submit_reason = 'manual'
WHERE exam_id = 20 AND user_id = 3 AND submitted_at IS NULL;

UPDATE exams SET closed_at = unixepoch() WHERE id = 20 AND closed_at IS NULL;

COMMIT;
