# NihonQuiz

Ứng dụng thi trắc nghiệm tiếng Nhật trực tuyến theo mô hình Client–Server, được thực hiện trong môn **Thực hành lập trình mạng**.

## Chức năng chính

- Đăng ký, đăng nhập và quản lý tài khoản.
- Tạo phòng thi, xem danh sách phòng và tham gia phòng chờ.
- Bắt đầu và kết thúc bài thi theo quyền chủ phòng.
- Làm bài, thay đổi đáp án và nộp bài trước khi hết giờ.
- Tự động kết thúc và chấm bài khi hết thời gian.
- Luyện tập cá nhân theo số câu hỏi và thời gian được thiết lập.
- Chọn câu hỏi theo chủ đề và độ khó.
- Xem kết quả, lịch sử làm bài và biểu đồ thống kê.

## Công nghệ

| Thành phần | Công nghệ |
| --- | --- |
| Server | C, TCP socket không chặn, `select()` |
| Client desktop | Electron, TypeScript, Vite |
| Giao diện | React, Tailwind CSS, shadcn/ui |
| Biểu đồ | Chart.js |
| Cơ sở dữ liệu | SQLite |
| Giao tiếp | TCP, thông điệp JSON có tiền tố độ dài |

Server sử dụng `select()` trên một luồng để xử lý đồng thời nhiều kết nối. Phía client, Electron Main quản lý kết nối TCP bằng Node.js và trao đổi với giao diện thông qua Preload và IPC.

## Cấu trúc dự án

```text
nihonquiz/
├── client/             # Ứng dụng Electron và giao diện
│   └── src/
│       ├── main/       # Kết nối TCP, codec và IPC
│       ├── preload/    # Cầu nối giữa Main và giao diện
│       ├── renderer/   # Giao diện React chia theo chức năng
│       └── shared/     # Kiểu dữ liệu dùng chung
├── server/             # Server C
│   ├── include/        # Khai báo API giữa các module
│   ├── src/            # Mã nguồn xử lý mạng và nghiệp vụ
│   └── sql/            # Schema và dữ liệu mẫu
├── docs/               # Tài liệu thiết kế, phân công và báo cáo
└── tools/
    └── load-test/      # Công cụ kiểm thử nhiều client đồng thời
```

## Cài đặt và chạy

### Yêu cầu môi trường

Hướng dẫn cài thư viện và build/chạy trên Windows + WSL nằm tại [môi trường phát triển](docs/development.md).

- Server (Ubuntu WSL2): GCC, GNU Make, pkg-config, Python 3; SQLite >= 3.38, Jansson >= 2.14, OpenSSL >= 3.0 và libsodium >= 1.0.18.
- Client: Node.js 22.12 trở lên (khuyến nghị bản LTS) và npm.
- Khi chạy trên nhiều máy, các máy cần cùng mạng LAN và kết nối được đến máy server.

### Lấy mã nguồn

```sh
git clone https://github.com/Dinhvanphamviet/nihonquiz.git
cd nihonquiz
```

### Chạy server

Từ thư mục gốc, tạo database và chạy kiểm tra khởi động server.

```sh
python3 server/sql/init_db.py
make -C server
# Cấu hình cặp TLS rồi mở listener theo hướng dẫn bên dưới.
```

Server mở database SQLite và kiểm tra phiên bản schema khi khởi động. Cần truyền đủ `--tls-cert` và `--tls-key` để mở cổng phục vụ client; không có TLS thì chương trình chỉ kiểm DB rồi thoát. Hướng dẫn đầy đủ từ checkout mới, cấu hình TLS, chạy hai máy và test ở [cài đặt server](docs/server-deployment.md). [Hướng dẫn cài đặt database và chạy thử](server/sql/README.md) · [Kết quả nghiệm thu T16 cùng máy](docs/t16-local-acceptance.md)

### Chạy client desktop

Mở terminal thứ hai tại thư mục gốc của repo và chạy:

```sh
cd client
npm install
npm run dev
```

`npm run dev` mở cửa sổ desktop Electron và chạy giao diện React qua Vite. Dùng `npm run build` để kiểm tra TypeScript và build client; `npm start` để mở bản đã build. Các lệnh này chạy trong thư mục `client/`. Build tạo mã chạy trong `client/out/`, không tạo bộ cài đặt.

### Kết nối qua mạng LAN

Khi triển khai kết nối TCP, chạy server trước, sau đó mở client trên các máy trong lớp. Cấu hình client dùng IP LAN và cổng của máy server; nếu chạy cùng máy có thể dùng `127.0.0.1`. Cho phép cổng TCP của server qua firewall và bảo đảm Wi-Fi cho phép các thiết bị liên lạc với nhau.

## Tài liệu

- [Phân công nhiệm vụ](docs/PhanCongNhiemVu.md)
- [Sơ đồ tính năng và thứ tự đọc code](docs/diagrams/README.md)
- [Đặc tả giao thức Client–Server](docs/protocol.md)
- [Thiết kế cơ sở dữ liệu](docs/database.md)
- [Cấu trúc server](server/README.md)
- [Cấu trúc client](client/README.md)

## Thành viên

| Họ và tên | MSSV |
| --- | --- |
| Nguyễn Minh Quân | 20235815 |
| Đinh Văn Phạm Việt | 20235870 |

