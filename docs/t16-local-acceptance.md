# Nghiệm thu T16 trên một máy

Bản kiểm tra xuất phát từ main tại `e368358` (PR #44). Server C chạy trên Ubuntu/WSL, hai tiến trình Electron chạy trên Windows và kết nối qua TLS tại `127.0.0.1`. Mỗi tiến trình dùng một tài khoản và thư mục hồ sơ riêng. Ca tự động dùng DB v6, dữ liệu mẫu và chứng chỉ tạo riêng cho test.

## Kết quả

| Hạng mục | Bằng chứng |
| --- | --- |
| Cài đặt từ checkout sạch | `npm ci`, build và kiểm tra contract thành công với Node 24.19.0, npm 11.17.0 và Electron 45.4.1. Lockfile đã bổ sung hai dependency gián tiếp `@emnapi/core` và `@emnapi/runtime` mà `npm ci` yêu cầu. |
| Client và IPC | 229 ca Node đạt. Bổ sung cho ca chạy giao diện thật bằng fixture về IPC chỉ expose dữ liệu công khai, từ chối sender lạ, token lưu mã hóa, hủy listener và bỏ response từ phiên cũ. |
| Server và DB | Build, 13 bộ C, 29 ca SQL và 48 ca TLS (network, server acceptance, history, practice và bank admin) đạt trên checkout sạch. Ma trận phân quyền, log, tải 50 client và kết quả sanitizer đã đo trước đó ở [nghiệm thu server](server-v1-acceptance.md). |
| Hai Electron thật | A tạo phòng 60 giây, B vào bằng mã và cả hai nhận cùng đề. Chỉ socket của B bị ngắt qua proxy TCP cục bộ. B tự nối lại, thấy đáp án đã lưu và trả lời tiếp được. A nộp sớm với 1/2, B hết giờ với 0/2. Cả hai thấy đủ hai kết quả phòng và đúng lý do chốt trong lịch sử. |
| Tài nguyên khi đổi câu và rời bài | Ảnh và âm thanh tải qua TLS hiển thị đúng. Electron thu hồi ObjectURL thứ nhất khi đổi nhóm, rồi thu hồi ObjectURL còn lại và dừng đồng hồ khi rời bài. |

Ca 25.000 lựa chọn chạy ở bộ C answer-reader, với 250 trang. Suite TLS kiểm revision và phân trang mạng. Ca Electron khôi phục lựa chọn trên một đề ngắn. Phần tải 50 kết nối và sanitizer sử dụng kết quả đã ghi của các lần nghiệm thu server trước.

## Chạy lại từ bản checkout mới

1. Theo [hướng dẫn triển khai server](server-deployment.md), tạo DB v6 từ schema, nạp demo, rồi chạy server C với chứng chỉ TLS và media root đúng. Với một máy, dùng host `127.0.0.1` và cổng server đã cấu hình.
2. Trong thư mục client, chạy `npm ci` và `npm run build`. Mở hai tiến trình Electron với thư mục hồ sơ riêng và cùng địa chỉ server, tên TLS và CA. Sau khi cấu hình theo hướng dẫn TLS, mở hai cửa sổ PowerShell trong thư mục client và chạy lần lượt hai lệnh bên dưới. Đăng ký hai tài khoản khác nhau. Các tên hồ sơ là ví dụ và có thể thay bằng tên thư mục tạm mới.

   ```powershell
   .\node_modules\.bin\electron.cmd . "--user-data-dir=$env:TEMP\nihonquiz-t16-a"
   .\node_modules\.bin\electron.cmd . "--user-data-dir=$env:TEMP\nihonquiz-t16-b"
   ```

3. A tạo phòng N5 mức 1 với hai câu và thời lượng một phút. B vào bằng mã. A bắt đầu phòng. Chọn và lưu một đáp án ở mỗi client.
4. Ngắt riêng kết nối của B và nối lại. Xác nhận B trở lại đúng bài và lựa chọn cũ vẫn được đánh dấu trước khi tiếp tục trả lời. Cho A nộp, chờ B hết giờ, rồi kiểm tra cả kết quả phòng và lịch sử của từng tài khoản.
5. Chạy lại những suite dùng để đối chiếu mục 12 theo [hướng dẫn kiểm thử server](server-deployment.md#5-kiểm-thử-phần-server) và [lệnh test client](../client/README.md).

Ca một máy đã hoàn tất. Nghiệm thu triển khai qua hai máy vật lý trên LAN vẫn mở vì cần xác nhận kết nối qua IP LAN, xác minh CA/SAN và firewall hoặc chuyển tiếp WSL trong môi trường triển khai.
