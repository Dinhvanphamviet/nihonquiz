# Cơ sở dữ liệu NihonQuiz

NihonQuiz dùng SQLite 3.38 trở lên tại server C để lưu tài khoản, ngân hàng câu hỏi, đề thi, bài làm, đáp án và kết quả của chế độ thi phòng và luyện tập. Client Electron giao tiếp với server qua giao thức TCP của dự án. [Giao thức Client–Server](protocol.md)

| Dữ liệu | Bảng và view chính |
| --- | --- |
| Tài khoản | `users` lưu tên đăng nhập duy nhất, tên hiển thị, chuỗi băm mật khẩu có salt và role `user` hoặc `admin`. |
| Phiên đăng nhập | `user_sessions` lưu hash token duy nhất, người dùng, thời điểm tạo, hạn dùng và thời điểm thu hồi. |
| Ngân hàng câu hỏi | `topics`, `jlpt_question_types`, `jlpt_level_question_types`, `bank_question_ids`, `bank_question_details`, `stimuli`, `questions`, `question_options` và `assets` lưu phân loại JLPT, năm mức khó, ngữ liệu và phiên bản tệp hình/audio. |
| Thi phòng và luyện tập | `exams`, `exam_type_quotas`, `exam_sections`, `exam_snapshots` và `room_attempt_snapshots` lưu cấu hình, các phần thi và snapshot đề. |
| Bài làm và đáp án đã chọn | `attempts` và `answers` lưu lượt làm theo tài khoản cùng revision đáp án và lựa chọn theo vị trí trong snapshot. |
| Kết quả và lịch sử | `room_results` và `attempt_history` lấy số câu đúng từ snapshot. |

Schema và dữ liệu mẫu nằm trong `server/sql/`. Mã mở kết nối và bật khóa ngoại nằm trong `server/src/database/`. Server mặc định đọc `server/data/nihonquiz.sqlite` khi chạy từ thư mục `server/`. [Hướng dẫn cài đặt và chạy thử database](../server/sql/README.md)

## Phiên đăng nhập và phân trang đáp án

- Khi đăng nhập, tạo một dòng trong `user_sessions` với hash SHA-256 của chuỗi token ASCII theo protocol, dưới dạng BLOB 32 byte. Đặt `expires_at = created_at + 86400` với cùng mốc Unix timestamp tính bằng giây. Khi tra cứu, so khớp hash và yêu cầu `revoked_at IS NULL` cùng `server_time < expires_at`. Mất mạng chỉ gỡ liên kết socket. Khi logout, ghi `revoked_at` cho phiên hiện tại.
- `users.role` mặc định là `user`. Tài khoản quản trị được cấp `admin` tại server. Quyền chủ phòng tiếp tục dựa trên `exams.owner_id`.
- Ghi đáp án qua `INSERT … ON CONFLICT(exam_id, user_id, position) DO UPDATE` hoặc `UPDATE`. Xóa bằng `DELETE`. Trigger cập nhật `answers_revision` trong cùng giao dịch khi tập lựa chọn thay đổi. Đọc revision, tổng số lựa chọn và các dòng `answers` theo `position > after_position` trong cùng snapshot SQLite của request. Phạm vi đọc luôn gồm cả `exam_id` và `user_id` của người làm.

Database hiện hành gồm 18 bảng. Bảng mẫu thời lượng JLPT đã được bỏ; đề mới chỉ có một phần `custom` với thời lượng người dùng cấu hình. Hai bảng danh mục dạng và trình độ JLPT vẫn dùng để phân loại/lọc câu. Nâng cấp database hiện có bằng [migration](../server/sql/migrate_v8_to_v9.py); quy trình giữ nguyên dữ liệu và tạo backup được mô tả trong [hướng dẫn database](../server/sql/README.md).
