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

T05 đã nối codec Main vào TLS: mỗi kết nối có FrameDecoder riêng, `feed(chunk, onFrame)` gọi callback đồng bộ cho từng payload hoàn chỉnh theo thứ tự; parseServerMessage kiểm tra ngay từng payload, null là event mở rộng được bỏ qua. Response hợp lệ trước frame lỗi được giao broker trước khi đóng kết nối; cách chia chunk TCP không làm mất response này. Callback ném lỗi thì dừng và khóa decoder đến khi reset; trả false để dừng đọc phần chunk còn lại khi kết nối đã bị đóng/thay thế. Không gọi feed đệ quy trên cùng decoder. Dạng `feed(chunk)` không có callback vẫn trả mảng để giữ tương thích API codec cũ; transport dùng callback. finish kiểm tra EOF giữa frame và reset dọn decoder. Request broker T05 ghép request_id/action, quản lý timeout và nhận diện response đến muộn.

Kiểm tra chéo response/event do C encode và request do TypeScript encode, chạy từ gốc repo trong WSL với Node/dependency client sẵn có:

```sh
./server/build/protocol-test --emit-messages > /tmp/nihonquiz-t03-messages.jsonl
node client/tests/protocol.test.cjs /tmp/nihonquiz-t03-messages.jsonl /tmp/nihonquiz-t03-requests.bin
./server/build/protocol-test --read-frames /tmp/nihonquiz-t03-requests.bin
```

Nếu Node nằm trên Windows, sinh file JSONL ở thư mục tạm Windows được WSL truy cập, rồi truyền đường dẫn Windows đó cho lệnh node. Không đặt fixture sinh ra vào Git. Timer frame 15 giây, hàng đợi gửi 4 MiB và đóng socket sau response lỗi do T04/T05 quản lý; codec không tự mở mạng hoặc đọc đồng hồ.

## 6. Client network T05

T05 chạy trong Electron Main, dùng TLS và codec T03 để gọi server T04. Main đọc `client/.env` khi phát triển; biến môi trường của tiến trình được ưu tiên hơn giá trị trong file. `.env` là cấu hình cục bộ đã được Git bỏ qua; `.env.example` là mẫu được commit. Không đọc cấu hình qua Renderer hoặc đưa các giá trị này vào `import.meta.env` của giao diện. Chưa có UI/nút kết nối ở T05; phần đó thuộc T06. Nếu không có cấu hình mạng ở cả file lẫn biến môi trường, ứng dụng vẫn mở giao diện nhưng chưa kết nối server.

| Biến môi trường | Ý nghĩa |
| --- | --- |
| `NIHONQUIZ_HOST` | Địa chỉ server, mặc định `localhost` |
| `NIHONQUIZ_PORT` | Cổng 1–65535, mặc định `8443` |
| `NIHONQUIZ_CA_PATH` | Đường dẫn tới CA/chứng chỉ PEM được tin cậy; bắt buộc để kết nối; đường dẫn tương đối tính từ thư mục chứa `.env` |
| `NIHONQUIZ_SERVER_NAME` | Danh tính chứng chỉ cần xác minh, mặc định theo host; dùng tên DNS trong chứng chỉ khi host là IP |

Main dùng `util.parseEnv` có sẵn trong Node.js để đọc file, không cần dependency dotenv. Bản đóng gói đọc `.env` trong thư mục userData của Electron; bản phát triển đọc ở gốc `client/`. Dùng dấu `/` hoặc đặt đường dẫn có khoảng trắng trong dấu nháy. Không đặt mật khẩu/token trong file này.

### Chạy với server C trong WSL

Chạy từ gốc repo trong WSL. Các file dưới đây là dữ liệu phát triển, được Git bỏ qua. Lệnh tạo DB chỉ chạy khi chưa có DB; không ghi đè dữ liệu cũ.

```bash
mkdir -p server/data/tls
openssl req -x509 -newkey rsa:2048 -nodes -days 7 \
  -subj /CN=localhost -addext 'subjectAltName=DNS:localhost' \
  -keyout server/data/tls/server-key.pem -out server/data/tls/server-cert.pem

# Nếu chưa có DB:
python3 server/sql/init_db.py

make -C server
./server/build/nihonquiz-server --host 127.0.0.1 --port 8443 \
  --db server/data/nihonquiz.sqlite \
  --tls-cert server/data/tls/server-cert.pem --tls-key server/data/tls/server-key.pem
```

Giữ terminal server chạy. Trong PowerShell tại `client/`, tạo cấu hình cục bộ lần đầu rồi chạy app:

```powershell
if (!(Test-Path .env)) { Copy-Item .env.example .env }
npm run dev
```

Mẫu `.env.example` đã cấu hình `127.0.0.1:8443`, xác minh tên `localhost` và dùng chứng chỉ `../server/data/tls/server-cert.pem`. Có thể sửa `.env` theo server thực tế; sau khi sửa cần khởi động lại app. Nếu trước đó đã đặt `$env:NIHONQUIZ_*` trong PowerShell, các giá trị đó vẫn ghi đè `.env`; dùng terminal mới hoặc bỏ từng biến khi muốn dùng hoàn toàn cấu hình file.

