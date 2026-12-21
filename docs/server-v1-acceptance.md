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

Các tên hàm đề xuất trong protocol/plan có thể khác tên test triển khai; cột bằng chứng trỏ suite thật. Một số ca cạnh tranh/lỗi SQL dùng fixture DB hoặc test C, không coi chúng là mất điện/mất mạng vật lý. Bằng chứng client chạy cùng máy đã bổ sung ở [nghiệm thu T16](t16-local-acceptance.md). Phần triển khai LAN bằng hai máy vật lý vẫn mở.

## Thay đổi server

- Log sự kiện sau commit một lần cho mỗi domain event, không phụ thuộc số người nhận. Resume/logout có metadata connection/user/request; lỗi transaction/COMMIT dùng thông điệp cố định. Action không biết chỉ log UNKNOWN_ACTION.
- I/O ưu tiên frame gửi, đọc socket luân phiên và đưa request nghiệp vụ vào FIFO tối đa 4 MiB payload/kết nối. Chỉ một request nghiệp vụ được chạy mỗi vòng, đúng thứ tự từng kết nối, không thêm worker dùng chung DB. HELLO/PING của kết nối khác không xếp sau toàn bộ hàng LOGIN.
- Timer được kiểm sau request và vòng select. Lượt đọc có ngân sách mềm 25 ms, một handler không bị ngắt giữa transaction/hash. Không hạ chi phí băm, tắt TLS hoặc thay schema để lấy số đo.

## Kết quả kiểm tra

Đã chạy trên Ubuntu/WSL, mã server ở commit `23c760c` (các commit sau chỉ bổ sung test/tài liệu):

- Build với `-Wall -Wextra -Werror` đạt.
- 13 bộ test C và 29 test Python SQL đạt.
- TLS thường: 23 network + 10 server acceptance + 4 history + 5 practice + 6 admin = **48 ca đạt**.
- ASan/UBSan/leak: 23 network + 10 acceptance = **33 ca đạt**, không có báo lỗi sanitizer.
- Clone cục bộ bằng Git vào thư mục `/tmp` mới từ commit `23c760c`, không mang build/data/node_modules: build lại, tạo DB v6, kiểm startup, chạy 13 bộ C, 29 SQL và 8 ca acceptance tại commit đó đều đạt. Hai ca backlog/disconnect được bổ sung và chạy riêng trong suite cuối 10 ca thường/sanitizer; không đổi mã server sau lần clone.
- Tải cuối chạy riêng sau các bài test khác, **588 thao tác nghiệp vụ + 12 probe PING**, không lỗi; 50 kết nối đồng thời, ba vòng, 60 câu/phòng. Trong mỗi đợt MIXED có 12 START_ROOM, 12 SUBMIT_EXAM và 25 LOGIN.

| Nhóm | Số mẫu | p95 cao nhất trong một đợt (ms) | Max (ms) |
| --- | ---: | ---: | ---: |
| START_ROOM | 147 | 3027.84 | 3135.24 |
| UPDATE_ANSWER | 147 | 291.68 | 302.07 |
| SUBMIT_EXAM | 147 | 219.42 | 227.75 |
| MIXED | 147 | 3231.97 | 3320.19 |
| PING during START_ROOM | 3 | 241.03 | 241.03 |
| PING during UPDATE_ANSWER | 3 | 24.64 | 24.64 |
| PING during SUBMIT_EXAM | 3 | 28.48 | 28.48 |
| PING during MIXED | 3 | 123.72 | 123.72 |

Ba phòng sentinel có độ trễ `closed_at - deadline_at` lần lượt 0, 1, 0 giây. Observer đọc event đồng thời trong đợt tải, nhận EXAM_CLOSED sau khi thả process trong khoảng 309.48–963.28 ms. Sentinel được chuẩn bị đến hạn lúc bắt đầu đợt; đây là kiểm bảo trì khi có backlog, không phải mô phỏng mọi độ dài handler hay thời gian mất điện.

Cột p95 là giá trị cao nhất của p95 từng đợt, không phải gộp lại từ các percentile. Mỗi probe chỉ có một mẫu/đợt nên p95 cao nhất bằng max. [JSON kết quả từng đợt và môi trường](test-results/server-business-load.json) giữ p50/p95/max gốc; không dùng số đo local này làm SLA trên mạng lớp. Không thay đổi độ mạnh mật khẩu/TLS để giảm thời gian.

Các ca acceptance mới gồm cả frame dở sau request đã xếp FIFO vẫn hết hạn 15 giây, bão request bị đóng khi vượt queue, kết nối khác vẫn PING được và ngắt socket có FIFO chờ không rò tài nguyên. Client flood chạy trong worker riêng để hai client kiểm thử dùng luồng I/O độc lập.

Lệnh tái hiện tại [hướng dẫn triển khai](server-deployment.md) và [development.md](development.md#chốt-v1-phía-server-của-quân).


## Bàn giao còn lại

- Kết quả typecheck/build, kiểm thử IPC/Renderer, token, khôi phục bài và dọn tài nguyên client trên cùng máy nằm ở [nghiệm thu T16](t16-local-acceptance.md).
- Hai người kiểm cùng mạng LAN với hai máy, đúng IP/SAN/CA và firewall/WSL forwarding. Đã có hướng dẫn; test local không thay cho bước này.
