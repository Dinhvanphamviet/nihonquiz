# Database NihonQuiz

Phần kho của Việt dùng schema 8 câu đơn mới. Database nhóm cũ không được chuyển đổi hoặc nạp lại. `init_db.py` tạo file mới và từ chối ghi đè file đã tồn tại.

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

Database mới không tạo bảng/view `question_groups`, các view `bank_group_*`, `bank_ready_groups` hoặc trigger tương thích nhóm. Quản lý kho không gọi `exam_plan_group_fits`.

## Ranh giới bàn giao Quân

`schema.sql` vẫn là nguồn DDL dùng chung và fixture lịch sử cho phần Quân. Trình khởi tạo lấy phần tài khoản/catalog và phần đề thi từ tệp đó, thay toàn bộ DDL kho bằng `bank.sql`; không nạp kho nhóm trung gian. Khóa ngoại snapshot nối vào `bank_question_ids`.

Code ghép đề, phòng thi và API đề thi của Quân chưa được sửa. Các view/truy vấn đề thi cũ còn tham chiếu tên nhóm sẽ cần Quân cập nhật; việc tạo/bắt đầu đề và xem lại lịch sử chi tiết chưa được coi là đã tích hợp. Các bảng snapshot của phần Quân vẫn giữ tên hiện tại, nhưng database phát triển mới bắt đầu với dữ liệu đề/lịch sử rỗng.

Lịch sử/thống kê của Việt dùng `attempt_history`, đếm đáp án trên nguồn câu đơn nội bộ `attempt_questions(exam_id,user_id,position,correct_option_position)`; không tự tách mảng câu từ nhóm hoặc đọc kho đang biên tập. Quân giữ các cột này khi đổi nguồn snapshot bên dưới. Cột đáp án đúng chỉ dùng nội bộ; `open_attempt_questions` không xuất cột này và contract API đề thi giữ nguyên.

## Kiểm thử phần Việt

```sh
cd server/sql
python3 -B -m unittest test_seed_mock_bank test_schema.InitializationTest
cd ../tests
make test-bank-questions test-bank-write test-bank-status
python3 -B -m unittest bank_admin_network_test
```

Test TLS chạy trực tiếp schema mới. Regression C giữ fixture lịch sử riêng để kiểm chứng versioning, snapshot và rollback; alias nhóm trong fixture này không có ở database runtime. Hai ca tích hợp TLS phụ thuộc ghép đề/phòng thi được ghi rõ là đang chờ Quân.
