# Hướng dẫn chạy demo NihonQuiz từ Tailscale

Mô hình: **máy Việt chạy server C trong WSL và client chủ phòng; máy Quân chạy client thành viên**. Hai máy kết nối qua Tailscale, dùng hai tài khoản NihonQuiz khác nhau.

## 1. Mở Tailscale trên cả hai máy

1. Mở Start → tìm **Tailscale** → mở ứng dụng.
2. Đăng nhập nếu chưa đăng nhập, bật kết nối nếu đang disconnected.
3. Giữ Tailscale kết nối trong suốt buổi demo. Hai máy vẫn cần Internet.

Nếu chưa cài: https://tailscale.com/download/windows

Trên **máy Việt**, mở PowerShell:

```powershell
& "$env:ProgramFiles\Tailscale\tailscale.exe" status
& "$env:ProgramFiles\Tailscale\tailscale.exe" ip -4
```

Ghi lại IP vừa trả về, ví dụ dạng `100.x.y.z`. Đây là IP máy Việt; không lấy IP của máy Quân và không mặc định dùng lại IP trong tài liệu cũ.

Nếu hai người dùng tài khoản Tailscale khác mạng:

1. Việt mở https://login.tailscale.com/admin/machines
2. Tìm máy Windows của Việt → menu dấu ba chấm → **Share** → tạo/sao chép liên kết mời.
3. Gửi riêng liên kết cho Quân; Quân mở, đăng nhập và chấp nhận chia sẻ.
4. Quân vẫn phải mở và kết nối ứng dụng Tailscale trên máy mình.

Nếu hai máy đã cùng tailnet và được phép truy cập nhau thì bỏ qua phần chia sẻ. Nếu đã tùy chỉnh chính sách truy cập, cần cho phép Quân truy cập máy Việt ở TCP 8443.

## 2. Chạy server trên máy Việt

Mở **terminal Ubuntu/WSL**, chạy:

```bash
cd /mnt/c/Users/ADMIN/Desktop/LTM/NihonQuiz
make -C server

./server/build/nihonquiz-server \
  --host 0.0.0.0 --port 8443 \
  --db server/data/nihonquiz.sqlite \
  --media-root server/data/media \
  --tls-cert server/data/tls/server-cert.pem \
  --tls-key server/data/tls/server-key.pem
```

- Giữ terminal này mở; không chạy thêm server thứ hai trên cùng cổng.
- Nếu cần dùng code mới, dừng server cũ bằng `Ctrl+C`, build rồi chạy lại.
- Dùng DB, media và chứng chỉ đang có. Không seed lại trước buổi demo.

Trong **PowerShell máy Việt**, kiểm tra:

```powershell
Test-NetConnection 127.0.0.1 -Port 8443
```

Chỉ chuyển bước khi thấy `TcpTestSucceeded : True`. Nếu False, kiểm tra terminal server và kết nối localhost giữa Windows với WSL trước.

## 3. Mở chuyển tiếp Tailscale trên máy Việt

Trong **PowerShell máy Việt**:

```powershell
& "$env:ProgramFiles\Tailscale\tailscale.exe" serve --bg --tcp=8443 tcp://127.0.0.1:8443
& "$env:ProgramFiles\Tailscale\tailscale.exe" serve status
```

Nếu CLI yêu cầu bật Serve hoặc quyền tương ứng, mở liên kết mà lệnh trả về và làm theo, rồi chạy lại. Nếu báo thiếu quyền trên Windows, mở PowerShell bằng **Run as administrator** và thử lại.

Đây là chuyển tiếp TCP; TLS vẫn do NihonQuiz xử lý. Không dùng HTTP proxy hoặc TLS termination cho giao thức này. Khi localhost forwarding ở bước 2 hoạt động, không cần cấu hình portproxy Windows vào IP WSL. Cấu hình `--bg` được giữ cho đến khi tắt, không cần giữ cửa sổ PowerShell này mở.

Trên **máy Quân**, thay IP mẫu bằng IP Tailscale của Việt:

```powershell
Test-NetConnection 100.x.y.z -Port 8443
```

Kết quả cần có `TcpTestSucceeded : True`. Ping thất bại riêng lẻ chưa đủ kết luận cổng TCP bị lỗi. Bước này mới xác nhận đường TCP; đăng nhập trong app ở bước sau mới kiểm tra tiếp được TLS và giao thức ứng dụng.

## 4. Chuẩn bị source và chứng chỉ cho client

Máy Quân chỉ chạy client Windows; không cần cài WSL, build server hoặc seed database. Cả hai máy dùng cùng nhánh/commit source mà Việt chuẩn bị cho buổi demo.