Main ghi `Client network: HELLO/PING ready` sau khi xác minh TLS, HELLO và PING đầu tiên thành công. Lỗi cấu hình/kết nối chỉ ghi mã lỗi cố định, không ghi payload hoặc lỗi thư viện chứa dữ liệu đầu vào. App vẫn mở để T06 nối trạng thái/UI sau. Main giữ transport đến khi thoát app; T05 không tự reconnect, đăng nhập hoặc resume.

Chứng chỉ mẫu chỉ dành cho phát triển và có tên `localhost`. Khi nối qua LAN, dùng host và CA/tên chứng chỉ phù hợp server đó; không tắt xác minh TLS. Biến `NIHONQUIZ_SERVER_NAME` chọn danh tính phải khớp chứng chỉ, không bỏ qua kiểm tra CA.

### Kiểm thử

Trong PowerShell tại `client/`:

```powershell
# Test độc lập, không cần server/chứng chỉ; có fake socket và đồng hồ điều khiển được.
npm run test:network

# Hai lệnh sau cần server đang chạy và file .env/cấu hình như trên.
npm run test:network:integration
npm run test:network:electron

npm run test:protocol
npm run test:contracts
npm run build
```

Test integration gửi HELLO và nhiều PING tới server C thật, kiểm tra AUTH_REQUIRED, đóng/mở kết nối mới và từ chối sai CA/tên chứng chỉ. Test Electron chạy trong Main thật, không mở BrowserWindow. Nếu shell đã đặt `ELECTRON_RUN_AS_NODE`, bỏ biến đó trước test Electron: `$env:ELECTRON_RUN_AS_NODE = $null`.

Test độc lập kiểm tra timeout request và frame, response muộn/sai ID/action, callback generation cũ, hàng đợi/backpressure, request chưa gửi đã hết hạn, heartbeat và cleanup. `write()` trả false không có nghĩa gửi thất bại: Node đã nhận frame, client chỉ chờ drain để gửi tiếp. Quy tắc này theo [Node.js net.Socket.write](https://nodejs.org/docs/latest-v22.x/api/net.html#socketwritedata-encoding-callback).

`RequestError` của Main có `code`, `outcomeUnknown`, metadata request khi có và details cho lỗi server. Mã lỗi cục bộ như `TLS_ERROR`, `REQUEST_TIMEOUT`, `CONNECTION_CLOSED`, `QUEUE_OVERFLOW`, `REQUEST_LIMIT` không bổ sung vào danh sách lỗi wire V1. Khi `outcomeUnknown = true`, dùng API đọc để đối chiếu ở task chức năng; không tự phát lại request. Chỉ metadata ID/action/generation được lưu để đối chiếu, không lưu mật khẩu/token/payload trong lịch sử request. T06 sẽ ánh xạ lỗi/trạng thái này sang DTO IPC an toàn.

`TcpClient.getUncertainRequests()` trả snapshot các mục chưa được xác nhận đối soát. Sau khi task chức năng đã dùng API đọc để xác định trạng thái thực tế, gọi `acknowledgeUncertainRequests(records)` với những metadata đã xử lý; hàm khớp đủ requestId/action/generation, không xóa nhầm request khác và gọi lặp an toàn. Xác nhận chỉ dọn danh sách đối soát, không giải quyết lại Promise đã timeout và không gửi lại request.

Lịch sử từ các kết nối đã đóng chỉ giữ 256 mục gần nhất (`MAX_UNCERTAIN_HISTORY`), bỏ mục cũ nhất khi vượt trần; đây là bộ nhớ hỗ trợ đối soát, không phải lịch sử bền vững. Bảng nhận diện response muộn trên kết nối hiện tại được giữ riêng: xác nhận một timeout không xóa khóa ghép response muộn. Khóa này được dọn khi response tới hoặc kết nối đóng; mục đã xác nhận không được đưa lại vào lịch sử kết nối cũ. Các API xác nhận này chỉ dùng nội bộ Main; IPC/UI tiếp tục thuộc T06/T08.

Trên mỗi kết nối đang mở, tổng số ID trong pending và bảng response muộn không vượt 256 (`MAX_TRACKED_REQUESTS`). Tập acknowledged chỉ chứa ID thuộc bảng response muộn nên cũng không vượt trần này. Request đã timeout vẫn chiếm chỗ kể cả khi đã xác nhận đối soát, vì response muộn còn có thể tới. Khi hết chỗ, broker trả lỗi cục bộ `REQUEST_LIMIT` trước khi cấp ID hoặc gửi frame; request mới có `outcomeUnknown = false`. Giữ nguyên ID/action cũ để nhận diện phản hồi; không âm thầm loại ID cũ rồi coi response hợp lệ là ID lạ. Chỗ được giải phóng khi nhận response, khi request chưa gửi hết hạn hoặc khi đóng kết nối.

Bên gọi có thể chờ response muộn giải phóng chỗ, hoặc chủ động đóng rồi mở kết nối mới và đồng bộ bằng API đọc. Nếu heartbeat không gửi được PING vì hết chỗ theo dõi, transport đóng theo luồng xử lý lỗi hiện có, giải phóng broker và lưu các mục chưa đối soát trong lịch sử có giới hạn. T05 không tự reconnect/resume hoặc phát lại request; các bước đó vẫn theo T08 và quy tắc khôi phục của feature.
