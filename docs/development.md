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

Server C gọi `database_open()` để mở file, bật khóa ngoại và kiểm tra schema v6. Khi thành công hiện `NihonQuiz database ready`, rồi thoát; vòng TCP được làm ở T04.

Muốn dùng file DB khác, truyền đường dẫn trực tiếp từ gốc repo:

```bash
./server/build/nihonquiz-server server/data/demo.sqlite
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
