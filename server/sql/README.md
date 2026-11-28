# Cài đặt database NihonQuiz

SQLite chạy trong tiến trình server C. Schema v5 lưu tài khoản, ngân hàng câu hỏi JLPT, cấu hình phòng và lượt luyện tập, đề đã phát, bài làm, đáp án và lịch sử. [Mô tả database](../../docs/database.md)

## Cài đặt và chạy server

Cần GCC, GNU Make, Python 3 và SQLite **3.38 trở lên** cho cả thư viện C và module `sqlite3` của Python. SQLite CLI dùng để kiểm tra trực tiếp file. Trên Ubuntu 24.04 (Linux hoặc WSL), cài các gói sau.

```sh
sudo apt update
sudo apt install build-essential libsqlite3-dev sqlite3 python3
sqlite3 --version
python3 -c "import sqlite3; print(sqlite3.sqlite_version)"
```

Từ thư mục gốc repo, chạy các lệnh sau dưới tài khoản chạy server.

```sh
python3 server/sql/init_db.py
make -C server
make -C server run
```

Trình cài tạo `server/data/nihonquiz.sqlite` nếu chưa có và kiểm tra tính toàn vẹn cùng khóa ngoại trước khi đưa file vào sử dụng. Chạy lại với cùng đường dẫn sẽ báo file đã tồn tại. Khi khởi động, server mở file ở chế độ đọc/ghi, bật khóa ngoại và kiểm tra `user_version = 5`. Chương trình in `NihonQuiz database ready: data/nihonquiz.sqlite` rồi thoát ở bước kiểm tra khởi động. Vòng lặp TCP sẽ dùng kết nối này khi phần mạng được tích hợp.

Có thể truyền đường dẫn khác cho script và server. Đường dẫn tương đối tính từ thư mục hiện tại của từng lệnh. Ví dụ sau tạo database minh họa riêng trong `server/data/`.

```sh
python3 server/sql/init_db.py server/data/demo.sqlite --demo
./server/build/nihonquiz-server server/data/demo.sqlite
sqlite3 -readonly server/data/demo.sqlite 'PRAGMA integrity_check; PRAGMA foreign_key_check; PRAGMA user_version;'
```

Kết quả gồm `ok`, không có dòng lỗi khóa ngoại, và phiên bản `5`. Tài khoản mẫu dùng chuỗi đánh dấu dành cho minh họa. Khi đọc media mẫu, phân giải `storage_key` tương đối từ `server/sql/`. File chạy trong `server/data/` được Git bỏ qua.

## Nâng cấp từ v1–v4

Dừng server trước khi chuyển file chạy. Công cụ đọc file cũ ở chế độ chỉ đọc và tạo file v5 riêng. Chỉ đổi đường dẫn server sau khi đã xác minh file mới. Giữ lại file cũ và media tương ứng để có thể khôi phục.

```sh
python3 server/sql/migrate_v1.py server/data/nihonquiz.sqlite server/data/nihonquiz-v5.sqlite
sqlite3 -readonly server/data/nihonquiz-v5.sqlite 'PRAGMA integrity_check; PRAGMA foreign_key_check; PRAGMA user_version;'
./server/build/nihonquiz-server server/data/nihonquiz-v5.sqlite
```

Với v1, mỗi câu cũ thành một nhóm và cấp N, dạng câu để trống để phân loại sau. Với v1–v3, độ khó `easy`, `medium`, `hard` lần lượt chuyển thành **1, 3, 5**. Với v4, chỉ tiêu phòng được giữ lại. Đề đã phát, thứ tự câu, đáp án và lịch sử điểm được chuyển sang file mới.

## Mức độ bao phủ JLPT N5–N1

