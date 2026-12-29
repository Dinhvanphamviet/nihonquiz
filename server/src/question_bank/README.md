# Quản trị ngân hàng câu hỏi

Module gồm hai nhóm chức năng:

- `questions/`: quản lý câu hỏi và danh mục; thêm/sửa nội dung, lựa chọn, ngữ liệu, phân loại, bật/tắt và tạo phiên bản khi câu đã được tham chiếu.
- `media/`: quản lý metadata media, đọc chunk để xem trước và vòng đời upload `BEGIN → CHUNK → FINISH/ABORT`.

Mỗi nhóm có handler, service và repository riêng. API công khai vẫn được khai báo trong `server/include/question_bank.h`; router gọi các handler như trước.

Các tiện ích dùng chung nằm ở thư mục này:

| File | Vai trò |
|---|---|
| `bank_internal.h` | Khai báo nội bộ, kiểm tra ID/phân trang/transaction và helper dùng chung |
| `bank_handler_common.c` | Dựng và kiểm tra envelope, phân trang JSON, chuỗi mượn và metadata asset cho hai nhóm handler |
| `bank_validation.c` | Kiểm tra UTF-8, chuẩn hóa tên, kiểm tra bộ lọc và kích thước payload chủ đề |

Phụ thuộc nội bộ đi từ hai nhóm xuống các tiện ích chung. Handler câu hỏi dựng metadata media qua helper chung; việc kiểm tra tham chiếu asset của câu vẫn thuộc `questions/bank_entry_validation.c` vì đây là điều kiện hợp lệ của câu hỏi.

Build server và test dùng danh sách source trong `server/Makefile` và `server/tests/Makefile`.
