-- Dữ liệu câu đơn mới; không tạo tài khoản hoặc đề/bài làm mẫu.
BEGIN;
INSERT INTO bank_question_ids(id) VALUES (1), (2);
INSERT INTO bank_question_details(id) VALUES (1), (2);
INSERT INTO questions(id,entry_id,position,topic_id,difficulty,prompt_json,correct_option_position)
VALUES (1,1,1,1,1,'{"blocks":[{"type":"text","text":"「ねこ」の意味はどれですか。"}]}',1),
       (2,2,1,2,2,'{"blocks":[{"type":"text","text":"わたしは学生（　）。"}]}',1);
INSERT INTO question_options(question_id,position,content_json) VALUES
(1,1,'{"blocks":[{"type":"text","text":"Con mèo"}]}'),
(1,2,'{"blocks":[{"type":"text","text":"Con chó"}]}'),
(2,1,'{"blocks":[{"type":"text","text":"です"}]}'),
(2,2,'{"blocks":[{"type":"text","text":"ます"}]}');
COMMIT;
