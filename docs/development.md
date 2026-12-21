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

T05 chạy trong Electron Main, dùng TLS và codec T03 để gọi server T04. Main đọc `client/.env` khi phát triển; biến môi trường của tiến trình được ưu tiên hơn giá trị trong file. `.env` là cấu hình cục bộ đã được Git bỏ qua; `.env.example` là mẫu được commit. Không đọc cấu hình qua Renderer hoặc đưa các giá trị này vào `import.meta.env` của giao diện. T06 đã bổ sung UI/nút kết nối ở mục 7. Nếu không có cấu hình mạng ở cả file lẫn biến môi trường, ứng dụng vẫn mở và hiển thị hướng dẫn cấu hình.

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

Mẫu `.env.example` đã cấu hình `127.0.0.1:8443`, xác minh tên `localhost` và dùng chứng chỉ `../server/data/tls/server-cert.pem`. Khi chưa lưu địa chỉ qua UI, biến môi trường ghi đè `.env` như T05. Sau khi dùng `Cài đặt → Lưu và kết nối`, IP/cổng đã lưu trong userData được ưu tiên hơn cả hai nguồn này; CA và tên xác minh TLS vẫn đọc từ biến môi trường/`.env`. Đổi IP/cổng qua UI có hiệu lực ngay, không phải khởi động lại app.

Main khởi tạo transport nhưng không tự kết nối khi mở app. Người dùng mở Cài đặt, kiểm tra/nhập địa chỉ và cổng rồi bấm `Lưu và kết nối` để bắt đầu TLS/HELLO. Có cài đặt hoặc token lưu sẵn cũng không tự mở socket. Heartbeat PING của T05 chỉ chạy khi đã kết nối, sau 20 giây không gửi request. Lỗi cấu hình/kết nối không ghi payload hoặc lỗi thư viện chứa dữ liệu đầu vào; reconnect/resume sau thao tác kết nối chủ động dùng cơ chế T08.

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

`RequestError` của Main có `code`, `outcomeUnknown`, metadata request khi có và details cho lỗi server. Mã lỗi cục bộ như `TLS_ERROR`, `REQUEST_TIMEOUT`, `CONNECTION_CLOSED`, `QUEUE_OVERFLOW`, `REQUEST_LIMIT` không bổ sung vào danh sách lỗi wire V1. Khi `outcomeUnknown = true`, dùng API đọc để đối chiếu ở task chức năng; không tự phát lại request. Chỉ metadata ID/action/generation được lưu để đối chiếu, không lưu mật khẩu/token/payload trong lịch sử request. T06 chỉ ánh xạ lỗi mở/đóng kết nối sang DTO cố định; chưa expose IPC nghiệp vụ hoặc danh sách đối soát. Task nghiệp vụ sau phải bảo toàn ý nghĩa outcomeUnknown khi thiết kế DTO lỗi cho thao tác ghi.

`TcpClient.getUncertainRequests()` trả snapshot các mục chưa được xác nhận đối soát. Sau khi task chức năng đã dùng API đọc để xác định trạng thái thực tế, gọi `acknowledgeUncertainRequests(records)` với những metadata đã xử lý; hàm khớp đủ requestId/action/generation, không xóa nhầm request khác và gọi lặp an toàn. Xác nhận chỉ dọn danh sách đối soát, không giải quyết lại Promise đã timeout và không gửi lại request.

Lịch sử từ các kết nối đã đóng chỉ giữ 256 mục gần nhất (`MAX_UNCERTAIN_HISTORY`), bỏ mục cũ nhất khi vượt trần; đây là bộ nhớ hỗ trợ đối soát, không phải lịch sử bền vững. Bảng nhận diện response muộn trên kết nối hiện tại được giữ riêng: xác nhận một timeout không xóa khóa ghép response muộn. Khóa này được dọn khi response tới hoặc kết nối đóng; mục đã xác nhận không được đưa lại vào lịch sử kết nối cũ. Các API xác nhận này chỉ dùng nội bộ Main; T06 cung cấp IPC/UI kết nối, T08 và task nghiệp vụ gọi API đọc để khôi phục/đối soát sau.

Trên mỗi kết nối đang mở, tổng số ID trong pending và bảng response muộn không vượt 256 (`MAX_TRACKED_REQUESTS`). Tập acknowledged chỉ chứa ID thuộc bảng response muộn nên cũng không vượt trần này. Request đã timeout vẫn chiếm chỗ kể cả khi đã xác nhận đối soát, vì response muộn còn có thể tới. Khi hết chỗ, broker trả lỗi cục bộ `REQUEST_LIMIT` trước khi cấp ID hoặc gửi frame; request mới có `outcomeUnknown = false`. Giữ nguyên ID/action cũ để nhận diện phản hồi; không âm thầm loại ID cũ rồi coi response hợp lệ là ID lạ. Chỗ được giải phóng khi nhận response, khi request chưa gửi hết hạn hoặc khi đóng kết nối.

Bên gọi có thể chờ response muộn giải phóng chỗ, hoặc chủ động đóng rồi mở kết nối mới và đồng bộ bằng API đọc. Nếu heartbeat không gửi được PING vì hết chỗ theo dõi, transport đóng theo luồng xử lý lỗi hiện có, giải phóng broker và lưu các mục chưa đối soát trong lịch sử có giới hạn. T05 không tự reconnect/resume hoặc phát lại request; các bước đó vẫn theo T08 và quy tắc khôi phục của feature.

## 7. IPC/Preload và UI kết nối T06

T06 nối Renderer → Preload → IPC Main → transport T05, không thay đổi giao thức mạng hoặc server. Chạy server/cấu hình `.env` theo mục 6 rồi `npm run dev` trong PowerShell tại `client/`. Main tự thử kết nối khi khởi động; khi chưa cấu hình hoặc server chưa chạy, app vẫn mở và hiển thị lỗi để thử lại.

### Thử trên giao diện

1. Khi server hoạt động và chứng chỉ hợp lệ, UI chuyển từ Đang kết nối sang Đã kết nối. Dòng Bạn chưa đăng nhập là đúng: HELLO chỉ thiết lập giao thức, chưa xác thực tài khoản.
2. Bấm Ngắt kết nối: UI chuyển Chưa kết nối, không gửi LOGOUT. Bấm Kết nối để mở lại. Trong lúc chờ, nút Ngắt kết nối dùng để hủy; thao tác cũ không được đổi trạng thái của lần thử mới.
3. Dừng server: ở bản chỉ có T06, UI báo mất kết nối và phải bấm Kết nối để thử lại. Main hiện đã có logic T08 nên tự thử lại lỗi mạng theo backoff; Ngắt kết nối hủy vòng thử lại. Lỗi TLS/cấu hình/phiên bản không được tự retry. Xem mục 9.
4. Thử sai `NIHONQUIZ_SERVER_NAME` trong `.env`, ngắt và mở kết nối mới: UI báo lỗi bảo mật và không hạ xuống TCP thuần. Sửa lại giá trị rồi thử lại. Mỗi lần mở kết nối mới Main đọc lại file; biến môi trường tiến trình vẫn có độ ưu tiên cao hơn.
5. Tải lại Renderer: trạng thái ban đầu được đọc từ Main, không mở thêm transport và không làm tăng listener sau mỗi lần reload. Thoát app sẽ dọn IPC, observer và transport.

App.tsx giữ cấu trúc div tối thiểu, chỉ thêm trạng thái, lỗi và hai button HTML kết nối/ngắt kết nối; chưa thiết kế giao diện nghiệp vụ. UI này dùng `getAppInfo`, `connect`, `disconnect`, `getConnectionStatus`, `onConnectionStatus`; các API tài khoản được nối thêm ở logic T08, chưa có UI auth. Hai thao tác kết nối trả `{ok, data/error}`; lỗi dùng code/message cố định và details rỗng, không đưa message/stack/details của thư viện vào Renderer. `onConnectionStatus` trả unsubscribe và không truyền event Electron. Main chỉ chấp nhận IPC từ cửa sổ app, mainFrame, URL Renderer đã cấu hình; API kết nối không nhận đối số cấu hình/token.

Hook `useConnectionStatus` đăng ký listener trước khi lấy snapshot. Khi connect/disconnect trả thành công, hook dùng result.data làm trạng thái dự phòng nếu thao tác còn hiện hành và chưa nhận event mới trong lúc chờ IPC. Bộ đếm cập nhật ưu tiên event mới hơn; lỗi/kết quả IPC cũ, snapshot ban đầu về sau event hoặc fallback thành công, và callback sau unmount/lần thao tác khác đều bị bỏ qua. Vì vậy đọc trạng thái đầu bị lỗi vẫn có thể khôi phục bằng nút Kết nối khi Main đã connected và không phát event mới. `ConnectionController` dùng chung Promise trong một lần mở kết nối; chỉ có một instance transport trong Main. `ConnectionStatus.reconnecting` được giữ trong contract cho T08, chưa có vòng reconnect trong T06.

### Kiểm thử T06

Phân loại lỗi kết nối theo mã lỗi Node/OpenSSL, không dựa riêng vào thời điểm xảy ra trước/sau secureConnect:

| Trường hợp | Mã lỗi cục bộ | UI |
| --- | --- | --- |
| Server chưa chạy/từ chối kết nối, DNS lỗi, không tới được mạng hoặc socket bị reset | CONNECTION_ERROR | Không thể kết nối máy chủ. Vui lòng kiểm tra mạng và thử lại. |
| Chứng chỉ hết hạn/chưa có hiệu lực, sai CA/tên chứng chỉ, lỗi bắt tay TLS/OpenSSL | TLS_ERROR | Không thể xác minh máy chủ. Vui lòng kiểm tra cài đặt kết nối. |
| ETIMEDOUT trước khi TLS được xác minh hoặc hết timer mở kết nối 15 giây | CONNECT_TIMEOUT | Kết nối quá thời gian chờ |
| Lỗi socket sau xác minh TLS không có mã TLS/X509, gồm ETIMEDOUT | CONNECTION_ERROR | Không thể kết nối máy chủ. Vui lòng kiểm tra mạng và thử lại. |

