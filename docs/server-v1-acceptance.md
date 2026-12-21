# Nghiệm thu V1 — phần server của Quân

Phạm vi là server C và các công cụ kiểm thử server. Không đánh dấu thay Việt các bước Main/IPC/Renderer, khôi phục UI, listener/ObjectURL hoặc kiểm LAN trên hai máy thật.

## Đối chiếu mục 12 protocol

| Nhóm ca | Bằng chứng phía server | Phần cần Việt/thiết bị khác |
| --- | --- | --- |
| Phân mảnh/gộp frame, UTF-8, độ dài/JSON/duplicate key, EOF/timeout | protocol_test.c, network_test.py | Codec/client tương ứng |
| Partial write/retry TLS, đọc chậm, queue và cleanup | net transport, test_slow_reader, test_repeated_tls_disconnect; ASan/UBSan | Kiểm chứng chỉ và lifecycle client |
| HELLO/guard/lệnh lạ, envelope/payload, null/list/giới hạn | protocol_test.c, interfaces_test.c, test-network | Nhánh xử lý lỗi/extension client |
| Auth/role và quyền exam/room/assets | auth_test.c, exam_runtime_test.c, các test TLS network/admin/practice/history | Không lộ token qua IPC/Renderer |
| Snapshot, rollback kho thiếu, quota nguyên nhóm/đề lớn | exam_plan_test.c, bank_write/status/groups, practice_test.c, admin/practice TLS | UI báo lỗi và chọn cấu hình |
| Phân trang 25.000 đáp án/revision/no-op/biên limit | answer_reader_test.c kiểm 250 trang; protocol test; TLS phân trang/revision | Đệm đủ cùng revision và recovery client; test 25.000 hiện là C, không tự mô tả thành test tải 25.000 qua TLS |
| Deadline/phần thi/media tương lai, không lộ đáp án/transcript/path | exam_runtime_test.c, bank_media_test.c, network/practice TLS, server-acceptance | Ghép/hash/hiển thị media client |
| Event đúng audience sau commit, trả lỗi vẫn giữ event | network/history/practice TLS; test T10 request-triggered timeout | Debounce 300 ms, dirty flag, bỏ response cũ, navigation |
| Mất socket, resume/thay binding/hết hạn/logout/restart | auth_test.c, network_test.py, practice_network_test.py | Kho token/offline/logout mất response/recovery UI |
| Nộp/đóng lặp, điểm snapshot và restart quá hạn | exam_runtime_test.c, network restart/room lifecycle, test-room-load | Điều hướng/lịch sử UI |
| Admin/version/upload/preview/hủy/quyền phiên | bank_catalog/groups/write/status/media + bank_admin_network_test.py | Form và cleanup UI của Việt |
| Log không có credential/lỗi SQL thô, payload bài công khai | server_acceptance_test.py: canary password/token/hash/transcript/raw action/SQL error | IPC/Renderer do Việt kiểm |
| Tải ghép/nộp/LOGIN; heartbeat và deadline | business_load_test.py: 50 client, ba vòng; FIFO, I/O fairness; công cụ T16 cũ | Đo thêm trên hai máy/mạng lớp |

Các tên hàm đề xuất trong protocol/plan có thể khác tên test triển khai; cột bằng chứng trỏ suite thật. Một số ca cạnh tranh/lỗi SQL dùng fixture DB hoặc test C, không coi chúng là mất điện/mất mạng vật lý. Ô tổng nghiệm thu mục 12 vẫn mở cho phần client và LAN.

## Thay đổi server

- Log sự kiện sau commit một lần cho mỗi domain event, không phụ thuộc số người nhận. Resume/logout có metadata connection/user/request; lỗi transaction/COMMIT dùng thông điệp cố định. Action không biết chỉ log UNKNOWN_ACTION.
- I/O ưu tiên frame gửi, đọc socket luân phiên và đưa request nghiệp vụ vào FIFO tối đa 4 MiB payload/kết nối. Chỉ một request nghiệp vụ được chạy mỗi vòng, đúng thứ tự từng kết nối, không thêm worker dùng chung DB. HELLO/PING của kết nối khác không xếp sau toàn bộ hàng LOGIN.
- Timer được kiểm sau request và vòng select. Lượt đọc có ngân sách mềm 25 ms, một handler không bị ngắt giữa transaction/hash. Không hạ chi phí băm, tắt TLS hoặc thay schema để lấy số đo.

## Kết quả kiểm tra

Kết quả chạy thực và số đo được cập nhật trước khi merge. Lệnh tái hiện trong [hướng dẫn triển khai](server-deployment.md) và [development.md](development.md#chốt-v1-phía-server-của-quân).

## Bàn giao còn lại

- Việt nghiệm thu client typecheck/build, IPC/Renderer, token storage, player/recovery, debounce/event UI và cleanup tài nguyên client.
- Hai người kiểm cùng mạng LAN với hai máy, đúng IP/SAN/CA và firewall/WSL forwarding. Đã có hướng dẫn; test local không thay cho bước này.