Schema hiện tại biểu diễn **21 dạng câu** ở bốn nhóm, với **83 cặp cấp độ–dạng bài**. Cột cấp độ dưới đây liệt kê các cấp có dạng tương ứng. [Bảng phân loại và thời lượng chính thức của JLPT](https://pop.jlpt.jp/e/guideline/testsections.html)

| Nhóm | Dạng câu | Mã trong schema | Cấp độ |
| --- | --- | --- | --- |
| Từ vựng (goi) | Đọc kanji | `kanji_reading` | N5–N1 |
| Từ vựng | Chọn cách viết | `orthography` | N5–N2 |
| Từ vựng | Cấu tạo từ | `word_formation` | N2 |
| Từ vựng | Chọn từ theo ngữ cảnh | `contextual_expression` | N5–N1 |
| Từ vựng | Chọn cách diễn đạt tương đương | `paraphrase` | N5–N1 |
| Từ vựng | Chọn cách dùng từ | `usage` | N4–N1 |
| Ngữ pháp (bunpou) | Chọn mẫu ngữ pháp | `grammar_form` | N5–N1 |
| Ngữ pháp | Sắp xếp câu, chọn mảnh tại ★ | `sentence_composition` | N5–N1 |
| Ngữ pháp | Ngữ pháp trong văn bản | `text_grammar` | N5–N1 |
| Đọc hiểu | Đoạn ngắn | `reading_short` | N5–N1 |
| Đọc hiểu | Đoạn vừa | `reading_medium` | N5–N1 |
| Đọc hiểu | Đoạn dài | `reading_long` | N3, N1 |
| Đọc hiểu | Tổng hợp nhiều văn bản | `reading_integrated` | N2, N1 |
| Đọc hiểu | Hiểu chủ đề hoặc luận điểm | `reading_thematic` | N2, N1 |
| Đọc hiểu | Tra cứu thông tin | `reading_information` | N5–N1 |
| Nghe hiểu | Hiểu nhiệm vụ | `listening_task` | N5–N1 |
| Nghe hiểu | Nắm điểm chính | `listening_points` | N5–N1 |
| Nghe hiểu | Hiểu khái quát | `listening_outline` | N3–N1 |
| Nghe hiểu | Chọn lời nói theo tình huống | `listening_utterance` | N5–N3 |
| Nghe hiểu | Phản hồi nhanh | `listening_quick` | N5–N1 |
| Nghe hiểu | Hiểu tổng hợp | `listening_integrated` | N2, N1 |

Dạng đọc tổng hợp dùng các ngữ liệu A/B theo thứ tự. Dạng nghe tổng hợp có thể dùng một audio cho nhiều câu. Dạng phản hồi nhanh và chọn lời nói theo tình huống dùng ba lựa chọn phát bằng audio. Dạng chọn lời nói theo tình huống còn có hình minh họa. [Hướng dẫn và ví dụ chính thức](https://www.jlpt.jp/e/reference/pdf/guidebook1.pdf)

| Cấp | Số dạng | Các phần thi theo thứ tự (phút) |
| --- | ---: | --- |
| N5 | 14 | Từ vựng 20 → Ngữ pháp và đọc 40 → Nghe 30 |
| N4 | 15 | Từ vựng 25 → Ngữ pháp và đọc 55 → Nghe 35 |
| N3 | 17 | Từ vựng 30 → Ngữ pháp và đọc 70 → Nghe 40 |
| N2 | 19 | Từ vựng, ngữ pháp và đọc 105 → Nghe 50 |
| N1 | 18 | Từ vựng, ngữ pháp và đọc 110 → Nghe 55 |

**Phạm vi hiện tại.** Có thể nhập đề soạn sẵn ở cả năm cấp nếu ngân hàng có đủ nội dung. Khi ghép ngẫu nhiên, công cụ lấp đủ phần thi và khớp tổng số câu từng độ khó. Số câu từng dạng và việc có mặt của mọi dạng trong một đề ghép phụ thuộc ngân hàng và nhóm được chọn. Điểm hiện là số câu đúng. Client và server tương lai phụ trách hiển thị, phát audio theo trình tự, điều khiển phát lại và phân quyền truy cập. Database mẫu có một bài luyện N3 ngắn để minh họa.

## Schema v2 bổ sung gì so với v1

| Nội dung | Schema v1 | Schema v2 |
| --- | --- | --- |
| Phân loại | Chủ đề và độ khó | Thêm cấp N và dạng câu. Khóa ngoại kiểm tra cặp cấp độ–dạng bài. |
| Câu và ngữ liệu | Một trường `prompt` cho mỗi câu | Nhóm câu và ngữ liệu dùng chung theo thứ tự. JSON giữ đoạn văn, ngắt dòng, furigana, bảng, gạch chân, ô trống và ★. |
| Lựa chọn và chấm | Bốn cột `option_a`–`option_d`, đáp án A–D | Mỗi lựa chọn là một dòng, có vị trí và nội dung chữ, hình hoặc chỉ hiện số. Bài làm lưu vị trí lựa chọn trong câu đã phát. |
| Hình và audio | Câu hỏi lưu dưới dạng chữ | `assets` lưu phiên bản, đường dẫn, MIME type, kích thước và SHA-256. Snapshot giữ đúng phiên bản trong đề. |
| Sinh đề và snapshot | Chọn và sao chép từng câu, một thời lượng cho cả đề | Ghép nguyên nhóm, giữ thứ tự câu và phần thi. Snapshot chứa toàn bộ nhóm và được khóa khi bắt đầu. |

## Kiểm tra và tối ưu trong schema v3

- **Lịch sử bài làm.** `attempt_history` lọc snapshot theo `exam_id` bằng index trước khi giải mã JSON và đánh số câu. Điểm vẫn được tính từ bản đề đã phát.
- **Số lựa chọn.** `jlpt_question_types.option_count` quy định 4 lựa chọn cho các dạng thông thường, và 3 lựa chọn chỉ hiện số cho nghe phản hồi nhanh và chọn lời nói theo tình huống. `exam_group_candidates` áp dụng quy tắc khi ghép đề `jlpt`, còn SQLite kiểm tra lại khi bắt đầu đề soạn sẵn. Quiz `custom` cho phép số lựa chọn linh hoạt theo cấu trúc của dạng câu. [FAQ chính thức của JLPT](https://www.jlpt.jp/e/faq/index.html) · [Hướng dẫn dạng bài có audio](https://www.jlpt.jp/e/reference/pdf/guidebook1.pdf)
- **Câu ★.** Nhóm chỉ sẵn sàng khi câu có đúng một node `star` và ba node `blank` cùng một mảng có thứ tự, `target_ref_id` trỏ đến node `star`, và bốn lựa chọn có nội dung. Có thể dùng `bank_ready_groups` để kiểm tra nhóm khi nhập dữ liệu và cột `jlpt_options_valid` để kiểm tra thêm quy tắc lựa chọn của đề JLPT.

## Cấu hình phòng tùy chỉnh theo dạng bài

1. Tạo phòng `custom` với `selection_mode = 'by_type'`, chọn cấp N, chủ đề tùy chọn và thời lượng. Ô **Thêm dạng bài** lấy dữ liệu từ `exam_available_types` theo `exam_id`. View chỉ trả các dạng có nội dung hợp lệ, đang hoạt động, đúng cấp N và chủ đề của phòng.
2. Các cột `available_count`, `level_1_count` đến `level_5_count` và `unrated_count` cho biết số lượng có thể chọn. Đọc hiểu đếm theo bài. Hai bài có tổng năm câu vẫn hiện là hai bài.
3. Ghi chỉ tiêu vào `exam_type_quotas`. Chọn độ khó **1–5** hoặc `NULL` cho bất kỳ độ khó nào. Nếu tạo phòng bằng SQL, ghi phòng và chỉ tiêu trong cùng transaction và rollback nếu có lỗi.
4. Khi lưu chỉ tiêu và khi bắt đầu thi, SQLite kiểm tra lại kho. Công cụ dòng lệnh báo dạng, mức, đơn vị, số lượng cần và số lượng hiện có. Với chỉ tiêu bất kỳ, lượng còn lại được tính sau khi dành đủ cho các mức cụ thể. `exam_type_quota_shortages` cho biết các chỉ tiêu đã lưu hiện bị thiếu nếu kho thay đổi.

| Đơn vị trong danh mục | Cách chọn |
| --- | --- |
| `question` · Câu | Từ vựng, chọn mẫu ngữ pháp và sắp xếp ★. Dùng `questions.difficulty` và lấy nhóm độc lập có đúng một câu. |
| `group` · Bài | Đọc hiểu, nghe hiểu và ngữ pháp trong văn bản. Dùng `question_groups.difficulty` và lấy nguyên nhóm kể cả khi có nhiều câu. Nhóm chưa gắn mức chỉ vào chỉ tiêu bất kỳ độ khó. |

Đề chỉ khóa cấu hình và ghi `question_count` khi bắt đầu. Tổng này đếm từng câu thực tế trong snapshot và dùng làm mẫu số khi chấm. Phòng đang chờ có `question_count = NULL` ở chế độ `by_type`. Chế độ `total` tiếp tục ghép theo tổng số câu, với năm mức lần lượt là `easy_count`, `level_2_count`, `medium_count`, `level_4_count`, `hard_count`.

Khi ghép `total`, công cụ lấy câu độc lập trực tiếp từ từng mức và chỉ tìm tổ hợp cho các nhóm có nhiều câu. Kết quả vẫn phải khớp số câu từng mức, có nội dung ở mọi phần thi và giữ nguyên các nhóm đã chọn.

### Thử phòng N3 theo dạng

Sau khi tạo `server/data/demo.sqlite` bằng `init_db.py --demo`, có thể xem cấu hình phòng `JP-103` số 12.

```sql
SELECT q.question_type, t.selection_unit, q.difficulty, q.quantity
FROM exam_type_quotas AS q
JOIN jlpt_question_types AS t ON t.code = q.question_type
WHERE q.exam_id = 12
ORDER BY t.position, q.difficulty;
```

```sh
python3 server/sql/generate_exam.py server/data/demo.sqlite 12 --start
```

Phòng thi 30 phút chọn một câu ★ mức 3, một bài đọc ngắn mức 2 và một bài đọc ngắn mức 4. Hai bài đọc lần lượt có 2 và 3 câu, nên tổng cộng đề có **6 câu**. Lệnh in `Exam 12: 3 complete groups.`.

Trên một bản demo đang chờ, có thể thay cả cấu hình bằng các cờ `--quota`. Ví dụ sau chỉ lưu cấu hình khi kho có đủ hai bài đọc ngắn.

```sh
python3 server/sql/generate_exam.py server/data/demo.sqlite 12 --quota reading_short any 2
```

Đây là ví dụ SQL tạo một phòng khác bằng tài khoản mẫu số 1. Lấy ID từ `RETURNING` để truyền cho công cụ ghép.

```sql
PRAGMA foreign_keys = ON;
BEGIN IMMEDIATE;
INSERT INTO exams(mode, room_code, owner_id, jlpt_level, selection_mode, duration_seconds)
VALUES ('room', 'JP-104', 1, 'N3', 'by_type', 1800)
RETURNING id;
INSERT INTO exam_type_quotas(exam_id, question_type, difficulty, quantity)
SELECT id, 'reading_short', NULL, 2 FROM exams WHERE room_code = 'JP-104';
COMMIT;
```

## Chạy nhanh với database mẫu

Chạy các lệnh từ thư mục gốc của repo sau khi pull. Dùng SQLite CLI hoặc mở file bằng DB Browser for SQLite.

File [quiz_demo.sqlite](quiz_demo.sqlite) có phòng đã kết thúc `JP-101`, hai phòng chờ `JP-102` và `JP-103`, một lượt luyện tập đã nộp và lượt luyện tập N3 số 21. Bài N3 có đoạn đọc dùng chung, gạch chân, furigana, câu ★, ảnh và bài nghe ba lựa chọn. Nội dung minh họa được soạn cho project.

```sh
sqlite3 -readonly server/sql/quiz_demo.sqlite
```

```sql
SELECT room_code, status, member_count FROM room_list ORDER BY room_code;
SELECT room_code, display_name, correct_count, question_count
FROM room_results ORDER BY room_code, correct_count DESC;
SELECT correct_count, question_count, submit_reason
FROM attempt_history WHERE mode = 'practice';
SELECT position, group_id, question_type, target_ref_id,
       json_array_length(options_json) AS option_count
FROM exam_questions WHERE exam_id = 21 ORDER BY position;
```

Kết quả mong đợi của demo:

- `JP-101` có trạng thái `finished` với hai kết quả **3/3** và **1/3**. `JP-102` và `JP-103` đang `waiting`.
- Lượt luyện tập đã nộp có kết quả **1/2**.
- Bài số 21 có 5 câu. Hai câu đầu dùng chung nhóm 30, câu 1 trỏ tới `ref_1`, câu 3 trỏ tới `slot_3` và câu 4 là `listening_quick` với **3 lựa chọn**. Có thể xem bản đề chờ qua `exam_questions`. View công khai `exam_payload` có dữ liệu sau khi bắt đầu bài.

Gõ `.quit` để thoát SQLite CLI.

## Mô hình đề thi

| Bảng hoặc view | Vai trò |
| --- | --- |
| `jlpt_question_types`, `jlpt_level_question_types`, `jlpt_test_sections` | Danh mục 21 dạng, cặp cấp độ–dạng hợp lệ và thứ tự/thời lượng các phần thi N1–N5 theo [cấu trúc JLPT](https://www.jlpt.jp/e/guideline/testsections.html). |
| `question_groups`, `stimuli` | Nhóm có thể chứa một câu độc lập hoặc nhiều câu dùng chung ngữ liệu. Ngữ liệu có thứ tự và nhãn tùy chọn, ví dụ A/B. Transcript của nhóm dành cho phần xem lại. |
| `questions`, `question_options` | Cấp N, dạng, độ khó, vị trí trong nhóm và ID đích. Lựa chọn theo vị trí, có thể là nội dung hoặc chỉ hiện số. `correct_option_position` trỏ đến lựa chọn của chính câu. Ghi câu và lựa chọn trong cùng transaction vì khóa ngoại đáp án được kiểm tra khi commit. |
| `assets` | Một phiên bản file hình/audio với khóa lưu trữ riêng, MIME type, kích thước và SHA-256. |
| `exams`, `exam_sections`, `exam_groups` | Phòng thi hoặc luyện tập, các phần có thời lượng và bản sao toàn bộ mỗi nhóm. Snapshot giữ ngữ liệu, câu, lựa chọn, đáp án, transcript và metadata phiên bản file. |
| `attempts`, `answers` | Bài làm riêng của từng người. Một đáp án trỏ đến vị trí câu trong đề và vị trí lựa chọn trong câu đó. |

### Nội dung có cấu trúc

Các cột JSON dùng dạng `{"blocks":[...]}`. Ví dụ một đoạn văn có cụm được gạch chân.

```json
{
  "blocks": [
    {
      "type": "paragraph",
      "children": [
        { "type": "text", "text": "昨日、田中さんに本を借りました。" },
        { "type": "marked_text", "id": "ref_1", "label": "①", "underline": true, "text": "その本" },
        { "type": "text", "text": "はとても面白かったです。" }
      ]
    }
  ]
}
```

- `paragraph` chứa các node theo thứ tự. Dùng `line_break` để giữ ngắt dòng và `ruby` với `base`, `reading` để lưu furigana.
- `marked_text`, `blank` và `star` có ID duy nhất trong nhóm. Dùng `target_ref_id` để câu trỏ tới node trong ngữ liệu chung hoặc trong chính câu. Với ngữ pháp trong văn bản, đích là ô trống trong ngữ liệu. Với sắp xếp câu, đặt bốn vị trí theo thứ tự trong cùng mảng `blocks` hoặc `children`. Đích là ★ và đáp án là mảnh câu nằm ở đó.
- `table` chứa các `table_row`, mỗi hàng chứa các `table_cell`. Dùng `children` để giữ thứ tự hàng, ô và nội dung ô. Với thông báo hoặc lịch cần bố cục cố định, có thể dùng node `image`.
- `image` và `audio` mang `asset_version_id`. Một lựa chọn hình dùng node `image` trong nội dung lựa chọn. Lựa chọn chỉ hiện số dùng `presentation = 'number_only'` và `content_json = NULL`. Câu hỏi chỉ phát qua audio có thể dùng `{"blocks":[]}` cho phần chữ.
- SQLite kiểm tra cấu trúc cơ bản, ID tham chiếu, phiên bản file và vị trí câu/lựa chọn trước khi cho phép tạo bản đề. Server nhập liệu cần kiểm tra đầy đủ các trường theo loại node, bố cục bảng, nội dung file, và dùng renderer theo loại node. File lưu ở ngoài SQLite. Với media mẫu, phân giải `storage_key` tương đối từ thư mục `server/sql/`. Khi cập nhật file, lưu nội dung mới dưới khóa mới, thêm phiên bản mới và giữ file cũ cho các snapshot đã phát.

### Ghép đề và phát đề

- `custom` dùng một phần thi với thời lượng tự chọn. Có thể chỉ định cấp N để lọc nhóm. `jlpt` lấy thứ tự và thời lượng của các phần theo cấp độ. Mỗi phần phải có nhóm phù hợp, theo thứ tự dạng JLPT, và tổng số câu từng độ khó phải khớp cấu hình. Có thể nhập một đề soạn sẵn theo thứ tự gốc, hoặc ghép ngẫu nhiên theo cấu hình độ khó từ ngân hàng. Công cụ ghép dùng các nhóm hợp lệ và lấp đủ các phần. Số câu cho từng dạng phụ thuộc nội dung được chọn.
- Công cụ ghép đề dùng cả nhóm, giữ thứ tự bên trong nhóm và báo lỗi nếu không có tổ hợp thỏa cấu hình. Chạy lệnh dưới đây trên file `server/data/demo.sqlite` **đã nạp `demo.sql`** để ghép và bắt đầu phòng `JP-102` trong một transaction. Công cụ sẽ in `Exam 11: 2 complete groups.`. Bỏ `--start` nếu muốn ghép và để phòng ở trạng thái chờ. [Công cụ ghép đề](generate_exam.py)

```sh
python3 server/sql/generate_exam.py server/data/demo.sqlite 11 --start
```

- Khi tích hợp server C, dùng `exam_group_candidates` để tìm nhóm theo phần, chủ đề, cấp độ và cơ cấu độ khó. Khi nhập đề soạn sẵn, điền `exam_sections`, lấy payload từ `bank_group_payloads`, ghi `exam_groups` theo thứ tự rồi cập nhật `started_at` trong cùng transaction. Sau khi bắt đầu, SQLite khóa phần thi và snapshot.
- Bật `PRAGMA foreign_keys = ON` trên mỗi kết nối. Tạo phòng bằng `INSERT` và cập nhật bằng `UPDATE`. Khóa ngoại từ bài làm của chủ phòng chặn `REPLACE` khi thao tác này cố xóa phòng hiện có.
- Kiểm tra tư cách thành viên hoặc quyền sở hữu trước khi phát đề. Dùng `exam_section_payload`, `exam_group_payload` và `exam_payload` để lấy các trường công khai. Server giới hạn dữ liệu trả về theo phần đang thi. SQLite kiểm tra đáp án thuộc câu và phần đang mở. Chỉ dùng `exam_group_review` và đáp án trong `exam_questions` cho chức năng xem lại có kiểm tra quyền.
- Khi đóng phòng, SQLite chốt các bài còn lại. `room_results` và `attempt_history` lưu kết quả theo số câu đúng trong snapshot. JLPT chính thức dùng [điểm chuẩn hóa](https://www.jlpt.jp/e/guideline/pdf/understandingscorereport.pdf).

## Kiểm thử sau khi pull

Chạy bộ kiểm thử với Python 3 dùng SQLite 3.38 trở lên. Các test tạo database trong bộ nhớ, nên có thể chạy ngay sau khi pull mà chưa tạo database chạy server.

```sh
python3 -c "import sqlite3; print(sqlite3.sqlite_version)"
python3 -B -m unittest discover -s database -v
```

Mong đợi `Ran 14 tests` và `OK`. Bộ test kiểm tra 21 dạng, lọc kho theo cấp N, chủ đề và trạng thái, đếm đọc hiểu theo bài, báo thiếu theo mức, ghép `total` với 1.500 ứng viên, chấm điểm, thời gian phần thi và khóa snapshot. Test lịch sử thêm 1.000 đề khác với tổng 100.000 câu để kiểm tra lượng công việc truy vấn bằng số bước SQLite. [Bộ kiểm thử](test_schema.py)

Mở `quiz_demo.sqlite` ở chế độ chỉ đọc rồi chạy thêm các câu sau để kiểm tra file đã pull.

```sql
PRAGMA integrity_check;
PRAGMA foreign_key_check;
PRAGMA user_version;

SELECT jlpt_level, count(*) AS type_count
FROM jlpt_level_question_types
GROUP BY jlpt_level
ORDER BY jlpt_level DESC;
```

Mong đợi `integrity_check` trả về `ok`, `foreign_key_check` trả về 0 dòng, `user_version` trả về `5`, và số dạng theo thứ tự N5 → N1 là **14, 15, 17, 19, 18**.