Cài [Node.js](https://nodejs.org/en/download) từ **22.12.0 trở lên** (kèm npm) và [Git](https://git-scm.com/downloads/win) nếu chưa có source. Mở PowerShell mới sau khi cài và kiểm tra:

```powershell
node --version
npm.cmd --version
git --version
```

Nếu chưa có repo:

```powershell
git clone https://github.com/Dinhvanphamviet/nihonquiz.git
cd nihonquiz
```

Nếu đã có repo, dùng thư mục hiện có. Xác nhận nhánh/commit với Việt trước khi build; bản demo có thể chưa nằm trên `main`.

Việt gửi cho Quân file công khai:

```text
server/data/tls/server-cert.pem
```

Quân đặt file nhận được tại:

```text
<thư mục repo>/client/certs/server-cert.pem
```

Chỉ gửi `server-cert.pem`; giữ `server-key.pem` trên máy server. File chứng chỉ trên máy Quân phải đúng với chứng chỉ server Việt đang chạy.

Nếu Việt gửi gói `nihonquiz-tailscale-demo.zip`, giải nén rồi chép thư mục `certs` vào `client/`. File `client.env` trong gói có thể dùng cho cách chạy dev ở cuối bước 6; kiểm tra lại IP hiện tại trước khi dùng. Không bắt buộc có gói ZIP nếu đã nhận riêng chứng chỉ.

## 5. Build và mở client chủ phòng trên máy Việt

Đóng client cũ trước khi build. Mở **PowerShell máy Việt**:

```powershell
cd C:\Users\ADMIN\Desktop\LTM\NihonQuiz\client
```

Nếu chưa cài dependencies hoặc lockfile đã thay đổi, chạy một lần:

```powershell
npm.cmd ci
```

Sau đó:

```powershell
npm.cmd run build

$env:NIHONQUIZ_HOST = "127.0.0.1"
$env:NIHONQUIZ_PORT = "8443"
$env:NIHONQUIZ_SERVER_NAME = "localhost"
$env:NIHONQUIZ_CA_PATH = "../server/data/tls/server-cert.pem"

npx.cmd electron . --user-data-dir="$env:TEMP\nihonquiz-demo-owner"
```

Trong app, mở **Cài đặt kết nối** nếu cần, nhập host `127.0.0.1`, port `8443`, rồi chọn **Lưu và kết nối**. Địa chỉ từng lưu trong giao diện được ưu tiên hơn biến môi trường.

Đăng nhập tài khoản NihonQuiz của Việt. Giữ cửa sổ client và terminal chạy client mở.

## 6. Build và mở client thành viên trên máy Quân

Mở **PowerShell máy Quân**, chuyển đến thư mục `client` trong repo của Quân. Đường dẫn dưới đây chỉ là ví dụ, cần sửa nếu repo nằm nơi khác:

```powershell
cd C:\duong-dan-repo\NihonQuiz\client
```

Nếu chưa cài dependencies hoặc lockfile đã thay đổi:

```powershell
npm.cmd ci
```

Build và chạy, thay `100.x.y.z` bằng IP Tailscale thực tế của Việt:

```powershell
npm.cmd run build

$env:NIHONQUIZ_HOST = "100.x.y.z"
$env:NIHONQUIZ_PORT = "8443"
$env:NIHONQUIZ_SERVER_NAME = "localhost"
$env:NIHONQUIZ_CA_PATH = "./certs/server-cert.pem"

npx.cmd electron . --user-data-dir="$env:TEMP\nihonquiz-demo-member"
```

`HOST` là địa chỉ TCP của máy Việt. `SERVER_NAME=localhost` là tên xác minh theo chứng chỉ hiện dùng, không có nghĩa server chạy trên máy Quân. Nếu dùng chứng chỉ khác, tên xác minh phải khớp chứng chỉ đó.

Trong app, mở **Cài đặt kết nối**, nhập IP Tailscale của Việt và port `8443`, chọn **Lưu và kết nối**. Sau đó Quân đăng nhập tài khoản NihonQuiz riêng.

Các biến `$env:...` chỉ áp dụng cho PowerShell hiện tại và app mở từ đó. Khi mở terminal mới, cần đặt lại trước khi chạy client. Nếu đổi chứng chỉ hoặc tên TLS, thoát và mở lại client.

### Tùy chọn: chạy client thành viên bằng chế độ dev

Thay cho bước build/mở Electron ở trên, có thể tạo `client/.env` như sau, thay IP mẫu bằng IP Tailscale hiện tại của Việt:

```dotenv
NIHONQUIZ_HOST=100.x.y.z
NIHONQUIZ_PORT=8443
NIHONQUIZ_SERVER_NAME=localhost
NIHONQUIZ_CA_PATH=./certs/server-cert.pem
```

Nếu nhận `client.env` trong gói ZIP, chép vào `client/` và đổi tên thành `.env`, tránh tên `.env.txt`. Sao lưu `.env` hiện có trước khi cập nhật.

Từ thư mục `client`, mở PowerShell mới để tránh các biến môi trường của cách chạy trước ghi đè `.env`, rồi chạy:

```powershell
npm.cmd ci
npm.cmd run dev
```

Giữ terminal mở. Các lệnh dùng `npm.cmd` để tránh lỗi PowerShell chặn `npm.ps1`, không cần đổi chính sách thực thi. Sau khi sửa `.env` hoặc chứng chỉ, thoát client rồi chạy lại. Nếu app đã lưu địa chỉ cũ, cập nhật trong **Cài đặt kết nối** như hướng dẫn phía trên.

## 7. Kết thúc demo

1. Đóng hai client.
2. Dừng server bằng `Ctrl+C` trong terminal WSL.
3. Trên PowerShell máy Việt, tắt riêng chuyển tiếp cổng demo:

```powershell
& "$env:ProgramFiles\Tailscale\tailscale.exe" serve --tcp=8443 off
& "$env:ProgramFiles\Tailscale\tailscale.exe" serve status
```

Có thể thu hồi chia sẻ máy trong trang Machines khi không còn cần. Không xóa DB hoặc thư mục hồ sơ client nếu muốn giữ tài khoản, phiên và lịch sử demo.

## Tài liệu tham khảo

- [Tailscale Serve: chuyển tiếp TCP và chạy nền](https://tailscale.com/docs/reference/tailscale-cli/serve)
- [Tailscale: chia sẻ máy với người dùng khác](https://tailscale.com/docs/features/sharing)
