# Cơ sở dữ liệu NihonQuiz

NihonQuiz dùng SQLite 3.38 trở lên tại server C để lưu tài khoản, ngân hàng câu hỏi, đề thi, bài làm, đáp án và kết quả của chế độ thi phòng và luyện tập. Client Electron giao tiếp với server qua giao thức TCP của dự án. [Giao thức Client–Server](protocol.md)

| Dữ liệu | Bảng và view chính |
| --- | --- |
| Tài khoản | `users` lưu tên đăng nhập duy nhất, tên hiển thị và chuỗi băm mật khẩu có salt. |
| Ngân hàng câu hỏi | `topics`, `jlpt_question_types`, `question_groups`, `stimuli`, `questions`, `question_options` và `assets` lưu phân loại JLPT, năm mức khó, ngữ liệu và phiên bản tệp hình/audio. |
| Thi phòng và luyện tập | `exams`, `exam_type_quotas`, `exam_sections` và `exam_groups` lưu cấu hình, các phần thi và snapshot đề. |
| Bài làm và đáp án đã chọn | `attempts` và `answers` lưu lượt làm theo tài khoản và lựa chọn theo vị trí trong snapshot. |
| Kết quả và lịch sử | `room_results` và `attempt_history` lấy số câu đúng từ snapshot. |

Schema và dữ liệu mẫu nằm trong `server/sql/`. Mã mở kết nối và bật khóa ngoại nằm trong `server/src/database/`. Server mặc định đọc `server/data/nihonquiz.sqlite` khi chạy từ thư mục `server/`. [Hướng dẫn cài đặt, chạy thử và nâng cấp database](../server/sql/README.md)
