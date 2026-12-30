# Danh mục sơ đồ tính năng NihonQuiz

Các sơ đồ của Nguyễn Minh Quân bám code main tại commit **0bba580** (schema v9).
Mẫu trình bày lấy từ các tài liệu của Đinh Văn Phạm Việt: Mermaid nền sáng, sequence theo tầng
Client Main → Router/Handler → Service → Repository/SQLite, cùng bảng **Thứ tự đọc code**.

## 1. Các tính năng Quân phụ trách

| Mục phân công | Tính năng | Tài liệu |
| --- | --- | --- |
| 2 | Socket không chặn, select, TLS, router, HELLO/PING, hàng gửi và dọn kết nối | [Socket server](socket-server.md) |
| 7 | Tạo phòng và kiểm kho trước khi tạo | [CREATE_ROOM](create-room.md) |
| 8 | Danh sách phòng, filter, phân trang và refresh theo event | [LIST_ROOMS](list-rooms.md) |
| 9 | Tham gia, xem phòng/thành viên và rời phòng | [JOIN/GET/LIST_MEMBERS/LEAVE](room-membership.md) |
| 10 | Bắt đầu/kết thúc phòng, timer và chuyển phần | [Vòng đời thi](exam-lifecycle.md) |
| 11 | Lưu/đổi/xóa đáp án, revision và đồng bộ cùng user | [Quản lý đáp án](answer-management.md) |
| 12 | Nộp sớm, tự chốt, khóa lượt và tính điểm | [Nộp/chấm bài](exam-submission.md) |
| 13 | Quyền và trang kết quả phòng đã đóng | [Kết quả phòng](room-results.md) |
| 14 | Log request/connection/session/deadline/application | [Logger](logging.md) |

## 2. Các phần dùng chung Quân triển khai

| Task | Nội dung | Tài liệu |
| --- | --- | --- |
| T02 | Cấu hình, mở/dọn DB/log/TLS, signal và registry | [Cấu hình và vòng đời server](server-lifecycle.md) |
| T09.1 | LIST_TOPICS, LIST_QUESTION_TYPES, kiểm quota, chọn câu, snapshot và biến thể đề | [Danh mục và ghép đề](exam-selection.md) |
| T10 | GET_EXAM, GET_EXAM_SECTION, GET_ASSET và điểm nối khôi phục bài | [Nội dung và media](exam-content-media.md) |

T16 là công việc kiểm thử chung, xem [nghiệm thu local](../t16-local-acceptance.md),
[báo cáo nghiệm thu server](../server-v1-acceptance.md) và [báo cáo test server](../server-full-test-report.md).
Các sơ đồ này mô tả luồng nghiệp vụ, không thay thế bằng chứng kiểm thử trong các báo cáo.

## 3. Sơ đồ của Việt và các điểm tích hợp

| Phần Việt phụ trách | Tài liệu có sẵn |
| --- | --- |
| Codec truyền dòng và ranh giới frame | [stream-processing.md](stream-processing.md) |
| Đăng ký, xem và sửa hồ sơ | [account-management.md](account-management.md) |
| Đăng nhập, token, logout và resume | [login-session.md](login-session.md) |
| Kiểm quyền dùng chung | [access-control.md](access-control.md) |
| START_PRACTICE gọi bộ ghép/lõi exam của Quân | [start-practice-server.md](start-practice-server.md) |
| Quản trị kho câu hỏi và media | [question-bank-management.md](question-bank-management.md) |
| Lịch sử cá nhân và thống kê | [history-statistics.md](history-statistics.md) |

GET_EXAM_ANSWERS/answer reader, LIST_MY_EXAMS, lịch sử, UI/IPC và client tải media là phần Việt.
Trong sơ đồ của Quân, chúng chỉ xuất hiện để giải thích luồng gọi/khôi phục; trách nhiệm module không đổi.

## 4. Cách đọc

1. Bắt đầu từ [vòng đời server](server-lifecycle.md), [socket](socket-server.md), rồi [logger](logging.md).
2. Theo luồng phòng: [tạo](create-room.md) → [danh sách](list-rooms.md) → [tham gia](room-membership.md) → [bắt đầu](exam-lifecycle.md).
3. Theo luồng bài: [nội dung/media](exam-content-media.md) → [đáp án](answer-management.md) → [nộp/chấm](exam-submission.md) → [kết quả phòng](room-results.md).
4. Đọc [bộ ghép](exam-selection.md) khi muốn hiểu CREATE_ROOM, START_ROOM và START_PRACTICE dùng chung gì.
5. Trong từng file, dùng bảng **Thứ tự đọc code** để tìm hàm; các đường dẫn tương đối dùng được trên GitHub và Markdown preview.

**Quy ước:** mũi tên diễn tả lời gọi/trao đổi logic, không có nghĩa mỗi mũi tên tương ứng một TCP packet.
Các bước có thể lỗi chỉ đi tiếp khi bước trước thành công; không mở được transaction thì trả ngay.
Các nhánh rollback chỉ áp dụng với transaction đã mở. Service giữ transaction; helper _tx và SAVEPOINT
không commit thay service. Event nghiệp vụ chỉ được bàn giao sau commit; xếp hàng gửi không chứng minh
client đã nhận, và lỗi gửi không đảo ngược thay đổi DB đã commit.

**Phạm vi hiện tại:** kho câu đơn, đề custom một phần, quota tính theo câu. Không vẽ tính năng hẹn giờ
bắt đầu phòng đang ở bản WIP/stash hay mẫu mô phỏng JLPT đã bỏ khỏi main. Timer chốt bài sau deadline
là chức năng khác với lịch hẹn mở phòng.

## 5. Kiểm tra tài liệu

Đã phân tích **28 khối Mermaid** bằng thư viện Mermaid 11 và kiểm **158 liên kết nội bộ** trong
12 tài liệu tính năng cùng danh mục này: không có lỗi cú pháp hay đường dẫn thiếu.
Tên hàm trong bảng đọc code đã được đối chiếu với file nguồn. Đây là kiểm tra tài liệu;
không phải một lượt chạy lại test nghiệp vụ hay nghiệm thu trên hai máy.