Lỗi không nhận diện được mã dùng CONNECTION_ERROR; không phân loại bằng message thư viện. Timer chờ HELLO vẫn là REQUEST_TIMEOUT. Cùng một cách phân loại áp dụng cho lỗi ném đồng bộ khi tạo socket và sự kiện error. Không đưa mã lỗi gốc/message/đường dẫn/chứng chỉ vào IPC hoặc log; vẫn đóng transport khi lỗi, không bỏ xác minh TLS hoặc tự retry. Tham khảo [mã lỗi hệ thống Node.js](https://nodejs.org/docs/latest-v22.x/api/errors.html#common-system-errors) và [mã lỗi chứng chỉ X509](https://nodejs.org/docs/latest-v22.x/api/tls.html#x509-certificate-error-codes).

Trong PowerShell tại `client/`:

```powershell
# Không cần server: controller, bảo vệ IPC, Preload và race/cleanup của hook.
npm run test:ipc
npm run test:network
npm run test:contracts
npm run test:protocol
npm run build

# Cần server C đang chạy và cấu hình .env như mục 6; dùng output production vừa build.
$env:ELECTRON_RUN_AS_NODE = $null
npm run test:ipc:electron
```

Test Electron mở cửa sổ ẩn, chạy Renderer production và Preload sandbox thật. Test kiểm tra API qua contextBridge, nút kết nối/ngắt, TLS/HELLO và PING tới server C, event không kèm đối tượng IPC, unsubscribe, reload rồi khôi phục UI sau lỗi đọc trạng thái đầu bằng kết quả connect thành công không có event mới, cửa sổ khác bị từ chối IPC, cổng không có server báo lỗi kết nối (không báo lỗi chứng chỉ), sai tên chứng chỉ báo lỗi TLS rồi thử lại, và UI khi transport bị ngắt. Các dòng Simulated initial status read failure và Invalid IPC sender trong test là kết quả mong đợi của ca giả lập lỗi đọc đầu và cửa sổ không được phép. Test không thay đổi `.env`, không cần dữ liệu tài khoản và không ghi nghiệp vụ vào DB. Có thể đặt `NIHONQUIZ_IPC_SCREENSHOT` là đường dẫn PNG trong thư mục tạm để lưu ảnh giao diện đang kết nối.

Bàn giao và ranh giới T06/T08 nằm tại [implementation-plan.md](implementation-plan.md#bàn-giao-t06--ipcpreload-và-màn-hình-kết-nối-của-việt). API tài khoản/phòng/bài/media/admin vẫn triển khai theo task tương ứng; không có handler thành công giả và không expose `sendRequest(action, payload)` cho Renderer.

## 8. Auth, phiên và quyền server T07

T07 của Việt nằm ở `server/src/auth/`: password, repository user, service tài khoản, registry/session, permissions và sáu handler. Dùng schema v6 hiện có, không cần migration hoặc thêm dữ liệu demo. Chạy trong WSL tại gốc repo:

```bash
make -C server
make -C server test-auth
make -C server test
make -C server sanitize
python3 -B -m unittest discover -s server/sql -v
```

`test-auth` chạy `auth_test.c` với schema.sql v6 thật trong SQLite RAM; chỉ ca DB bị khóa dùng file tạm riêng trong /tmp rồi tự xóa. Không mở `server/data/nihonquiz.sqlite`, không cần mở server hoặc client. Regression marker nạp nguyên demo.sql vào DB RAM riêng để kiểm tra ba tài khoản demo bị từ chối, không tạo phiên/binding. Test cả service và handler qua request parser/response encoder: mật khẩu Argon2id/salt/UTF-8, username lower và trim tên Unicode, trùng tài khoản, role, token BLOB/TTL, phiên độc lập, resume/đăng xuất, hết hạn/thu hồi, commit lỗi, DB busy, transaction lồng, khôi phục sau tạo lại registry và quyền chủ/thành viên. Sanitizer dùng ASan/UBSan và kiểm tra leak, gồm cả test T01/T02/T03 cũ.

Mật khẩu dùng libsodium Argon2id13 với mức interactive (64 MiB, opslimit 2 với libsodium đang dùng); salt và tham số nằm trong hash encoded. Không trim mật khẩu. Khi username không có, dùng dummy hash để thực hiện xác minh rồi vẫn trả INVALID_CREDENTIALS; không phân biệt sai username với sai mật khẩu bằng mã lỗi. Tầng auth nhận đúng marker `disabled-demo-account` của dữ liệu mẫu: dùng dummy hash rồi luôn trả INVALID_CREDENTIALS, không tạo phiên/binding. Chỉ marker khớp hoàn toàn theo byte có ý nghĩa vô hiệu hóa; chuỗi gần giống hoặc hash Argon2id thật bị hỏng vẫn trả INTERNAL_ERROR. password_verify giữ nguyên kiểm tra hash encoded; không sửa dữ liệu demo, không cấp mật khẩu mặc định và không bỏ qua xác minh. Tài khoản có username bắt đầu demo_ nhưng hash hợp lệ vẫn đăng nhập bình thường.

Token dùng randombytes_buf của libsodium, 32 byte ngẫu nhiên → 64 hex thường. Hàm CSPRNG mặc định tự dừng tiến trình nếu không lấy được nguồn ngẫu nhiên an toàn; không có fallback rand()/timestamp. DB chỉ giữ SHA-256 của chính chuỗi ASCII token dưới dạng BLOB 32 byte. LOGIN tạo token mới hạn tuyệt đối 24 giờ; resume giữ nguyên token/hạn. Caller xóa output credentials/hash bằng hàm clear đã có. Không ghi password/hash/token hoặc lỗi thư viện/SQL chứa đầu vào vào log. Tham khảo [libsodium password hashing](https://doc.libsodium.org/password_hashing/default_phf) và [random data](https://doc.libsodium.org/generating_random_data).

Service tự quản lý transaction; repository/helper _tx dùng transaction caller. Băm/xác minh ngoài transaction ghi. Cấp phát slot registry/event trước commit để sau commit chuyển binding không có bước cấp phát mới. Commit lỗi giữ map cũ, rollback thay đổi DB và không trả event. SESSION_REPLACED/EXPIRED/REVOKED chỉ là event batch theo key, module auth không trực tiếp gửi frame hoặc đóng socket. Role luôn đọc lại từ DB; admin không vượt quyền chủ/thành viên/sở hữu bài.

Trước REGISTER/LOGIN/RESUME, nếu key còn binding, service mở snapshot đọc để xác minh phiên trong DB. Chỉ phiên còn hiệu lực mới trả ALREADY_AUTHENTICATED; hết hạn/thu hồi trả INVALID_SESSION ngay cả khi net chưa sweep hoặc has_session trong context bị cũ. LOGIN/RESUME dùng now truyền vào; REGISTER không đổi chữ ký T01, dùng clock_unix_seconds khi cần kiểm tra binding. Guard không tự gỡ map, tạo phiên thay thế hoặc phát event; lỗi DB được trả đúng mã và không rollback transaction đã có của caller. Net vẫn chịu trách nhiệm trả INVALID_SESSION rồi đóng/gỡ key và chạy sweep định kỳ.

Regression trong test-auth gồm cả bound hết hạn/thu hồi trước sweep, has_session=true/false, key mất binding nhưng snapshot còn has_session, lỗi đọc DB và không rollback transaction caller. Kiểm tra output/batch rỗng, DB/map không đổi và phiên độc lập không bị chuyển; ca phiên hợp lệ vẫn trả ALREADY_AUTHENTICATED. Hiện có 15 nhóm test T07 trên schema v6, gồm cả regression marker demo và hash bị hỏng.

Chạy `make -C server test-network` để thử sáu action tài khoản qua TLS loopback với chứng chỉ và DB v6 tạm. Bộ test kiểm tra resume giữ nguyên hạn và thay socket cũ, logout chỉ thu hồi phiên hiện tại, sweep gửi SESSION_ENDED rồi đóng socket, và cập nhật tên chủ phòng xếp response trước ROOM_LIST_UPDATED. Tài khoản và token trong test chỉ dùng cho DB tạm. UI auth thuộc bước tiếp theo của T08.

Registry và handler auth chạy trên cùng luồng select. T16 đo ảnh hưởng của xác minh và băm Argon2id lên độ trễ của vòng I/O. Nếu dùng worker, không gọi SQLite/registry/service đồng thời với vòng select; phải trả kết quả về vòng I/O, kiểm tra lại key/generation rồi mới lưu/bind.

## 9. Logic xác thực client T08

Phạm vi đợt này là Main/IPC/Preload, kho token và reconnect/resume; chưa có page/component/hook auth. App.tsx và UI kết nối T06 giữ nguyên. Không coi dòng trạng thái tài khoản tĩnh ở UI T06 là kết quả xác thực thật; logic tài khoản đọc bằng getAuthState/onAuthState, để UI sau sử dụng.

Từ thư mục client trong PowerShell, chạy:

```powershell
npm run test:auth
npm run test:contracts
npm run test:protocol
npm run test:network
npm run test:ipc
npm run build
npm run test:auth:electron
```

test:auth không cần mở server hoặc có .env. Test dùng schema wire/codec, TcpClient, ConnectionController, AuthController và cầu nối IPC/Preload thật trong bộ nạp test, thay socket/đồng hồ/safeStorage bằng giả lập. Bao gồm token theo server, backend không an toàn, file hỏng, đăng ký không tự login, User không lộ token, lỗi đã làm sạch, retry/resume, expired/revoked/replaced, logout online/offline, logout trước kết nối đầu tiên, callback cũ và race khi mã hóa/giải mã.

Regression bổ sung: đổi cấu hình rồi kết nối thất bại vẫn logout đúng server; cấu hình sửa tiếp trong lúc HELLO chờ không đổi server của lần thử; logout online không xóa token của server khác chỉ vì .env đã sửa. Token hết hạn khi mạng chưa phục hồi hoặc sau Ngắt kết nối vẫn được xóa và không tiếp tục retry/resume. Timer của server cũ không được đóng socket/HELLO mới hoặc xóa token của server mới.

Regression logout online kiểm tra đúng một LOGOUT trên socket đã được server xác nhận, gồm cả lúc LOGIN đã trả thành công nhưng safeStorage còn đang mã hóa nên AuthState chưa authenticated. Marker phiên được gắn với identity/generation, xóa khi socket mất/thay thế; logout sau resume dùng socket mới. Test cũ chấp nhận logout thất bại trong lúc mã hóa đã được sửa: nay phải thu hồi từ xa thành công, login đang chờ không được khôi phục token sau logout. Ca chưa nhận response LOGIN hoặc đã mất generation không được coi là có phiên online đã xác nhận.

Xóa cục bộ và LOGOUT từ xa chạy độc lập: không chờ mã hóa/xóa file xong mới gửi yêu cầu thu hồi. Nếu xóa bản mã bị EACCES, Main vẫn chặn token trong RAM và yêu cầu server thu hồi trên socket hiện hành. Kết quả vẫn báo SESSION_STORAGE_ERROR để không khẳng định đã xóa bản mã; nếu cả hai bước thất bại thì lỗi lưu trữ được ưu tiên. Chỉ trả ok khi cả xóa cục bộ và server xác nhận LOGOUT đều thành công. Test xác nhận lỗi file không khiến LOGOUT bị bỏ qua và generation thay thế không nhận LOGOUT hoặc bị đóng bởi lần logout cũ.

test:auth:electron cần build trước, mở cửa sổ ẩn và dùng IPC, sandbox Preload cùng safeStorage thật của Electron/Windows. Mạng trong test này là giả; không cần server C và không chứng minh auth TCP/TLS end-to-end. Thư mục hồ sơ thử nằm trong Temp, không dùng kho token ứng dụng đang chạy. Windows có thể giữ lại file cache Chromium của hồ sơ thử sau khi app thoát; test xóa token thử khi logout.

**Điểm tích hợp UI:** `AuthProvider`/`useAuth` dùng các phương thức cụ thể trên window.desktop: register/login/logout/getProfile/updateProfile, getAuthState và onAuthState. Login/register trả User; profile trả {user}; listener nhận {status,user} và trả unsubscribe. Listener được đăng ký trước khi đọc snapshot, bỏ snapshot/kết quả cũ và dọn listener khi unmount. Connected chỉ nói TLS/HELLO đã xong; cần AuthState.authenticated để mở chức năng cần đăng nhập. Không lấy token, gọi RESUME_SESSION hoặc mở socket từ Renderer.

Kho phiên là userData/sessions/<server-identity>.bin, với server-identity băm host/port/serverName và nội dung CA. Dùng isAsyncEncryptionAvailable/encryptStringAsync/decryptStringAsync theo Electron 45, không gọi API đồng bộ đã deprecated. Nếu backend không an toàn/không xác minh được hoặc không mã hóa/lưu được, chỉ giữ token trong RAM; nếu không thể xóa bản mã cũ thì báo SESSION_STORAGE_ERROR và chặn nạp lại trong tiến trình hiện tại. Lỗi quyền filesystem phải được khắc phục trước khi có thể bảo đảm token đã xóa khỏi đĩa. Không lưu mật khẩu hoặc token vào .env/localStorage/repo/log. API tham chiếu: [Electron safeStorage](https://www.electronjs.org/docs/latest/api/safe-storage).

Main dùng server_time đã kiểm tra và đồng hồ đơn điệu để kiểm tra token hết hạn; đổi đồng hồ Windows không tự làm phiên hết hạn sớm. Mất mạng giữ token, reconnect dùng TLS/HELLO rồi resume cùng token; không chuyển pending request sang socket mới. Mất phản hồi resume phải đóng socket cũ. Lỗi chứng chỉ/phiên bản không retry; INVALID_SESSION và SESSION_ENDED expired/revoked xóa token, replaced dừng retry và giữ token. Ngắt kết nối chủ động dừng retry nhưng không logout. Logout offline xóa cục bộ và trả CONNECTION_CLOSED, chưa xác nhận thu hồi ở server. Request đã gửi nhưng không rõ kết quả trả OUTCOME_UNKNOWN, không tự phát lại.

Sau khi đã có server_time tin cậy trong tiến trình, Main giữ deadline hết hạn ngay cả khi socket đóng hoặc đang thử kết nối lại; hết hạn xóa token và dừng phục hồi phiên đó. Chuyển sang token/server khác hủy deadline cũ; thoát app dọn timer. Khi mới mở app và chưa có thời gian server đã xác minh, không dùng đồng hồ Windows để kết luận token lưu sẵn hết hạn; đối chiếu sau TLS/HELLO. Logout online chọn server đã xác minh; offline chọn server của lần thử đang chờ/đã thất bại, hoặc cấu hình hiện tại nếu chưa từng thử, rồi xóa đúng kho phiên đó.

Main có registerRecoveryHook để T13/T14 gắn logic đọc lại phòng/bài sau resume. Đợt T08 này chưa gọi LIST_MY_EXAMS/GET_EXAM/GET_EXAM_ANSWERS/GET_ROOM và không tạo lại tài nguyên. Sáu API tài khoản hiện đã có route TLS trên server C, xem mục 8.

### Giao diện auth và tích hợp server C (T08)

Giao diện auth/trang chủ được lấy từ `NihonQuiz-FE-Prototype`; dự án không phụ thuộc đường dẫn prototype khi chạy. Màu sắc, bố cục và minh họa theo bản mẫu; Main/Preload/kho phiên của dự án hiện tại tiếp tục quản lý dữ liệu thật. Không dùng mock đăng nhập hoặc lưu token ở Renderer.

Thông báo nhập liệu dùng ngôn ngữ dành cho người dùng: ví dụ `Vui lòng nhập mật khẩu.`, `Mật khẩu quá ngắn. Vui lòng nhập mật khẩu dài hơn.` hoặc `Tên hiển thị quá dài. Vui lòng rút gọn.` Giới hạn byte/Unicode vẫn kiểm nội bộ theo protocol, không hiển thị byte/UTF-8 và không thay bằng giới hạn số ký tự. Lỗi đăng nhập/đăng ký/hồ sơ chỉ hiển thị tại form/dialog tương ứng; lỗi đọc trạng thái và đăng xuất giữ ở banner chung để không bị mất khi trang thay đổi.

Riêng trường hợp bấm đăng nhập/đăng ký khi chưa kết nối: hiện toast Sonner ở góc dưới phải với nút `Kết nối` để mở dialog, không chèn khung cảnh báo vào form. Toast dùng chung ID để bấm nhiều lần không xếp chồng; lỗi nhập liệu vẫn nằm cạnh trường tương ứng.

Chạy server TLS và cấu hình `client/.env` như phần T05/T06, rồi trong PowerShell tại `client`:

```powershell
npm install
npm run dev
```

App mới mở luôn ở trạng thái chưa kết nối. Lần đầu, hai ô `Địa chỉ máy chủ` và `Cổng` trống, kể cả khi `.env` có giá trị; placeholder chỉ minh họa, không phải dữ liệu được gửi. Main lưu IP/cổng do người dùng xác nhận vào `userData/connection-settings.json`; các lần sau chỉ điền lại để người dùng kiểm tra/sửa, không tự kết nối. Chỉ bấm `Lưu và kết nối` mới bắt đầu kết nối. Sau thao tác chủ động đó, nếu server chưa chạy, địa chỉ vẫn được lưu và client thử lại; nút ngắt/hủy dừng vòng retry.

Sau khi kết nối, mở Đăng ký để tạo tài khoản mới rồi đăng nhập. Có thể xem/sửa tên tại menu tài khoản góc phải. Tài khoản demo trong demo.sql bị vô hiệu hóa, không dùng để thử đăng nhập. Trang chào không có banner kết nối khi chưa thực hiện thao tác; trạng thái/lỗi kết nối nằm trong dialog và toast khi thao tác auth cần kết nối.

Đổi đích kết nối dừng transport cũ trước khi mở đích mới bằng AuthController hiện có; Main xác minh TLS/HELLO rồi chỉ resume token thuộc đúng host/port/serverName/CA. Lưu lại đúng cấu hình của kết nối đang mở không buộc ngắt phiên hiện tại. Hai API IPC cụ thể `getConnectionSettings()` và `saveAndConnect({host, port})` không nhận hoặc trả CA, đường dẫn tệp, serverName, mật khẩu hoặc token. Payload sai, lưu file lỗi và đọc file hỏng có lỗi cục bộ đã làm sạch; lưu file lỗi không đóng kết nối hiện tại. CA/chứng chỉ và tên xác minh TLS vẫn phải được chuẩn bị qua cấu hình Main, chưa có UI chọn CA và không bỏ kiểm tra chứng chỉ để nối LAN.

F5 không đăng nhập lại bằng mật khẩu: Renderer đọc trạng thái Main. Đóng/mở app chỉ khôi phục qua token sau khi người dùng chủ động xác nhận kết nối, nếu hệ điều hành cho phép safeStorage; khi chỉ dùng RAM thì cần đăng nhập lại sau khi thoát. Mất mạng trong quá trình sử dụng vẫn dùng reconnect/resume của T08; đang restoring có thể hủy và đăng xuất. Logout offline/lỗi storage không được trình bày là đã thu hồi phiên từ xa.

Kiểm tra hook, ràng buộc UTF-8 và lỗi race không cần server:

```powershell
npm run test:auth:ui
npm run test:connection-settings
node --test tests/auth.test.cjs tests/auth-ui.test.cjs tests/connection-settings.test.cjs tests/ipc.test.cjs tests/network.test.cjs
```

Nghiệm thu UI thật với server C (Windows + WSL Ubuntu, có sqlite3 và openssl):

```powershell
# Tại thư mục gốc, build server hiện có trước:
wsl -d Ubuntu -- bash -lc 'cd /mnt/c/Users/ADMIN/Desktop/LTM/NihonQuiz && make -C server'
cd client
npm run build
npm run test:startup:electron
npm run test:auth:ui:electron
```

Test tự tạo chứng chỉ CA tin cậy cho localhost, DB v6 rỗng, tài khoản thử, cổng riêng và userData tạm, rồi dừng server/dọn dữ liệu. Không dùng `.env`, tài khoản hoặc DB đang chạy của bạn. Có thể đặt `NIHONQUIZ_TEST_WSL` nếu distro khác Ubuntu; trên Linux cần build server cùng repo và có Electron chạy được trong desktop/Xvfb. Bản này đã chạy nghiệm thu trên Windows với server C trong WSL.

`test:startup:electron` chạy production Main thật bằng hai hồ sơ tạm: lần đầu có env hợp lệ và lần mở lại có IP/cổng đã lưu. Test xác nhận không gọi TLS, không tự resume/retry; form đầu tiên để trống và submit trống không lấy placeholder, form mở lại chỉ điền giá trị đã lưu. Cửa sổ được giữ ẩn trong test.

Phạm vi test gồm: route cần đăng nhập, toast offline không gửi LOGIN/REGISTER, byte UTF-8 và thông báo dễ hiểu, form IP/cổng từ chối dữ liệu sai, lưu/đọc lại cài đặt qua IPC, REGISTER không tự LOGIN, sai/đúng mật khẩu có khoảng trắng, GET/UPDATE_PROFILE thật, F5 không LOGIN lại, đổi sang cổng không có server rồi trở lại đích cũ khôi phục đúng phiên mà không LOGIN lại, đứt mạng rồi TLS/HELLO/RESUME_SESSION, Renderer không có token hoặc storage phiên, từ chối cửa sổ lạ, logout thu hồi DB/xóa token và phiên bị thu hồi đưa UI về login. Kiểm tra form không tràn ngang ở 900×650. Các dòng `Invalid IPC sender` từ cửa sổ lạ là lỗi mong đợi của test. Ảnh và log thử nằm trong `client/out` đã được Git bỏ qua.

`test:auth:electron` vẫn dùng mạng giả để kiểm safeStorage/IPC bản địa; `test:auth:ui:electron` mới nghiệm thu giao diện tới server C thật. Test T06 `test:ipc:electron` dùng dialog kết nối hiện tại thay cho hai nút HTML cũ và vẫn cần server TLS/.env đã cấu hình. Phòng thi/luyện tập/lịch sử chưa nối API trong đợt UI auth này. Chi tiết tại [bàn giao T08](implementation-plan.md#bàn-giao-t08--giao-diện-client-auth-và-tích-hợp).

## 10. Danh mục admin ngân hàng

T09.2.2 triển khai bốn action BANK_LIST_TOPICS, BANK_CREATE_TOPIC, BANK_UPDATE_TOPIC và BANK_GET_TYPE_CATALOG ở repository/service/handler C. Quân đã nối các route TLS sau khi tích hợp T07. `make -C server test-network` kiểm tra đủ bốn lệnh, gồm từ chối kết nối chưa đăng nhập, từ chối user thường và đọc lại role khi role trong DB thay đổi. IPC/Preload và giao diện admin thuộc T09.2.7.

Từ thư mục gốc dự án trong WSL Ubuntu:

```bash
make -C server
make -C server test-bank-catalog
make -C server test
make -C server sanitize
python3 -B -m unittest discover -s server/sql -v
```

Không cần khởi động server, seed admin hoặc sửa DB thật để chạy test-bank-catalog. Fixture nạp schema.sql v6 vào SQLite RAM, tạo tài khoản/phiên thử bằng API session của T07; không dùng mật khẩu thử để đăng nhập TCP. Test khóa DB dùng file /tmp riêng, đóng/unlink sau khi chạy. Makefile test/sanitize chạy thêm bank-catalog-test và kiểm tra ASan/UBSan/leak như các module trước.

T09.2.2 có 15 nhóm test, bao gồm admin/user/anonymous, role đổi trong DB, hết hạn/thu hồi/key cũ, trang đầu/cuối/rỗng, dữ liệu độc lập bộ nhớ, trim Unicode, tên sai/trùng, ID thiếu, catalog đầy đủ dù kho chưa có câu, request/response codec và giữ FK khi đổi tên. Commit veto/BUSY/transaction lồng kiểm tra rollback hoặc bảo toàn transaction caller; response tạo/sửa vượt frame bị chặn trước commit. Kiểm tra escape gần giới hạn dùng codec Jansson thật, không chỉ đếm số ký tự.

Regression PR #18 tạo chủ đề sát trần bằng BANK_CREATE_TOPIC rồi đọc lại BANK_LIST_TOPICS với limit=1, gồm tên thường/tên cần escape và request ID dài tối đa. Danh sách được kiểm tra theo envelope thật của request hiện tại: service chặn payload tự nó đã vượt 1 MiB, handler dùng protocol_response_encode đo toàn response và giải phóng kết quả dở khi vượt trần. Test dữ liệu import phân biệt rõ payload vừa nhưng cộng envelope vượt: vẫn phải trả PAYLOAD_TOO_LARGE, output/batch rỗng và không sửa DB. Tạo/sửa tiếp tục dùng kiểm tra envelope tối đa trước COMMIT; không giảm giới hạn tên hoặc thay giao thức để né lỗi.

Chủ đề admin dùng id DESC và pagination limit mặc định 20, miền 1..100, offset mặc định 0. LIST_TOPICS phục vụ thi của Quân vẫn giữ hành vi riêng. Danh mục admin đọc cả dạng chưa có kho từ jlpt_question_types/jlpt_level_question_types, trả code/category/position/option_count/selection_unit/levels; không cho sửa quy tắc catalog. Thêm/đổi tên chủ đề dùng UNIQUE hiện có, không lower-case tên và không thêm cột/status; giữ nguyên ID và tham chiếu của questions/exams.

Service dùng require_admin_tx hiện có để kiểm tra phiên và role trong cùng transaction. Repository _tx không tự BEGIN/COMMIT/ROLLBACK; lỗi DB không lộ SQL/đường dẫn. Bốn handler không sửa socket hoặc event bus, không phát event mới; response thành công và lỗi tiếp tục theo envelope V1. API client, quản lý nhóm/câu, media/upload và UI nằm ngoài đợt này. Xem [bàn giao T09.2.2](implementation-plan.md#bàn-giao-t0922--danh-mục-admin-phía-server) để xem chi tiết danh mục và phần tích hợp route.

## 11. Đọc nhóm ngân hàng admin T09.2.3

T09.2.3 triển khai `bank_list_groups`/`bank_get_group` và hai handler `BANK_LIST_GROUPS`/`BANK_GET_GROUP` của Việt. Đây là API đọc toàn bộ ngân hàng dành cho admin: có nhóm tắt, nhóm rỗng, câu tắt, đáp án đúng và transcript. Không dùng DTO này thay dữ liệu bài thi của người học. Bốn helper repository `_tx` dùng snapshot của caller; service tự mở snapshot và gọi `require_admin_tx` để đọc lại quyền từ DB.

Từ thư mục gốc trong WSL Ubuntu:

```bash
make -C server test-bank-groups
make -C server test
make -C server sanitize
python3 -B -m unittest discover -s server/sql -v
```

Không cần mở server hoặc sửa DB thật. `bank_groups_test.c` nạp schema v6 trong RAM, tạo fixture riêng; test khóa DB/snapshot dùng file `/tmp` tự dọn. Test chung và ASan/UBSan bao gồm bộ đọc nhóm mới. Bộ này có 15 nhóm test: bộ lọc cùng một câu, null/omit, pagination, trạng thái readiness, nhóm tắt/rỗng, thứ tự position, metadata media không trùng/không có đường dẫn, tham chiếu đề đang chờ, quyền/phiên/role, handler/codec, frame, ownership/tăng mảng lồng nhau và lỗi transaction/DB.

Regression PR #20 kiểm tra `topic_id=999` không tồn tại trả `INVALID_PAYLOAD`, khác với chủ đề tồn tại nhưng không có nhóm khớp trả trang rỗng thành công. Tra chủ đề nằm trong cùng snapshot với kiểm tra admin và đọc trang; không mở kết nối/transaction riêng. Test thêm thứ tự lỗi quyền, response lỗi V1, offset ngoài kết quả và WAL khi kết nối khác tạo chủ đề sau khi snapshot đã bắt đầu.

`BANK_LIST_GROUPS` trả summary theo id giảm dần, limit mặc định 20 trong miền 1..100 và `has_more`. Bộ lọc cấp câu dùng cùng một EXISTS. `BANK_GET_GROUP` trả nguyên nhóm, gồm metadata media theo id; không đọc byte ảnh/audio, không thay đổi ngân hàng hoặc snapshot đề. Kết quả quá 1 MiB bị từ chối theo toàn bộ envelope thật; document lưu có whitespace được compact trước khi đo. Không thêm giới hạn số câu riêng hoặc phân trang cắt ngang nhóm.

Hai route đọc nhóm đã được nối vào router ở T09.2.7. Chạy `make -C server test-network` để kiểm thử qua TLS với DB tạm, gồm quyền admin, nhóm đã tắt, chi tiết câu và lựa chọn, cùng mã lỗi cho ID không tồn tại. Phần ghi nhóm C ở T09.2.4 được mô tả bên dưới; bật/tắt riêng, upload và UI nằm ở các task kế tiếp. Chi tiết đọc nằm trong [bàn giao T09.2.3](implementation-plan.md#bàn-giao-t0923--đọc-nhóm-ngân-hàng-phía-server).

## Ghi nhóm ngân hàng admin (T09.2.4)

Chạy trong WSL/Linux từ thư mục gốc repo:

```bash
make -C server test-bank-write
make -C server sanitize-bank-write
```

`bank_write_test.c` dùng DB v6 trong RAM, schema/demo thật và phiên admin riêng; ca DB bận dùng file /tmp tự dọn. Không sửa DB đang dùng hoặc cần mở server. Test/sanitize chung đã bao gồm bộ ghi mới. Chạy kiểm tra hồi quy với:

```bash
make -C server test
make -C server test-network
python3 -B -m unittest discover -s server/sql -v
```

Có 17 nhóm test cho validator, links chủ đề/cấp/dạng/media, quyền/phiên/role, thêm/sửa nguyên tử, tạo phiên bản khi nhóm đã được đề dùng, bảo toàn snapshot/kết quả, FK hoãn tại COMMIT, lỗi ghi/commit, DB bận, bản nháp/readiness, tương thích trường mở rộng V1, nhóm 501 câu, lỗi cấp phát, nhóm nháp lồng sâu và ngữ liệu v6 bị hổng vị trí. Test biên tìm kích thước lưu tối đa, đọc lại qua handler/codec với response đúng 1048576 byte và kiểm tra thêm một byte bị từ chối mà dữ liệu đã lưu giữ nguyên.

Regression cấp phát quét các điểm malloc JSON của validator/service và ba calloc bitmap vị trí bằng fault injection chỉ trong executable test. Input hợp lệ khi hết bộ nhớ trả INTERNAL_ERROR với issues rỗng; dữ liệu sai vẫn trả INVALID_PAYLOAD. Test còn gây lỗi sau khi nhóm mới đã được tạo và nhóm cũ đã bị tắt để xác nhận rollback cả hai thay đổi, sau đó khôi phục allocator và ghi thành công. Jansson có nhánh báo lỗi syntax khi malloc lỗi nên parser document kiểm tra thêm ENOMEM; không sửa schema, socket, router hoặc phần Quân.

Regression PR #25 kiểm tra nhóm nháp DB v6 có document lồng 129, 256 và 480 tầng paragraph: đọc qua bank_get_group, chuyển nguyên DTO đã đọc thành BankGroupInput, lưu và đọc lại để so sánh instructions, stimuli, prompt/target, option/media và đáp án. Validator ghi không còn trần 128 tầng riêng; giới hạn parse Jansson, CHECK JSON của SQLite và frame áp dụng như luồng dữ liệu hiện có. Kiểm tra target/liên kết vẫn hoạt động với node ở sâu.

Regression vị trí ngữ liệu đọc nhóm v6 có position=2 hoặc 2/7 rồi dùng bank_group_prepare_edit để chuẩn bị BankGroupEdit trước khi lưu. Helper chỉ cấp phát mảng, mượn chuỗi/document nguồn; giữ DTO nguồn sống đến khi ghi xong và dọn mảng bằng bank_group_edit_free. Ngữ liệu được sắp theo position cũ rồi đánh lại 1..n trên bản sao; giữ nguyên câu/options, ID node/target và nội dung. Test kiểm tra sửa transcript của nhóm 30 tạo bản mới mà snapshot/kết quả cũ giữ nguyên, nhóm chưa tham chiếu giữ ID khi lưu, OOM/nguồn sai và free lặp. Request wire có vị trí hổng/trùng vẫn bị từ chối; UI T09.2.7 cần áp dụng cùng quy tắc chuẩn bị input, chưa được triển khai ở lượt này.

`bank_create_group`/`bank_update_group` trả BankWriteResult sau COMMIT; caller tải lại group_id thực tế để có ID câu mới. Repository `_tx` không quản lý transaction hoặc quyền; caller phải rollback nếu một bước ghi lỗi. Bản đã tham chiếu được sao thành nhóm mới và tắt nhóm cũ trong cùng transaction, không đổi đề/điểm cũ. Không tự retry khi mất response vì chưa có revision/idempotency key cho thao tác ghi.

Lượt T09.2.4 chỉ triển khai validator/repository/service C và helper đo kích thước dùng lại serializer đọc. Hai handler ghi, đăng ký router và Main/Preload/UI thuộc tích hợp T09.2.7; phần bật/tắt server T09.2.5 được mô tả bên dưới, upload thuộc T09.2.6. Bàn giao chi tiết nằm trong [implementation-plan.md](implementation-plan.md#bàn-giao-t0924--thêmsửa-nhóm-phía-server).

## Bật/tắt nhóm ngân hàng admin (T09.2.5)

Chạy từ thư mục gốc trên Linux/WSL, không cần mở server hoặc sửa DB thật:

```bash
make -C server test-bank-status
make -C server sanitize-bank-status
```

`bank_status_test.c` nạp schema/demo v6 trong RAM và tạo phiên admin riêng. Có 12 nhóm test, gồm 21 trường hợp readiness, quyền/phiên/role, bật/tắt lặp, summary nullable, difficulty nhóm NULL, custom/JLPT, bảo toàn nội dung/snapshot/bài làm/kết quả, dữ liệu v6 có transcript lớn hoặc stimuli.position hổng và rollback khi DB/COMMIT lỗi. Regression kiểm tra instructions/ngữ liệu/prompt/lựa chọn vượt frame công khai bị từ chối bật, nhóm khác cùng quota vẫn ghép được, biên frame vừa đủ và thêm một byte, transcript lớn vẫn hợp lệ dù raw snapshot quá cỡ, lỗi đọc payload rollback và nhóm quá cỡ vẫn tắt được. Ca BEGIN/COMMIT bị khóa dùng file /tmp tự dọn; dữ liệu thiếu đáp án được nhập sai FK có chủ ý chỉ trong DB test để kiểm tra view chặn bật. Bộ này đã được thêm vào test/sanitize chung.

`bank_group_set_active_tx` chỉ cập nhật cờ trong transaction caller. `bank_set_group_active` xác minh admin, UPDATE trước rồi kiểm tra bank_ready_groups và frame công khai bằng exam_plan_group_fits, COMMIT thành công mới trả summary. Phép đo dự phòng metadata tối đa V1, không tính transcript/đáp án đúng/storage_key vào dữ liệu thí sinh. Bật nhóm chưa đủ điều kiện rollback với INVALID_PAYLOAD; frame quá lớn rollback với PAYLOAD_TOO_LARGE. Tắt nhóm không đo frame, không đổi cờ từng câu hoặc tạo phiên bản nội dung mới. Summary không chứa document và không cần free. Cả hai API không phát event, không đổi đề/điểm cũ.

Đây là repository/service C của T09.2.5. Handler BANK_SET_GROUP_ACTIVE, route và Main/Preload/UI được tích hợp ở T09.2.7; hiện chưa gửi TCP action này để nghiệm thu. Bàn giao tại [implementation-plan.md](implementation-plan.md#bàn-giao-t0925--bậttắt-nhóm-phía-server).

## 12. Đo tải TCP/TLS với 50 client (T16)

Chạy trên Linux hoặc WSL từ thư mục gốc của repo.

```bash
make -C server test-tls-load
```

Công cụ khởi động server C trên `127.0.0.1`, xác minh chứng chỉ TLS cho `localhost` và dùng DB v6 tạm. Bước chuẩn bị tạo 50 tài khoản riêng qua REGISTER, nằm ngoài phần đo. Server, DB và chứng chỉ được dọn sau khi chạy.

1. Mở 50 kết nối TCP/TLS cùng lúc, sau đó gửi HELLO trên cả 50 kết nối.
2. Cho một client đăng nhập và đo 10 PING khi rảnh. Giữ client này để đo PING trong lúc 49 client còn lại gửi LOGIN cùng lúc.
3. Sau khi đợt LOGIN kết thúc, mỗi client gửi thêm 5 PING trên kết nối của mình, tổng cộng 250 PING.

Mỗi dòng báo số thành công, số lỗi và độ trễ p50, p95, lớn nhất tính theo mili giây. Độ trễ TCP/TLS gồm cả mở TCP lẫn bắt tay TLS. Độ trễ request tính từ lúc gửi đến khi nhận và kiểm tra response. P95 lấy theo thứ hạng gần nhất và chỉ tính mẫu thành công. Công cụ trả mã thoát khác 0 khi có lỗi và dùng timeout 20 giây cho mỗi thao tác socket. Dùng chênh lệch giữa hai dòng PING khi rảnh và trong đợt LOGIN để quan sát ảnh hưởng của đăng nhập lên vòng I/O. Số đo phụ thuộc máy chạy và được báo để so sánh, chưa đặt ngưỡng độ trễ cố định.

## 13. Đo tải phòng thi với 50 client (T16)

Chạy từ thư mục gốc trên Linux hoặc WSL.

```bash
make -C server test-room-load
```

Công cụ dùng server C trên loopback, TLS có xác minh chứng chỉ và DB v6 tạm. Phòng có một câu với đáp án đã biết và hạn làm bài 15 giây. Sau khi chủ phòng tạo phòng, 49 client gửi JOIN_ROOM đồng thời. Cả 50 client tải đề và lưu đáp án. Một đợt 40 client gửi SUBMIT_EXAM, 10 client còn lại chờ server tự chốt.

Kết quả hiển thị số thành công, lỗi và độ trễ p50, p95, lớn nhất theo từng thao tác. Dòng chờ EXAM_CLOSED gồm cả thời gian đợi hết hạn. Dòng cuối báo số giây từ hạn thi đến lúc server ghi đóng phòng. Công cụ xác minh 50 kết quả qua phân trang, điểm theo đáp án đã lưu, sự kiện riêng từng người và thời điểm tự nộp bằng hạn thi. Kịch bản trả mã thoát khác 0 nếu có lỗi.


## 14. Kiểm thử khởi động lại với phòng quá hạn (T16)

Chạy `make -C server test-network` để chạy ca `test_restart_with_overdue_room` cùng bộ TLS. Ca này tạo một phòng với hai người, lưu đáp án cho cả hai và cho một người nộp trước. Server dừng khi phòng vẫn đang thi, chờ qua hạn rồi khởi động lại với cùng DB v6 tạm.

Test đọc SQLite trước khi mở kết nối mới để xác nhận bộ hẹn giờ tự đóng phòng. Sau đó client đọc trạng thái và kết quả qua TLS để kiểm tra bài nộp trước giữ nguyên, bài chưa nộp được chấm từ đáp án đã lưu và có thời điểm nộp bằng hạn thi.

## 15. Kiểm thử socket và tài nguyên server (T16)

Chạy `make -C server test-network` trên Linux hoặc WSL. Hai ca kiểm thử dùng server TLS cục bộ và DB tạm.

- Một client để hai phản hồi đọc nhóm ngân hàng chưa đọc trong lúc một client khác gửi PING. Sau đó client đầu đọc đủ nội dung và kiểm tra đúng thứ tự cả ba phản hồi của mình.
- Server giới hạn hai kết nối. Một client giữ kết nối, trong khi client còn lại mở kết nối, gửi HELLO/PING rồi đóng TLS 32 lần. Sau mỗi lần đóng, client giữ kết nối vẫn nhận được PING và vòng kế tiếp dùng lại slot vừa giải phóng.

Để kiểm tra chính tiến trình server chạy các ca mạng bằng ASan/UBSan, build vào thư mục riêng và bật kiểm tra rò bộ nhớ.

```bash
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  make -C server BUILD_DIR=build/t16-socket-asan \
  CFLAGS='-std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' \
  LDFLAGS='-fsanitize=address,undefined -no-pie' test-network
```

## 16. Đo PING theo mức đăng nhập đồng thời (T16)

Chạy trên Linux hoặc WSL từ thư mục gốc.

```bash
make -C server test-login-ping-levels
```

Công cụ dùng server C, DB và chứng chỉ TLS tạm trên loopback. Một client giữ phiên và đo 10 PING khi rảnh. Sau đó công cụ thử 4 mức tải gồm 1, 10, 25 và 49 client đăng nhập đồng thời, mỗi mức 5 đợt. Thứ tự các mức tải được luân phiên giữa các vòng. TCP/TLS và HELLO được chuẩn bị xong trước khi đo từng đợt.

Mỗi đợt gửi đúng một PING từ client quan sát, sau khi các client tải đã gửi LOGIN. Công cụ kiểm tra PING bắt đầu trước khi toàn bộ phản hồi LOGIN được nhận. Báo cáo theo mức tải gồm số mẫu, số lỗi, p50, p95 và độ trễ lớn nhất của LOGIN và PING. Với 5 mẫu PING mỗi mức, p95 theo thứ hạng gần nhất chính là mẫu lớn nhất. Số đo dùng để so sánh trên cùng máy và không đặt ngưỡng độ trễ cố định.

## Media và upload ngân hàng admin (T09.2.6)

Chạy tại thư mục gốc trên Linux/WSL, không cần mở server, tạo tài khoản hoặc sửa DB thật:

```bash
make -C server test-bank-media
make -C server sanitize-bank-media
```

Bộ `bank_media_test.c` tạo DB schema/demo v6 trong RAM và thư mục `/tmp/nihonquiz-bank-media-XXXXXX` riêng cho từng ca. Có 14 nhóm test: upload ảnh/audio thật, hash/size và ghép preview, phiên bản bất biến, phân trang theo id/giới hạn frame, quyền và chủ phiên, giới hạn dung lượng/slot/chunk, offset/EOF/idle timeout, MIME/header/alias, ghi một phần/EINTR và lỗi file/DB, BUSY tại BEGIN/COMMIT, symlink, shutdown/restart và crash sau tạo file trước INSERT. File test được dọn; ca crash xác nhận registry mới không tự xóa file mồ côi không sở hữu rồi fixture dọn chúng. ASan/UBSan và kiểm tra leak qua target sanitize-bank-media; bộ mới cũng được thêm vào test/sanitize chung.

Module có repository/service/registry C và đã nối vòng đời server. App tạo registry vào `ServiceContext.bank_uploads` bằng giới hạn mặc định, timer của vòng net gọi expire mỗi giây với Unix giây, shutdown giải phóng registry trước session/DB/config. Cleanup cũng chạy khi khởi tạo thất bại. Handler và client ở T09.2.7. Chưa có route upload/preview admin hoặc UI để thử bằng TCP. Các API `GET_ASSET` phục vụ bài thi và helper đọc file của Quân giữ nguyên.

Nơi lưu file dùng `ServerConfig.media_root` hiện có. Thư mục gốc phải tồn tại và có quyền ghi; module tự tạo hai thư mục con. Ví dụ chạy từ thư mục `server` với mặc định `media_root=sql`:

```text
server/sql/
  demo-assets/             # File mẫu hiện có, tiếp tục đọc được
  .bank-upload/<upload_id> # Tệp đang nhận, tên do server sinh
  bank-assets/<asset_id>   # Phiên bản hoàn tất, không ghi đè
```

Hai thư mục runtime mới đã được gitignore. SQLite chỉ lưu metadata và storage_key tương đối như `bank-assets/<asset_id>`, không lưu byte file. Không di chuyển file mẫu hoặc đổi mặc định config trong T09.2.6. Nếu triển khai với `--media-root` khác, thư mục đó cần chứa đủ media cũ theo storage_key đã có; tự đổi gốc không di chuyển file.

Mặc định upload 100 MiB/file, hai upload trên toàn registry, chunk tối đa 49152 byte và idle timeout 120 giây sau BEGIN/chunk hợp lệ gần nhất. Header nhận diện PNG/JPEG/GIF/WebP, WAV/MP3/Ogg audio/FLAC, lưu MIME chuẩn; danh sách alias và giới hạn kiểm tra header ở protocol mục 7.4.4. Đây không phải bộ giải mã hoàn chỉnh; UI xử lý lỗi phát/hiển thị khi làm preview.

FINISH kiểm hash/kích thước thực, fsync file mới rồi INSERT/COMMIT metadata; lỗi dọn đúng file mới của thao tác. Đổi media là upload phiên bản mới rồi dùng service sửa nhóm T09.2.4 để thay asset_version_id, không sửa file/metadata cũ. Destroy/expire không xóa asset hoàn tất. Registry không tồn tại qua crash; file mồ côi có thể còn lại nếu process chết giữa file/DB hoặc cleanup I/O lỗi. Cần đối soát với bảng assets trước khi dọn thủ công, không xóa hàng loạt trong media_root. Bàn giao chi tiết tại [implementation-plan.md](implementation-plan.md#bàn-giao-t0926--mediaupload-phía-server).

Regression FINISH kiểm tra riêng EIO/EOF bất ngờ ở header, lỗi đọc codec Ogg/MP3 và lượt băm: trả INTERNAL_ERROR, rollback và dọn file/slot, output rỗng. Định dạng/MIME sai vẫn INVALID_PAYLOAD; EINTR/đọc một phần vẫn hoàn tất được với hash đúng. Chạy lại bằng hai target media phía trên.

Regression độ bền thư mục bơm EIO riêng cho fsync(media_root), nhận diện descriptor bằng dev/inode để không nhầm với fsync file hoặc thư mục bank-assets. BEGIN đồng bộ media_root sau khi mở thành công cả .bank-upload và bank-assets, trước khi đóng descriptor gốc hoặc tạo tệp tạm. Lỗi đồng bộ trả INTERNAL_ERROR, không cấp upload_id/slot, không có tệp mới hoặc metadata asset. Thử lại vẫn đồng bộ cả khi hai thư mục đã tồn tại từ lần lỗi trước; bỏ lỗi thì upload/FINISH thành công bình thường. Việc fsync file và bank-assets tại FINISH được giữ nguyên. Test dùng DB RAM và thư mục /tmp riêng; không mô phỏng cắt điện phần cứng.

### Kiểm thử vòng đời upload trong app/loop

Chạy trong WSL tại gốc repo:

```sh
make -C server/tests ../build/interfaces-test
server/build/interfaces-test
make -C server/tests test-bank-media
make -C server test-network
```

`interfaces_test.c` dùng linker wrapper để quan sát lời gọi thật, kiểm tra tạo registry bằng giới hạn mặc định, timer chạy expire đúng nhịp với Unix giây, shutdown lặp an toàn, lỗi tạo registry và lỗi TLS sau khi registry đã tạo. `bank_media_test.c` kiểm tra nghiệp vụ dọn file tạm và giải phóng slot bằng registry thật. Các test dùng DB/thư mục tạm, không sửa dữ liệu local.

## Đọc lựa chọn cá nhân theo revision (T10)

Router đã đăng ký `GET_EXAM_ANSWERS` qua TLS. Bộ test answer-reader kiểm tra JSON envelope đi qua `protocol_parse_request` → handler → encoder, gồm response thành công và error builder cho `ANSWERS_CHANGED`. Các ca gọi trực tiếp handler kiểm riêng validator, giá trị mặc định và lỗi cấp phát. Client/UI phục hồi nằm ở T14.

Chạy từ thư mục gốc trên Linux/WSL, không cần mở server hoặc sửa DB thật:

```bash
make -C server test-answer-reader
make -C server sanitize-answer-reader
```

`answer_reader_test.c` có 15 nhóm test trên schema/demo v6 trong RAM: cursor/limit/revision, lựa chọn thưa và trang cuối, quyền sở hữu/phiên/role, room/practice trước và sau nộp, lựa chọn phần thi cũ, handler/default/kiểu dữ liệu/details/frame, JSON envelope qua parser/handler/encoder, rollback/timeout và sự kiện đã commit, lỗi cấp phát, WAL snapshot và DB BUSY. Có ca đọc khi kết nối khác giữ write lock để xác nhận luồng thông thường chỉ cần read transaction. File /tmp của ca cạnh tranh được fixture dọn, không dùng DB project.

Ca dữ liệu lớn tạo 25 nhóm x 1000 câu, lưu snapshot và bắt đầu bằng helper thật của Quân; sau đó phục hồi 25.000 lựa chọn qua 250 response, mỗi response 100 mục và nhỏ hơn 1 MiB, không mất/trùng vị trí. Để seed nhanh lựa chọn lịch sử/phần thi đã qua, fixture RAM tạm bỏ trigger answers_insert_open rồi khôi phục; trigger tăng revision vẫn hoạt động. Đây không phải thay đổi schema hoặc đường ghi production. Bộ test/sanitize chung đã bao gồm target answer-reader; sanitizer kiểm tra cả cleanup khi cấp phát JSON thất bại ở từng điểm.

Request cần revision lấy từ GET_EXAM; cursor mặc định 0, limit mặc định 100, miền 1..100. Trang trả tổng answer_count của cùng revision và chỉ các cặp position/selected_option_position. `ANSWERS_CHANGED` giữ revision mới trong error.details; handler không tự dựng trang thành công khi lỗi. Service kiểm quyền, hoàn tất quá hạn qua helper của Quân bằng transaction ghi riêng nếu cần, rồi đọc trang trong snapshot mới. Caller phải xử lý/free EventBatch ngay cả khi service/handler trả lỗi sau bước hoàn tất đã commit.

Regression PR #31 có bốn envelope JSON dạng text: trang đầu limit=2, request omit cursor/limit kèm extension V1/Unicode, trang cuối và revision cũ. Mỗi envelope phải parse được thành GET_EXAM_ANSWERS với must_close=false rồi truyền kết quả parser vào handler; nhánh lỗi đi qua protocol_build_error giống cách tầng net dựng lỗi. Test hủy request trước khi encode để kiểm ownership, đọc lại JSON response và đối chiếu version/type/request_id/action/server_time, items/cursor hoặc error.details.answers_revision.

Chạy `make -C server test-network` để kiểm tra xác thực, quyền đọc, phân trang, `ANSWERS_CHANGED` kèm revision hiện tại và đọc lại lựa chọn sau khi nộp qua TLS. Checklist nghiệm thu nằm trong [phần bàn giao T10](implementation-plan.md#bàn-giao-t10--answer-reader-của-việt).

## Client phòng thi T13

Chạy server TLS như hướng dẫn hiện có, mở client, chọn địa chỉ/cổng trong Cài đặt và kết nối thủ công rồi đăng nhập. Vào **Phòng thi** để xem danh sách thật. **Tạo phòng** mở trang cấu hình riêng; ba lựa chọn là tùy chỉnh theo độ khó, theo phần thi JLPT, và tùy chỉnh theo dạng câu hỏi. Danh mục chủ đề/dạng và lượng kho lấy từ server. Mã phòng do server cấp. Nếu DB chưa có kho phù hợp, giảm số lượng hoặc đổi bộ lọc; thông báo thiếu câu hỏi là kết quả kiểm tra nghiệp vụ, không dùng dữ liệu giả để thay thế.

Hai người có thể đăng nhập hai tài khoản trên hai máy cùng server: A mở danh sách, B tạo phòng; A thấy phòng mới mà không cần tải lại. A tham gia từ card hoặc nhập mã, B thấy thành viên cập nhật. A có thể rời khi phòng chờ; B bắt đầu/kết thúc phòng bằng nút xác nhận. Chủ phòng không rời/hủy phòng chờ bằng V1. Danh sách dùng `has_more`, không hiển thị tổng số trang suy đoán; thay đổi phòng tự đưa danh sách về trang đầu và giữ bộ lọc. Phòng đang chạy mới hiển thị trạng thái; màn hình câu hỏi/media thuộc T14, kết quả chi tiết thuộc task tiếp theo.

Lệnh từ `client/`:

```powershell
npm run test:rooms
npm run test:contracts
npm run build
npm run test:rooms:electron
```

`test:rooms` chạy regression độc lập server cho Main/IPC/Preload, ba cấu hình, phân trang danh mục, dirty/debounce, một request đang chờ, phản hồi cũ, đổi tài khoản, sự kiện và cảnh báo thao tác chưa rõ kết quả. `test:rooms:electron` cần binary `server/build/nihonquiz-server` đã build trên Linux/WSL cùng `openssl`, `sqlite3`; Windows mặc định dùng distro Ubuntu, có thể đổi bằng `NIHONQUIZ_TEST_WSL`. Test tự tạo chứng chỉ/DB schema+demo v6 và tài khoản riêng trong thư mục tạm, tự mở port ngẫu nhiên, dừng đúng tiến trình server và dọn fixture; không cần sửa `.env`, chạy server trước hoặc dùng DB thực. Fixture thêm 25 thành viên để kiểm tra trang thành viên tiếp theo. Screenshot kiểm tra nằm trong `client/out/rooms-*.png` (không commit).

F5 tại phòng sẽ đọc lại auth/chi tiết/thành viên. Khi transport bị ngắt trong phiên đã đăng nhập, cơ chế T08 resume trên kết nối mới rồi T13 chỉ đọc lại dữ liệu. Không tự gửi lại CREATE/JOIN/START/CLOSE/LEAVE. Nếu kết quả thao tác chưa xác định, hãy kiểm tra phòng hoặc danh sách trước khi thử lại; cảnh báo không khẳng định thao tác đã thất bại. Giới hạn và phạm vi bàn giao tại [T13](implementation-plan.md#bàn-giao-t13--client-danh-sách-và-phòng-chờ).

Nút trên card phân biệt chủ phòng, thành viên và người ngoài. Chủ phòng thấy `Mở phòng` khi đang chờ và `Vào phòng` khi đang thi; phòng đã kết thúc hiện `Xem phòng` cho cả chủ phòng và thành viên. Thành viên khác thấy `Vào phòng` khi phòng chưa kết thúc. Chỉ người ngoài ở phòng đang chờ thấy `Tham gia`; phòng đã bắt đầu/kết thúc khóa nút với người ngoài. `RoomSummary` không có trường thành viên hiện tại nên client dùng `GET_ROOM` vốn chỉ cho thành viên để kiểm tra các card đang hiển thị, tuần tự tối đa một request. Chỉ `FORBIDDEN` xác nhận chưa tham gia; lỗi mạng/IPC cho phép thử lại, không suy đoán thành viên. Không gọi JOIN_ROOM để dò trạng thái. Response của trang/phiên/tài khoản cũ bị bỏ; quay lại danh sách, F5 và resume đọc lại quyền từ server. Thành công join/leave không bị một lần đọc cũ ghi đè.

Regression gồm bảng nút cho mọi trạng thái, một lượt kiểm tra đang chờ, đổi trang/tài khoản, lỗi vận chuyển và join/leave xen với response cũ. Test Electron/TLS hai tài khoản xác nhận: đã tham gia → về danh sách → F5 vẫn `Vào phòng`, mở lại không gửi JOIN_ROOM; rời phòng trở lại `Tham gia`; người ngoài không mở được phòng đang thi/kết thúc, thành viên vẫn mở được phòng của mình.

Nếu lần đọc `getAuthState()` ban đầu của `RoomsStore` lỗi IPC, giao diện báo `Chưa thể kiểm tra phiên đăng nhập. Vui lòng thử lại.` thay vì giữ placeholder vô hạn. Nút `Thử lại` của thông báo, `Tải lại` danh sách hoặc phòng chờ đều có thể đọc lại phiên; mỗi lần chỉ một lượt đọc đang chờ, không polling hoặc đăng nhập lại tự động. Khi đọc thành công, màn hình đang mở được tải tiếp dù Main không phát thêm AuthState. Sự kiện phiên mới có ưu tiên hơn kết quả đọc cũ; kết quả từ lần mount cũ, trước logout hoặc từ tài khoản cũ không được áp lại. Chưa xác minh được phiên thì không gửi thao tác ghi phòng.

Main giữ nguyên `ROOM_NOT_WAITING` và `ROOM_NOT_STARTED` với thông báo tiếng Việt theo trạng thái phòng, không đổi thành `INTERNAL_ERROR` hoặc đưa chi tiết lỗi server ra UI. Khi một thao tác ghi trả hai mã này, store tải lại danh sách/chi tiết đang mở và trả lỗi cho nơi gọi; không gửi lại JOIN/LEAVE/START/CLOSE. Regression đơn vị bao phủ lỗi đọc phiên ban đầu rồi retry không có event mới, retry đồng thời, phòng chờ, đổi tài khoản/logout và cleanup/remount; bộ client liên quan có 127 test. Ca Electron/TLS giữ JOIN trước khi gửi, cho chủ phòng START rồi mới thả JOIN, xác nhận thông báo đúng, card bị khóa theo trạng thái mới và server chỉ nhận một JOIN. Các ca này không sửa auth/server/router/net của Quân; không mở rộng sang T14.

Khi đổi tab trạng thái, Renderer tạm giữ giao diện trang trước trong lúc chờ nhưng đặt nội dung `inert` và khóa phân trang; không coi đây là dữ liệu mới của bộ lọc. Loading dùng lớp phủ sau 150 ms và thông báo hỗ trợ đọc màn hình, không chèn/xóa dòng làm đổi vị trí khung. Vùng rỗng/loading giữ cùng chiều cao tối thiểu. Test Electron giữ response LIST_ROOMS lại để đo vị trí/chiều cao vùng kết quả và vị trí phân trang khi đổi tab từ danh sách rỗng; khung giữ nguyên trong lúc chờ, vị trí đầu khung/phân trang vẫn ổn định khi dữ liệu mới về. Có ca tải lại trang rỗng kiểm tra geometry trước/trong/sau và xác nhận dữ liệu cũ không thể tương tác khi đang tải. Cache/revision, một request đang chờ và kiểm tra phiên vẫn theo T13.

Trang tạo phòng đặt chỉ báo tải danh mục trong ô cố định cạnh tiêu đề cấu hình; không thêm/xóa dòng loading ở đáy fieldset. Chế độ theo dạng chừa sẵn chỗ cho thông báo kho rỗng. Khi gửi lại form đã có lỗi, giữ thông báo hiện có trong lúc chờ kết quả thay vì xóa rồi chèn lại; chỉnh input vẫn xóa lỗi cũ. Test Electron bấm liên kết Tạo phòng từ danh sách, giữ response danh mục rồi thả ra để đối chiếu cạnh dưới/chiều cao form và vị trí khối nút thao tác. Có ca gửi cấu hình thiếu kho hai lần, giữ response lần gửi lại để xác nhận lỗi không biến mất làm form co rồi giãn.

Chọn hình thức JLPT sẽ hiện ô Thời lượng chỉ đọc theo cấp đang chọn: N5 90, N4 115, N3 140, N2 155, N1 165 phút. Bảng xem trước nằm trong model/config.ts của tính năng rooms, khớp seed jlpt_test_sections schema v6; API danh mục hiện chưa trả thời lượng này. Khi tùy chỉnh dữ liệu thời lượng ngoài seed, cần đồng bộ bảng xem trước; response tạo/phòng chờ vẫn dùng thời lượng thật từ server. Request JLPT tiếp tục bỏ duration_seconds. Chuyển về tùy chỉnh cho phép sửa lại số phút đã nhập, không lấy thời lượng JLPT thay cho giá trị đó. Test UI đối chiếu cả năm cấp với DB fixture.

Card bên phải trang tạo phòng theo prototype: **Xem lại trước khi tạo**, tóm tắt cấp độ/thời lượng, tổng số câu và phân bố độ khó; theo dạng tách câu độc lập khỏi nhóm bài. Thay đổi input cập nhật card ngay; dữ liệu không hợp lệ chưa tính được hiển thị “—”. Chế độ JLPT hiện thời lượng từng phần, không điền số câu từng phần giả trước khi server ghép đề. Lỗi gửi form và nút **Tạo phòng thi** nằm ở footer của card. Nút này và nút tham gia bằng mã dùng submit thật; kiểm thử click nút qua Preload/IPC/server, không gọi requestSubmit thay thao tác người dùng.

Để có kho mock rộng trong DB hiện có, chạy `python3 -B server/sql/seed_mock_bank.py server/data/nihonquiz.sqlite --media-root server/data/media` từ gốc repo trong WSL. Mặc định có 12 chủ đề, 9.960 nhóm/13.140 câu, đủ các cấp/dạng/mức khó; chạy lại không thêm trùng cùng bộ mẫu. Server đọc file mẫu bằng `--media-root server/data/media`, client mở lại trang Tạo phòng để tải catalog. Dữ liệu cũ được giữ nguyên; không thêm tài khoản/phòng giả. Xem [hướng dẫn seed](../server/sql/README.md#seed-kho-mock-rộng-vào-db-đang-dùng). Biến test `NIHONQUIZ_TEST_WIDE_BANK=1` bật cùng bộ seed trên DB tạm của test Electron và kiểm tra cả ảnh/audio qua TLS.

Client tải danh mục chủ đề một lần khi mở trang; chỉ đọc kho dạng khi chọn custom/by_type. Đổi cấp/chủ đề trong chế độ này giữ tối đa một LIST_QUESTION_TYPES đang chờ, bỏ bộ lọc trung gian và chỉ tải bộ lọc mới nhất sau đó. JLPT và custom/total không gọi truy vấn kho dạng để xem trước thời lượng.

Kho lớn từng làm START_ROOM vượt timeout 15 giây do lấy media qua view toàn kho và lặp lại phép kiểm readiness sau khi đã đối chiếu snapshot. `schema.sql` giới hạn duyệt media/nút câu ★ trong nhóm đang đọc; trigger bắt đầu vẫn đối chiếu snapshot với kho hiện tại trước, sau đó kiểm quota theo dạng và số lựa chọn/cách trình bày/thứ tự dạng trực tiếp trên snapshot đã xác minh cùng catalog JLPT. Tập đơn vị chọn theo dạng chỉ dựng một lần cho bài đang bắt đầu. Không đổi quota, nội dung snapshot, quy tắc chấm hay timeout. Seeder đồng bộ hai view `bank_ready_groups`, `bank_group_payloads` và trigger `exams_validate_start` vào DB v6 hiện có trong cùng transaction; không đổi user_version hoặc dữ liệu bài cũ. Regression kiểm payload nguyên byte trước/sau, đủ bốn nguồn media, cập nhật DB v6 cũ, từ chối quota/số loại đơn vị sai, lựa chọn JLPT/thứ tự dạng sai và chấp nhận đề hợp lệ, kể cả nhóm chưa chấm độ khó trong quota bất kỳ. Không tự replay thao tác ghi khi chưa rõ kết quả.

Nghiệm thu Electron/TLS với `NIHONQUIZ_TEST_WIDE_BANK=1` đã qua trên kho 9.960 nhóm/13.140 câu: JLPT N1–N5 mỗi đề 50 câu (START_ROOM khoảng 9–10,6 giây trong lượt đo cục bộ), custom 50 câu lọc chủ đề, by_type chọn hai nhóm thành ba câu và tải ảnh/audio đối chiếu kích thước/SHA-256. Đây là số đo từng thao tác trên máy thử, không phải cam kết độ trễ cho tải đồng thời. Bộ SQLite có 21 test, gồm seeder cộng thêm, chạy lại, rollback và cập nhật view/trigger của DB v6 cũ. Server phải dùng `--media-root server/data/media` để đọc đúng file đã seed khi chạy từ gốc repo.

## API đọc lượt và lịch sử cá nhân (T15.1)

`server/src/history/` có repository/service/handler thật cho LIST_MY_EXAMS và GET_HISTORY trên DB v6 hiện có; không có migration, seed lại hoặc sửa dữ liệu người dùng. `history.h` quy định ownership trang/response/EventBatch. Hai hàm free dùng lại implementation trong `models.c`.

- LIST_MY_EXAMS lọc status toàn đề và xếp exam_id DESC. Lượt đã nộp sớm có submitted_at nhưng vẫn status=running nếu phòng chưa đóng.
- GET_HISTORY đọc attempt_history của user có phiên, lọc room/practice và xếp submitted_at DESC, exam_id DESC. Số câu đúng dùng snapshot cũ qua view hiện có, không dùng đáp án ngân hàng mới.
- Phân trang limit mặc định 20, tối đa 100; offset mặc định 0. Chỉ omit mới dùng mặc định. Kết quả có items/limit/offset/has_more, giữ null cho mã phòng practice và timestamp chưa có giá trị.
- Service xác minh phiên/DB và chỉ đọc dữ liệu cá nhân, kể cả với admin. Luồng bình thường không lấy khóa ghi. Đề quá hạn thuộc các lượt của user được hoàn tất bằng helper public `exam_finalize_due_tx` của Quân trước khi đọc trang mới, không giới hạn theo trang/filter hiện tại. Timeout COMMIT riêng; event đã commit vẫn trả cho net khi bước đọc/encode sau đó lỗi. Không tự phát event hoặc điều khiển socket.

Chạy tại gốc repo trong WSL/Linux:

```bash
make -C server
make -C server test-history
make -C server sanitize-history
make -C server test
```

`test-history` có 14 nhóm, dùng DB schema+demo trong RAM hoặc file tạm: quyền giữa user/admin, phiên hết hạn/thu hồi, phân trang/filter/thứ tự/null, nộp sớm, snapshot sau sửa ngân hàng, hoàn tất quá hạn ngoài trang/filter, rollback và event đã commit khi đọc/encode lỗi. Kiểm tra thêm parser JSON envelope → handler → encoder thật, allocation sweep, DB busy/reader cùng writer, giới hạn toàn envelope 1 MiB. `sanitize-history` bật AddressSanitizer/UndefinedBehaviorSanitizer và phát hiện leak. Những test này không sửa DB runtime.

Trong thư mục client, chạy PowerShell:

```powershell
npm run test:history
npm run test:contracts
npm run build
npm run test:history:electron
```

Main/IPC/Preload đã có `listMyExams(input)` và `getHistory(input)`; dùng DTO chung, kiểm sender/payload/auth/generation, không đưa token hoặc lỗi SQL qua Renderer, không tự retry. Có 7 test history; bộ regression network/auth/IPC/connection-settings/rooms/history gồm 134 test. Smoke Electron dùng Preload/IPC/HistoryController thật và transport kiểm thử để kiểm sender lạ, payload lỗi, response cũ và cleanup. Dòng `Invalid IPC sender` trong ca âm là kết quả từ chối được mong đợi. Đây không phải test server qua TCP/TLS.

**Tích hợp router đã hoàn tất theo yêu cầu:** `ACTION_LIST_MY_EXAMS` → `handle_list_my_exams`, `ACTION_GET_HISTORY` → `handle_get_history`. Giữ guard HELLO/phiên, validator T03 và cơ chế xếp response trước event hiện có. Không sửa net/app, timer, ghi/chấm bài, GET_ROOM_RESULTS hoặc schema. `make -C server test-history-network` chạy 4 ca TLS trên DB/cổng/chứng chỉ tạm: guard và payload, phân trang/quyền cá nhân kể cả admin, null practice, nộp sớm/phòng running, snapshot sau sửa kho, timeout/event đúng một lần và trang vượt frame không làm hỏng kết nối. Ca timeout có thể do timer hoặc request đọc hoàn tất; test C riêng xác minh nhánh service giữ EventBatch sau COMMIT khi đọc/encode lỗi, chưa có fault injection tương đương qua TLS.


## Giao diện lịch sử và thống kê cá nhân (phần T15.2)

`/app/history` dùng bố cục từ FE Prototype: bộ lọc chế độ/thời gian, bốn thẻ thống kê, biểu đồ Chart.js theo ngày, thống kê theo chế độ, bảng 8 bài/trang dùng pagination shadcn và dialog kết quả. Source prototype không bị sửa. Giao diện dùng `window.desktop.getHistory`, không dùng mock trong runtime, không đọc DB hoặc token từ Renderer.

HistoryStore tải tuần tự GET_HISTORY với limit=100 đến hết has_more, hiển thị tiến độ tải toàn bộ và chỉ công bố thống kê khi đủ các trang. Nếu nhiều trang, đọc lại trang đầu để phát hiện dữ liệu thay đổi; trùng ID/trang sai hoặc trang đầu đổi thì yêu cầu tải lại, không âm thầm bỏ trùng và báo tổng thiếu. Lỗi ở trang sau không hiển thị thống kê một phần. Tỷ lệ đúng là tổng câu đúng / tổng số câu, chưa quy đổi điểm JLPT; thời gian là chênh lệch bắt đầu–nộp, không suy đoán thời gian tương tác thực tế.

Lọc thời gian theo thời điểm nộp, ngày của biểu đồ theo múi giờ máy người xem. Đổi tài khoản/kết nối hoặc đóng trang hủy nhận kết quả cũ; reconnect và EXAM_CLOSED đọc lại lịch sử. F5 tải lại từ server. Nút Tải lại/Thử lại đọc mới; không phát lại thao tác ghi. Mất kết nối/lỗi/không có kết quả đều có thông báo riêng, không lộ lỗi SQL/đường dẫn. Không lưu kết quả cá nhân vào localStorage.

Chạy app với DB hiện có: build lại server bằng `make -C server`, khởi động lại server bằng lệnh/cấu hình DB đang dùng, trong client chạy `npm install` rồi `npm run dev`, kết nối/đăng nhập và chọn **Lịch sử & thống kê**. Không chạy init_db hoặc seed lại DB đang dùng. Các bài đã nộp của tài khoản hiện tại sẽ xuất hiện; tài khoản chưa nộp bài có trạng thái rỗng.

Kiểm thử thêm:

```bash
# Gốc repo, WSL/Linux; chỉ DB tạm
make -C server test-history-network
make -C server test-network
```

```powershell
# Thư mục client
npm run test:history:ui
npm run build
npm run test:history:ui:electron
```

Có 10 regression cho store/thống kê/miền timestamp: tải hơn 100 bài, lỗi trang sau, đổi tài khoản/máy chủ, response cũ, cleanup, retry, trang bị dịch chuyển và tỷ lệ có trọng số. Test Electron dùng Renderer/Chart.js/Preload/IPC/Main và C TLS thật, tạo 105 kết quả trên DB tạm, kiểm bộ lọc, bảng/phân trang, dialog, F5, viewport 820px, lỗi/thử lại và đổi sang tài khoản rỗng. Ảnh kiểm tra tại `client/out/history-ui-desktop.png`. Test mạng riêng bao phủ LIST_MY_EXAMS; UI lịch sử chỉ gọi GET_HISTORY.

Hai regression timestamp mới dùng validator response hiện có để xác nhận các mốc 0, biên Date, biên+1 và MAX_SAFE_INTEGER vẫn đúng contract. Formatter trả “Không hiển thị được thời điểm” khi không tạo được ngày; không ném RangeError, không cắt/clamp timestamp hoặc bỏ bài khỏi tổng. Series chỉ nhận ngày biểu diễn được, biểu đồ ghi rõ số bài không vẽ; bảng/dialog và thống kê giữ các bài đó. Trường hợp toàn bộ ngày vượt miền vẫn có bảng và tổng đầy đủ.

Regression Electron kiểm mở kết quả từ trang bảng thứ hai rồi đóng bằng Escape và nút X, xác nhận document.activeElement trở về chính button mở. Chỉ khôi phục focus khi button còn gắn trong DOM và đang dùng được, tránh focus phần tử cũ sau khi đổi dữ liệu/trang. Kiểm tra thêm bảng, dialog và Chart.js với một/toàn bộ timestamp cực trị được tiêm ở seam transport; đây là kiểm UI qua IPC/Main, không phải seed timestamp cực trị vào DB TLS. Baseline 105 kết quả vẫn chạy xuyên C TLS thật. Hai bản sửa không đổi server/router, schema hoặc protocol của Quân.

Phần này hoàn tất màn lịch sử/thống kê cá nhân và dialog tóm tắt kết quả. Page kết quả phòng, getRoomResults client và chuyển từ player tới kết quả vẫn thuộc phần T15.2/T14 còn lại; không đánh dấu hoàn tất toàn bộ T15.2.
