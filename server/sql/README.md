# Database NihonQuiz

Cơ sở dữ liệu hiện hành có 18 bảng, dùng câu đơn và chỉ tạo đề tùy chỉnh. Cấp N5–N1 phân loại/lọc câu hỏi; không phải chế độ thi JLPT. `init_db.py` tạo file mới và từ chối ghi đè file đã tồn tại.

## Nâng cấp database đang dùng

Dừng server, sau đó chạy từ gốc repo trong Ubuntu/WSL:

```sh
python3 -B server/sql/migrate_v8_to_v9.py server/data/nihonquiz-questions-v8.sqlite
```

Migration từ phiên bản 8 lên 9 bỏ bảng mẫu `jlpt_test_sections` và view phân loại phần mẫu, cập nhật view/trigger trong một giao dịch. Tài khoản, phiên, kho, đề, snapshot, đáp án và lịch sử được giữ nguyên. Backup SQLite nằm ở thư mục `backups/` cạnh database. Có thể chạy lại an toàn. Để hoàn tác, dừng server, khôi phục backup cùng phiên bản server trước khi nâng cấp. Tên file database không cần đổi.


## Khởi tạo và seed

Chạy từ thư mục gốc repo trong Ubuntu/WSL:

```sh
python3 -B server/sql/init_db.py server/data/nihonquiz.sqlite
python3 -B server/sql/seed_mock_bank.py server/data/nihonquiz.sqlite --media-root server/data/media
make -C server
```

Seeder thêm tối đa 50 câu mỗi dạng (21 dạng, 1.050 câu nếu kho trống), tính cả câu đã sửa/tắt và lặp lại không tăng kho quá mức. `--questions-per-cell 1` là chế độ chủ động tạo một câu cho mỗi ô cấp/dạng/độ khó. Không còn `--groups-per-cell`, chuẩn hóa chủ đề nhóm hay hỗ trợ schema 6/7.

`init_db.py --demo` chỉ thêm hai câu đơn minh họa; không tạo tài khoản, đề hoặc lịch sử mẫu. Đăng ký tài khoản bằng ứng dụng rồi cấp quyền admin theo hướng dẫn phát triển.

## Cấu trúc kho

- `bank_question_ids`: cấp ID ổn định cho câu và tham chiếu của đề.
- `bank_question_details`: hướng dẫn, transcript, độ khó metadata và cờ bật/tắt của câu.
- `questions.entry_id`: nối nội dung câu với metadata, `UNIQUE(entry_id)` và `CHECK(position=1)` bảo đảm mỗi mục chỉ có một câu.
- `stimuli.entry_id`: ngữ liệu riêng của câu; vị trí ngữ liệu và lựa chọn vẫn là danh sách.
- `bank_question_documents`, `bank_question_nodes`, `bank_ready_questions`: kiểm tra nội dung/media và điều kiện công bố trực tiếp từ bảng câu đơn.
- `bank_public_questions`: JSON một câu công khai để đo frame; không có mảng `questions`, transcript hoặc `storage_key`.

Database mới không tạo bảng/view `question_groups`, các view `bank_group_*`, `bank_ready_groups` hoặc trigger tương thích nhóm. Quản lý kho dùng bộ kiểm kích thước câu đơn.

## Ranh giới bàn giao Quân

`schema.sql` vẫn là nguồn DDL dùng chung cho phần Quân. Trình khởi tạo ghép bank.sql tại marker của tệp schema. Khóa ngoại snapshot nối vào `bank_question_ids`.

Quân đã chuyển bộ ghép và snapshot sang câu đơn. exam_snapshots và room_attempt_snapshots lưu mỗi câu cùng ngữ liệu, media và đáp án nội bộ. Nguồn chọn dùng bank_ready_questions JOIN questions qua entry_id. init_db.py ghép bank.sql tại marker trong schema.sql. DB đang tồn tại được bảo toàn, không chuyển đổi tự động.

GET_EXAM_SECTION dùng items và after_position cho cả thi và xem lại. Việt cập nhật Electron theo docs/protocol.md trước khi dùng server này.

Lịch sử/thống kê của Việt dùng `attempt_history`, đếm đáp án trên nguồn câu đơn nội bộ `attempt_questions(exam_id,user_id,position,correct_option_position)`; không tự tách mảng câu từ nhóm hoặc đọc kho đang biên tập. Quân giữ các cột này khi đổi nguồn snapshot bên dưới. Cột đáp án đúng chỉ dùng nội bộ; `open_attempt_questions` không xuất cột này và chỉ API review được cấp quyền mới trả đáp án đúng.

## Kiểm thử phần Việt

```sh
cd server/sql
python3 -B -m unittest test_seed_mock_bank test_schema.InitializationTest
cd ../tests
make test-bank-questions test-bank-write test-bank-status
python3 -B -m unittest bank_admin_network_test
```

Test C dùng build/test-schema.sql ghép từ cùng schema.sql và bank.sql như runtime. Hai test TLS về versioning và bốc lại đề phòng chờ đã bật.


## Danh mục dạng câu

| Chủ đề | Tên hiển thị | Mã | Cấp độ |
| --- | --- | --- | --- |
| Từ vựng | Đọc kanji | `kanji_reading` | N1, N2, N3, N4, N5 |
| Từ vựng | Chọn cách viết | `orthography` | N2, N3, N4, N5 |
| Từ vựng | Cấu tạo từ | `word_formation` | N2 |
| Từ vựng | Chọn từ theo ngữ cảnh | `contextual_expression` | N1, N2, N3, N4, N5 |
| Từ vựng | Chọn cách diễn đạt tương đương | `paraphrase` | N1, N2, N3, N4, N5 |
| Từ vựng | Chọn cách dùng từ | `usage` | N1, N2, N3, N4 |
| Ngữ pháp | Chọn mẫu ngữ pháp | `grammar_form` | N1, N2, N3, N4, N5 |
| Ngữ pháp | Sắp xếp câu, chọn mảnh tại ★ | `sentence_composition` | N1, N2, N3, N4, N5 |
| Ngữ pháp | Ngữ pháp trong văn bản | `text_grammar` | N1, N2, N3, N4, N5 |
| Đọc hiểu | Đoạn ngắn | `reading_short` | N1, N2, N3, N4, N5 |
| Đọc hiểu | Đoạn vừa | `reading_medium` | N1, N2, N3, N4, N5 |
| Đọc hiểu | Đoạn dài | `reading_long` | N1, N3 |
| Đọc hiểu | Tổng hợp nhiều văn bản | `reading_integrated` | N1, N2 |
| Đọc hiểu | Hiểu chủ đề hoặc luận điểm | `reading_thematic` | N1, N2 |
| Đọc hiểu | Tra cứu thông tin | `reading_information` | N1, N2, N3, N4, N5 |
| Nghe hiểu | Hiểu nhiệm vụ | `listening_task` | N1, N2, N3, N4, N5 |
| Nghe hiểu | Nắm điểm chính | `listening_points` | N1, N2, N3, N4, N5 |
| Nghe hiểu | Hiểu khái quát | `listening_outline` | N1, N2, N3 |
| Nghe hiểu | Chọn lời nói theo tình huống | `listening_utterance` | N3, N4, N5 |
| Nghe hiểu | Phản hồi nhanh | `listening_quick` | N1, N2, N3, N4, N5 |
| Nghe hiểu | Hiểu tổng hợp | `listening_integrated` | N1, N2 |
