# Hướng dẫn chạy NihonQuiz trên máy giảng viên

Bản nộp có sẵn mã nguồn và tập lệnh tạo dữ liệu mẫu. Hướng dẫn này chạy **server C trong Ubuntu WSL2** và **client Electron trên Windows**, trên cùng máy. Có thể kiểm tra các chức năng mà không cần máy của nhóm, Tailscale hoặc tài khoản có sẵn.

## 1. Giải nén và chuẩn bị

Giải nén ZIP vào một thư mục có quyền ghi. Ví dụ bên dưới giả sử sau khi giải nén có thư mục `C:\LTM\NihonQuiz`, chứa trực tiếp `server` và `client`. Nếu chọn nơi khác, thay đường dẫn ở cả hai terminal.

- **Ubuntu WSL2** dùng để biên dịch và chạy server. Nếu máy chưa có WSL, chạy `wsl --install -d Ubuntu` trong PowerShell có quyền quản trị, khởi động lại nếu Windows yêu cầu rồi mở Ubuntu để hoàn thành khởi tạo.
- **Node.js 22.12 trở lên và npm** cần cài trên Windows. Kiểm tra bằng `node --version` và `npm.cmd --version` trong PowerShell.
- Lần đầu cài thư viện hệ thống và chạy `npm ci` cần Internet.

## 2. Biên dịch server, tạo kho câu hỏi và chứng chỉ

Mở **Ubuntu** và chạy các lệnh sau. Với ổ D, đường dẫn WSL bắt đầu bằng `/mnt/d/` thay cho `/mnt/c/`.

```bash
cd /mnt/c/LTM/NihonQuiz
sudo apt update
sudo apt install -y build-essential pkg-config python3 sqlite3 \
  libsqlite3-dev libjansson-dev libssl-dev libsodium-dev openssl

make -C server
mkdir -p server/data/submission/media server/data/submission/tls

if [ ! -f server/data/submission/nihonquiz.sqlite ]; then
  python3 server/sql/init_db.py server/data/submission/nihonquiz.sqlite
fi

python3 -B server/sql/seed_mock_bank.py server/data/submission/nihonquiz.sqlite \
  --media-root server/data/submission/media

if [ ! -s server/data/submission/tls/server-cert.pem ] || \
   [ ! -s server/data/submission/tls/server-key.pem ]; then
  openssl req -x509 -newkey rsa:2048 -nodes -days 365 \
    -subj /CN=localhost -addext 'subjectAltName=DNS:localhost' \
    -keyout server/data/submission/tls/server-key.pem \
    -out server/data/submission/tls/server-cert.pem
fi
```

Script seed tạo câu hỏi và media mẫu trong `server/data/submission`. Nếu đã chạy thử trước đó, có thể dùng lại DB, media và cặp chứng chỉ. Dữ liệu đăng ký và bài làm được lưu trong DB ở thư mục này.

## 3. Mở server

Vẫn trong **Ubuntu**, chạy lệnh dưới đây và để terminal mở. Có thể dừng server bằng **Ctrl+C**.

```bash
./server/build/nihonquiz-server \
  --host 127.0.0.1 --port 18443 \
  --db server/data/submission/nihonquiz.sqlite \
  --media-root server/data/submission/media \
  --tls-cert server/data/submission/tls/server-cert.pem \
  --tls-key server/data/submission/tls/server-key.pem
```

Dòng log `server_listening` xác nhận server đã mở cổng. Khi client kết nối, có thể quan sát `HELLO` và `PING` với kết quả `OK` ở terminal này.

## 4. Mở client Electron

Mở **PowerShell trên Windows**. Khối lệnh dưới đây tạo `client/.env` cho bản giải nén mới. Nếu thư mục đã có `.env` riêng cần giữ, hãy sao lưu tệp đó trước.

```powershell
Set-Location 'C:\LTM\NihonQuiz\client'

@'
NIHONQUIZ_HOST=127.0.0.1
NIHONQUIZ_PORT=18443
NIHONQUIZ_SERVER_NAME=localhost
NIHONQUIZ_CA_PATH=../server/data/submission/tls/server-cert.pem
'@ | Set-Content -Encoding ascii .env

npm.cmd ci
npm.cmd run dev
```

Trong cửa sổ NihonQuiz, mở **Cài đặt máy chủ** bằng biểu tượng bánh răng. Nhập địa chỉ `127.0.0.1`, cổng `18443` rồi bấm **Lưu và kết nối**. Nếu Electron từng dùng máy chủ khác, thao tác này cập nhật lại địa chỉ đã lưu. `localhost` trong `.env` là tên được xác minh trên chứng chỉ, còn `127.0.0.1` là địa chỉ kết nối.

## 5. Kiểm tra chức năng

1. Chọn **Đăng ký** để tạo tài khoản thử, rồi đăng nhập. Mật khẩu nên có ít nhất 9 ký tự, gồm chữ số và ký hiệu ASCII.
2. Để thử nhanh, mở **Luyện tập**. Chọn đề tùy chỉnh **theo độ khó**, cấp **N5**, chủ đề **Từ vựng** và đặt **1 câu ở độ khó 1**, các độ khó khác bằng 0. Làm bài, đổi lựa chọn, nộp rồi mở **Lịch sử & thống kê**.
3. Để thử thi phòng, dùng cùng cấu hình trong **Tạo phòng thi**. Tài khoản chủ phòng bắt đầu bài thi. Có thể dùng một client trên máy khác nếu muốn thử hai tài khoản đồng thời. Xem mục [chạy server và client ở hai máy](docs/server-deployment.md#4-chạy-server-và-client-ở-hai-máy) để cấu hình LAN.
4. Có thể kiểm tra kết nối bằng mã của Electron khi server đang chạy. Từ thư mục `client`, mở PowerShell khác và chạy `npm.cmd run test:network:electron`. Khi thành công, test in kết quả xác minh TLS, HELLO và PING.

## Nếu gặp lỗi

| Hiện tượng | Cách kiểm tra |
| --- | --- |
| `Cannot bind server listen socket` | Cổng đã có tiến trình khác sử dụng. Chọn cổng khác và đổi đồng thời trong lệnh chạy server, `.env` và cửa sổ Cài đặt máy chủ. |
| Client báo chưa thể kết nối | Kiểm tra terminal Ubuntu có `server_listening`. Trong PowerShell, chạy `Test-NetConnection 127.0.0.1 -Port 18443`. Nếu TCP thành công, kiểm tra đường dẫn chứng chỉ trong `client/.env` và bấm lại **Lưu và kết nối**. |
| Client báo không thể xác minh máy chủ | Kiểm tra client dùng `server-cert.pem` cùng cặp chứng chỉ với server và `NIHONQUIZ_SERVER_NAME=localhost`. |
| Kho câu hỏi báo chưa đủ | Kiểm tra server đang mở đúng DB đã seed và dùng đúng thư mục media. Thử lại cấu hình mẫu ở mục 5 trước khi tăng số câu. |
