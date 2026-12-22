# Cài server NihonQuiz từ checkout mới

Phạm vi hướng dẫn là server của Quân. Máy client dùng Main/Preload và giao diện do Việt phụ trách. Không khởi tạo đè DB đang dùng.

## 1. Chuẩn bị và lấy source

Trên Ubuntu/WSL, cài thư viện rồi clone repo vào thư mục mới:

```sh
sudo apt update
sudo apt install build-essential pkg-config python3 libsqlite3-dev libjansson-dev libssl-dev libsodium-dev openssl git
git clone https://github.com/Dinhvanphamviet/nihonquiz.git
cd nihonquiz
make -C server check-deps
```

Makefile kiểm phiên bản thư viện. Nếu dependency không đạt, dùng môi trường Ubuntu/WSL phù hợp theo [development.md](development.md). Thư viện là dependency hệ thống, không nằm trong checkout.

## 2. Tạo DB và build

```sh
python3 server/sql/init_db.py
make -j4 -C server CFLAGS='-std=c11 -Wall -Wextra -Werror -g'
```

DB mặc định là `server/data/nihonquiz.sqlite`, schema v7. Script từ chối ghi đè file có sẵn. DB mới có danh mục chủ đề, chưa có tài khoản hoặc ngân hàng câu hỏi. Dùng đăng ký từ client để tạo tài khoản; không dùng tài khoản demo để đăng nhập.

Nếu chỉ muốn dữ liệu thử, tạo một DB khác bằng `python3 server/sql/init_db.py server/data/demo.sqlite --demo` và truyền đúng `--db`. Media mẫu dùng `--media-root server/sql`. Hướng dẫn seed kho và media nằm ở [server/sql/README.md](../server/sql/README.md). Giữ đúng gốc media tương ứng DB; đổi media-root không tự di chuyển file.

Nếu đang có database v6, dùng hướng dẫn nâng cấp trong [server/sql/README.md](../server/sql/README.md#nâng-cấp-database-đang-dùng) để tạo bản sao v7 rồi truyền đường dẫn mới qua tham số --db.

## 3. TLS và chạy trên cùng máy

Ví dụ chứng chỉ tự ký cho môi trường phát triển, client phải tin đúng chứng chỉ này:

```sh
mkdir -p server/data/tls
openssl req -x509 -newkey rsa:2048 -nodes -days 365 \
  -subj /CN=localhost -addext 'subjectAltName=DNS:localhost' \
  -keyout server/data/tls/server-key.pem -out server/data/tls/server-cert.pem
chmod 600 server/data/tls/server-key.pem
./server/build/nihonquiz-server --host 127.0.0.1 --port 8443 \
  --db server/data/nihonquiz.sqlite --media-root server/sql \
  --tls-cert server/data/tls/server-cert.pem --tls-key server/data/tls/server-key.pem \
  --log server/data/server.log --max-clients 50
```

Chỉ tạo cặp chứng chỉ mới khi chưa có cặp đang sử dụng; client phải cập nhật chứng chỉ tin cậy nếu thay cặp. Dừng bằng Ctrl+C. Log có server_ready/server_listening/server_stopped. Nếu bỏ cả hai tham số TLS, chương trình chỉ kiểm DB rồi thoát, không mở listener.

## 4. Chạy server và client ở hai máy

1. Máy server chạy lệnh trên nhưng đổi `--host 0.0.0.0`. Chỉ mở cổng 8443 cho mạng lớp/LAN phù hợp. Máy client dùng IP LAN của máy server.
2. Chuyển **server-cert.pem** sang client; giữ **server-key.pem** trên server. Với chứng chỉ ví dụ, đặt `NIHONQUIZ_SERVER_NAME=localhost` để kiểm đúng SAN, dù địa chỉ TCP là IP LAN. Một triển khai dùng hostname riêng cần chứng chỉ có SAN khớp hostname đó.
3. Trong thư mục `client`, tạo `.env` theo `.env.example`. Ví dụ Windows dùng đường dẫn certificate công khai đã nhận:

```dotenv
NIHONQUIZ_HOST=192.168.1.10
NIHONQUIZ_PORT=8443
NIHONQUIZ_SERVER_NAME=localhost
NIHONQUIZ_CA_PATH=./certs/server-cert.pem
```

4. Client chạy `npm ci`, `npm run dev`, mở Cài đặt và chọn Lưu và kết nối. Electron Main xác minh TLS/HELLO; không tắt kiểm chứng chỉ để sửa lỗi kết nối. Các lệnh client này do Việt nghiệm thu.
5. Xác nhận đăng ký/đăng nhập, tạo/vào phòng, rồi thử ngắt/kết nối lại. Đối chiếu log server bằng connection_id/request_id, không thu thập mật khẩu hoặc token.

### Server chạy trong WSL2 NAT

Máy khác không tự truy cập được listener chỉ nằm trong WSL NAT qua IP LAN Windows. Có thể chạy server trên Linux truy cập trực tiếp từ LAN, hoặc chuyển tiếp cổng Windows vào WSL. Ví dụ dành cho PowerShell **Administrator**, thay hai IP bằng giá trị thực, không chạy nguyên placeholder:

```powershell
wsl -d Ubuntu -- hostname -I
# WSL_IP là IPv4 của Ubuntu, SERVER_LAN_IP là IPv4 của Windows trên LAN.
netsh interface portproxy add v4tov4 listenaddress=SERVER_LAN_IP listenport=8443 connectaddress=WSL_IP connectport=8443
New-NetFirewallRule -DisplayName 'NihonQuiz TLS LAN' -Direction Inbound -Protocol TCP -LocalPort 8443 -Action Allow -Profile Private -RemoteAddress LocalSubnet
```

Trong Ubuntu vẫn bind `0.0.0.0`. Kiểm IP WSL sau khi restart WSL; cập nhật portproxy nếu IP đổi. Gỡ cấu hình thử nghiệm khi không dùng:

```powershell
netsh interface portproxy delete v4tov4 listenaddress=SERVER_LAN_IP listenport=8443
Remove-NetFirewallRule -DisplayName 'NihonQuiz TLS LAN'
```

Không thay firewall/portproxy tự động trong test. Kiểm LAN hai máy cần hai môi trường thực; các bài test tự động dưới đây dùng nhiều process/client trên loopback, không chứng minh cấu hình router/firewall lớp học.

## 5. Kiểm thử phần server

Từ gốc checkout, trên Linux/WSL:

```sh
make -j4 -C server test
python3 -B -m unittest discover -s server/sql -p 'test_*.py'
make -C server test-network test-server-acceptance test-history-network test-practice-network test-bank-admin-network
make -C server test-business-load
```

Các test tạo DB, chứng chỉ, file media và socket riêng trong thư mục tạm; không dùng DB local. Một số ca điều khiển process qua `/proc` nên cần Linux/WSL và quyền đọc syscall process con. Không chạy công cụ tải đồng thời khi muốn so sánh số đo giữa hai phiên bản.

Build server có sanitizer ở thư mục riêng, không đè bản build thường:

```sh
make -j4 -C server BUILD_DIR=build/asan \
  CFLAGS='-std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' \
  LDFLAGS='-fsanitize=address,undefined -no-pie'
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 \
  python3 -B server/tests/network_test.py --server server/build/asan/nihonquiz-server
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 \
  python3 -B server/tests/server_acceptance_test.py --server server/build/asan/nihonquiz-server
```

[Đối chiếu nghiệm thu phần server](server-v1-acceptance.md) ghi rõ bằng chứng đã kiểm tra và phần còn cần Việt/máy LAN thứ hai.
