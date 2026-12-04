# Môi trường phát triển T00

Dùng **Ubuntu WSL2 cho server C/SQLite** và **Node.js trên Windows cho client Electron**. Không dùng chung `node_modules` giữa Windows và WSL.

## 1. Cài thư viện server một lần

Trong terminal Ubuntu:

```bash
sudo apt update
sudo apt install build-essential pkg-config python3 sqlite3 libsqlite3-dev libjansson-dev libssl-dev libsodium-dev
```

Các thư viện đã chốt:

| Thư viện | Mục đích | Phiên bản tối thiểu |
| --- | --- | --- |
| SQLite | Đọc/ghi file DB | 3.38 |
| Jansson | Xử lý JSON trong C | 2.14 |
| OpenSSL | TLS client–server | 3.0 |
| libsodium | Băm mật khẩu Argon2id, tạo/hash token | 1.0.18 |

Makefile lấy cờ compile/link qua `pkg-config` và báo lỗi nếu thiếu thư viện. Wrapper JSON, password và TLS được viết trong các task tương ứng; T00 chỉ chuẩn bị dependency.

## 2. Tạo DB và chạy server

Chuyển tới thư mục gốc repo trong WSL, rồi chạy:

```bash
# Chỉ chạy lần đầu, khi chưa có file DB.
python3 server/sql/init_db.py

make -C server
make -C server run
```

DB nằm tại `server/data/nihonquiz.sqlite`. Script tạo DB từ chối ghi đè file cũ. Nếu đang có DB v5, nâng cấp theo [SQL README](../server/sql/README.md).

