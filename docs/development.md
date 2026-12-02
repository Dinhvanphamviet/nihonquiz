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

Server khởi tạo cấu hình, logger và kết nối DB v6. Khi kiểm tra khởi động thành công, chương trình hiện `NihonQuiz database ready` rồi thoát. [Cấu hình server và cách đọc log](../server/README.md#cấu-hình-server-t02)

Muốn dùng file DB khác, truyền đường dẫn trực tiếp từ gốc repo:

```bash
./server/build/nihonquiz-server --db server/data/demo.sqlite
```

Kiểm tra DB khi cần:

```bash
python3 -B -m unittest discover -s server/sql -v
```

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
