# Kiểm thử toàn bộ server

Nhánh feature/server-full-test-run xuất phát main e58ab14 sau PR #59. Chạy server C thật qua TLS trên WSL Ubuntu, Python 3.14.4, GCC 15.2.0, SQLite 3.46.1, Jansson 2.14, OpenSSL 3.5.5 và libsodium 1.0.18. Các test sử dụng DB, chứng chỉ và media fixture tạm.

## Kết quả cuối

| Bộ kiểm tra | Kết quả |
| --- | --- |
| Build server | Qua |
| Unit/integration C | 13 chương trình qua, bật -Wall -Wextra -Werror -pedantic |
| SQL | 31 test qua sau sửa fixture |
| TLS kho câu hỏi | 8 test qua |
| TLS luyện tập | 5 test qua |
| TLS lịch sử | 4 test qua |
| TLS mạng/phòng thi | 25 test qua |
| TLS nghiệm thu server | 10 test qua |
| E2E bổ sung | 2 test qua |
| Tải TLS 50 client | Qua, 250 PING sau đăng nhập thành công |
| Đăng nhập/PING theo mức 1/10/25/49 client | Qua, mỗi mức 5 vòng |
| Phòng thi 50 người | Qua, 40 nộp sớm và 10 hết giờ, đủ 50 kết quả |
| Tải nghiệp vụ hỗn hợp | Qua 3 vòng, 50 client, 60 câu/phòng |
| ASan/UBSan, detect_leaks=1 | 13 chương trình qua, không ghi nhận lỗi sanitizer |

Trong bài phòng thi 50 người, closed_at trùng deadline. Bài nghiệp vụ hỗn hợp có vòng ghi nhận chốt muộn 1 giây. Đây là số đo loopback cùng máy của lần chạy này.

## Lỗi phát hiện và xử lý

Lượt SQL đầu có một lỗi tại test_start_rejects_wrong_jlpt_presentation_and_type_order. Bộ bốc ngẫu nhiên có thể chọn toàn câu cùng dạng trong phần grammar_reading, khiến truy vấn tìm hai dạng khác nhau trả None. Test dừng trước bước kiểm đảo thứ tự.

Fixture của riêng test được thu hẹp để luôn giữ ba câu easy (vocab, nghe, đọc), cùng ba câu medium thuộc ba dạng riêng. Bất kỳ cách chọn hai medium nào cũng bảo đảm phần có ít nhất hai dạng. Điều kiện mong đợi server từ chối đảo thứ tự được giữ. Đã chạy lại đủ 31 test SQL và lặp riêng test đó 30 lần, đều qua.

## E2E mới

server/tests/exam_e2e_test.py gồm hai ca dùng API công khai qua TLS.

1. Hai tài khoản đăng ký/đăng nhập, tạo/vào phòng, bắt đầu, tải câu đơn và xác nhận chưa lộ đáp án đúng, lưu lựa chọn riêng, ngắt socket và resume session, khôi phục lựa chọn. Chủ phòng nộp sớm, thành viên hết giờ. Kiểm điểm, lý do nộp, timestamp hết giờ, kết quả phòng phân trang, lịch sử từng tài khoản và đáp án khi xem lại.
2. Luyện tập cá nhân, lưu đáp án, ngắt/nối lại, nộp, ngắt/nối lại lần nữa, đọc lịch sử, xác nhận nộp lặp trả cùng kết quả và xem lại câu.

## Chạy lại

Từ thư mục gốc repo trong WSL:

    make -C server test-server-all

Chạy riêng E2E:

    make -C server test-exam-e2e

test-server-all chạy build, các bộ C, SQL, TLS, E2E, bốn bài tải và toàn bộ sanitizer. Tổng thời gian gồm biên dịch lại cho sanitizer và thời gian chờ các bài kiểm deadline.

## Bằng chứng local

Log từng suite và manifest nằm tại server/build/full-server-test/. final-results.json ghi cả kết quả lần đầu và lần chạy lại SQL. Các file sql.log, sql-retry.log, sql-order-repeat.log và exam-e2e.log thể hiện lỗi ban đầu, kết quả sửa và E2E. Thư mục build được Git bỏ qua.

Các file thay đổi gồm server/Makefile, server/sql/test_schema.py, server/tests/exam_e2e_test.py và tài liệu này.