Server khởi tạo cấu hình, logger và kết nối DB v6. Khi kiểm tra khởi động thành công, chương trình hiện `NihonQuiz database ready` rồi thoát. [Cấu hình server và cách đọc log](../server/README.md#cấu-hình-server)

Muốn dùng file DB khác, truyền đường dẫn trực tiếp từ gốc repo:

```bash
./server/build/nihonquiz-server --db server/data/demo.sqlite
```

Kiểm tra DB khi cần:

```bash
python3 -B -m unittest discover -s server/sql -v
```

### Kiểm tra mạng TLS T04

Cần lệnh `openssl` và Python 3 trong WSL. Chạy từ thư mục gốc repo.

```sh
make -C server test-network
```

Bộ test tự tạo DB/chứng chỉ tạm, kiểm HELLO/PING, các lỗi protocol, xác minh chứng chỉ, frame bị chia/ghép, client rớt giữa frame, timeout và dừng server. Để chạy server qua TLS thủ công, xem [README server](../server/README.md#chạy-t04-qua-tls-trên-máy-phát-triển).

## 3. Chạy client trên Windows

Trong PowerShell, chuyển tới `client/`:

```powershell
npm ci
npm run build
npm run dev
```

Cần Node.js >= 22.12; Electron và các dependency được lấy theo `package-lock.json`. `npm ci` dùng khi cài lần đầu hoặc lockfile thay đổi; thường ngày chỉ cần `npm run dev`.

## Phạm vi T00

T00 giữ việc cài thư viện, xác nhận DB v6 và build/chạy hai phía. Cấu hình host/port được làm ở T02/T05; tạo/nạp chứng chỉ và kết nối TLS được làm ở T04/T05 theo protocol. Những phần đó không cần để mở SQLite.

T00 đã được kiểm tra trên máy phát triển hiện tại: build C trong WSL, 16 test DB và client typecheck/build đều pass. Mỗi thành viên tự chạy các bước trên máy mình.

## 4. Kiểm tra T01 và T02

Từ gốc repo trong WSL:

```bash
make -C server test
make -C server sanitize
```

Target đầu compile/link header và helper C với cảnh báo nghiêm ngặt, rồi kiểm tra chữ ký 44 handler (29 gốc + 15 admin), phủ đủ action chung, tên action/lỗi, giới hạn số, phân trang, giải phóng kết quả lồng nhau và transaction. Handler chỉ được kiểm tra chữ ký, chưa có nghiệp vụ chạy thật. Test transaction dùng DB trong bộ nhớ và file tạm riêng ở `/tmp`, xóa sau kiểm tra; không đụng DB dự án. Có kiểm tra BEGIN lồng nhau, rollback, commit lỗi và tranh khóa giữa hai kết nối. Target sau chạy thêm AddressSanitizer/UndefinedBehaviorSanitizer và kiểm tra rò bộ nhớ. Executable test nằm trong `server/build/` đã được Git bỏ qua. Khi sửa helper, chạy lại `test`. Bộ test C cũng kiểm tra config, ghi một dòng JSON cho mỗi log, đồng hồ đơn điệu, khởi động và cleanup của T02. Dùng `sanitize` để kiểm tra bộ nhớ.

Trong PowerShell tại `client/`:

```powershell
npm run test:contracts
npm run build
```

`test:contracts` kiểm tra kiểu request/response/IPC, bao gồm các trường hợp bắt buộc phải bị TypeScript từ chối, và chạy kiểm tra helper số/phân trang. Chưa có kết nối TCP, auth runtime hoặc API Preload mới trong T01; các chữ ký đó là hợp đồng để triển khai các task sau.

Bộ kiểm tra cũng đối chiếu 44 action chung (29 gốc + 15 admin) giữa protocol/header C/shared TypeScript, 30 mã lỗi, 8 event, tên kênh IPC và mặc định upload 100 MiB/file giữa C/TypeScript. RequestMessage/ResponseMessage dùng chung cho cả admin và thi/luyện tập; có kiểm tra kiểu để payload admin sai action và lời gọi chunk từ Renderer bị từ chối. Có contract và helper nhận diện tên không có nghĩa action đã được đăng ký hoặc có handler nghiệp vụ chạy thật.

## 5. Kiểm tra và sử dụng codec T03

Từ gốc repo trong WSL:

```sh
make -C server
make -C server test
make -C server sanitize
```

Test C T03 chạy thêm binary `server/build/protocol-test`, gồm frame/JSON/request/response/event và quyền sở hữu output. Fixture request ở `server/tests/protocol_cases.json` được C và TypeScript dùng chung. Các file dữ liệu và test chỉ phục vụ kiểm tra, không được nạp vào server khi chạy bình thường.

Test hồi quy bao gồm object có trường bổ sung cho PING/LOGOUT/BANK_UPLOAD_ABORT/ROOM_LIST_UPDATED, đồng thời từ chối payload không phải object. Kiểm tra số nguyên dùng token JSON gốc: từ chối số thập phân bị làm tròn, số mũ/underflow và số vượt miền an toàn tại timestamp, ID/revision và trường lồng nhau. Số nguyên biên hợp lệ vẫn được nhận; số ở trường mở rộng chưa biết không bị ép theo schema và không bị thay đổi bởi bước kiểm tra.

Trong PowerShell ở `client/`:

```powershell
npm run test:protocol
npm run build
```

Codec Main chưa nối vào socket. Khi T05 tích hợp: tạo FrameDecoder cho mỗi kết nối, gọi feed để nhận payload đầy đủ, parseServerMessage cho từng payload; bỏ qua null (event mở rộng). ProtocolError làm đóng kết nối để đồng bộ lại; finish kiểm tra EOF giữa frame và reset được dùng khi bắt đầu kết nối mới. Request broker T05 chịu trách nhiệm ghép request_id/action, timeout và nhận diện response đến muộn.

Kiểm tra chéo response/event do C encode và request do TypeScript encode, chạy từ gốc repo trong WSL với Node/dependency client sẵn có:

```sh
./server/build/protocol-test --emit-messages > /tmp/nihonquiz-t03-messages.jsonl
node client/tests/protocol.test.cjs /tmp/nihonquiz-t03-messages.jsonl /tmp/nihonquiz-t03-requests.bin
./server/build/protocol-test --read-frames /tmp/nihonquiz-t03-requests.bin
```

Nếu Node nằm trên Windows, sinh file JSONL ở thư mục tạm Windows được WSL truy cập, rồi truyền đường dẫn Windows đó cho lệnh node. Không đặt fixture sinh ra vào Git. Timer frame 15 giây, hàng đợi gửi 4 MiB và đóng socket sau response lỗi do T04/T05 quản lý; codec không tự mở mạng hoặc đọc đồng hồ.
