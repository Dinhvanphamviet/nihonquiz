# Server C

Server C sử dụng TCP socket không chặn và `select()` để xử lý đồng thời nhiều kết nối.

| Đường dẫn | Trách nhiệm | Phụ trách |
| --- | --- | --- |
| `src/main.c` | Khởi tạo, chạy và dừng server | Quân |
| `src/net/` | Socket, vòng select, kết nối, hàng đợi gửi | Quân |
| `src/protocol/` | Codec TCP có tiền tố độ dài | Việt |
| `src/router.c` | Phân phối request | Quân phối hợp Việt |
| `src/auth/` | Tài khoản, phiên, kiểm tra quyền | Việt |
| `src/questions/` | Ngân hàng câu hỏi và chọn đề | Việt |
| `src/rooms/` | Quản lý phòng và vòng đời phòng | Quân |
| `src/exam/` | Đáp án, hạn nộp, hoàn tất và chấm bài dùng chung | Quân |
| `src/practice/` | Luyện tập, gọi lại module exam | Việt |
| `src/history/` | Lưu và truy vấn lịch sử | Việt |
| `src/database/` | Kết nối SQLite, khởi tạo database và tiện ích dùng chung | Hai người phối hợp |
| `src/logger/` | Bộ log dùng chung | Quân |
| `include/` | Khai báo API giữa các module | Theo module |
| `sql/` | Schema và dữ liệu mẫu | Hai người phối hợp |

Không thực hiện thao tác chờ kéo dài trong vòng I/O. Chế độ thi phòng và luyện tập cùng sử dụng module `exam/`.

## Quy tắc tổ chức mã nguồn

- `net/` xử lý truyền nhận và chuyển thông điệp đến router để gọi các hàm nghiệp vụ.
- `exam/` dùng chung cho thi phòng và luyện tập, tránh viết trùng phần chấm bài.
- Mỗi module có header riêng trong `include/`, chẳng hạn `rooms.h`, `exam.h`, `auth.h`; tránh dồn mọi khai báo vào một file.

## Phân chia trách nhiệm trong module

Các module được chia theo chức năng như `auth/`, `rooms/`, `questions/`. Bên trong mỗi module, tách phần giao tiếp, nghiệp vụ và truy vấn dữ liệu khi cần:

| Thành phần | Trách nhiệm |
| --- | --- |
| `*_handler.c` | Đọc và kiểm tra kiểu tham số request, gọi service, chuyển kết quả thành response |
| `*_service.c` | Xử lý nghiệp vụ, kiểm tra phiên/quyền và điều kiện thực hiện; gọi repository khi cần lưu hoặc lấy dữ liệu |
| `*_repository.c` | Thực hiện truy vấn SQLite bằng tham số, đọc kết quả và trả dữ liệu hoặc lỗi cho service |

Ví dụ tổ chức module tài khoản:

```text
src/auth/
├── auth_handler.c       # Nhận yêu cầu đăng ký, đăng nhập, đăng xuất
├── auth_service.c       # Xử lý nghiệp vụ tài khoản
├── auth_repository.c    # Truy vấn dữ liệu tài khoản
└── session.c            # Quản lý phiên gắn với kết nối TCP
```

Các header tương ứng đặt trong `include/`. Đây là quy ước khi triển khai; module nhỏ có thể bắt đầu với ít file và tách thêm khi cần.

Luồng xử lý thông thường:

```text
net → protocol → router → handler → service → repository → SQLite
```

Kết quả được trả ngược về handler để tạo response, sau đó đi qua protocol và hàng đợi gửi của net. Thao tác chỉ dùng trạng thái trong bộ nhớ không cần đi qua repository.

- Router chỉ chọn handler theo loại request; không chứa nghiệp vụ hoặc câu SQL.
- Handler không truy vấn SQLite trực tiếp; service không trực tiếp đọc/ghi socket hay phụ thuộc vào JSON.
- Repository trả dữ liệu hoặc mã lỗi, không tự gửi response và không quyết định quyền truy cập.
- `database/` cung cấp kết nối, khởi tạo và tiện ích SQLite dùng chung; truy vấn theo chức năng đặt trong repository của module đó.
- Module luyện tập gọi lại service làm bài trong `exam/`, không viết lại phần cập nhật đáp án và chấm điểm.

## Build và chạy

Cài dependency trong Ubuntu/WSL theo [hướng dẫn môi trường T00](../docs/development.md). Makefile kiểm tra và link SQLite, Jansson, OpenSSL và libsodium bằng pkg-config. Chạy từ thư mục gốc repo.

```sh
python3 server/sql/init_db.py
make -C server
make -C server run
```

`make -C server clean` xóa thư mục `build/`. Khi thêm module C, bổ sung đường dẫn vào `SOURCES` trong `Makefile`. Make theo dõi các file header tự động.

## Cấu hình server

Chạy `./server/build/nihonquiz-server --help` từ gốc repo để xem các tham số. Có thể truyền đường dẫn DB ở vị trí đầu tiên thay cho `--db`. Đường dẫn tương đối được tính từ thư mục làm việc. `make -C server run` chạy từ `server/`.

| Tham số | Mặc định |
| --- | --- |
| `--host HOST` | `127.0.0.1` |
| `--port PORT` | `8443`, chấp nhận 1–65535 |
| `--db PATH` | `data/nihonquiz.sqlite` |
| `--log PATH` | Ghi vào stderr. File chỉ định được mở ở chế độ ghi nối tiếp. |
| `--media-root PATH` | `sql` |
| `--tls-cert PATH --tls-key PATH` | Bỏ cả hai để kiểm tra DB rồi thoát. Truyền đủ cặp để mở cổng TLS. |
| `--max-clients COUNT` | `50`, chấp nhận 1–50 |

Ví dụ cấu hình và kiểm tra khởi động từ gốc repo sau khi build.

```sh
./server/build/nihonquiz-server --db server/data/nihonquiz.sqlite \
  --port 8443 --media-root server/sql --log server/data/server.log
```

Server ghi `server_ready` khi khởi động, `server_listening` khi bắt đầu nhận kết nối TLS và `server_stopped` khi đóng tài nguyên. Lỗi mở DB ghi `database_open_failed`. Mỗi bản ghi là một dòng JSON, dùng Unix timestamp UTC theo giây và chứa mức log, nhóm sự kiện, thông báo, cùng request ID, action và các ID liên quan nếu có. Kết quả request ghi mã `OK` hoặc mã lỗi ổn định. Module gọi logger chỉ truyền metadata đã xác thực và thông báo do server định nghĩa. T04 ghi kết quả HELLO/PING và lý do đóng kết nối. Các module nghiệp vụ sẽ dùng cùng logger khi được tích hợp.

## Chạy T04 qua TLS trên máy phát triển

Chạy từ gốc repo trong Ubuntu/WSL. Dùng DB v6 đã tạo hoặc đã nâng cấp và cặp chứng chỉ/khóa TLS. Ví dụ dưới đây tạo chứng chỉ tự ký riêng cho loopback trong thư mục tạm. Chỉ những client được cấu hình tin chứng chỉ này và kết nối tới tên `localhost` mới xác minh được server.

```sh
tls_dir=$(mktemp -d)
openssl req -x509 -newkey rsa:2048 -nodes -days 1 \
  -subj /CN=localhost -addext 'subjectAltName=DNS:localhost' \
  -keyout "$tls_dir/server-key.pem" -out "$tls_dir/server-cert.pem"

./server/build/nihonquiz-server --host 127.0.0.1 --port 8443 \
  --db server/data/nihonquiz.sqlite \
  --tls-cert "$tls_dir/server-cert.pem" --tls-key "$tls_dir/server-key.pem"
```

Dừng server bằng Ctrl+C. Để thử đầy đủ mà không phải chuẩn bị DB/chứng chỉ thủ công, chạy `make -C server test-network`. Bộ test khởi động server bằng DB tạm và xác minh TLS rồi gửi HELLO/PING theo đúng định dạng frame. Các client thử nghiệm chỉ kết nối qua loopback.

T04 nhận nhiều kết nối đồng thời, giữ riêng decoder và hàng đợi gửi của mỗi client. Một frame dở có tối đa 15 giây kể từ byte đầu tiên. Kết nối không có frame hoàn chỉnh trong 60 giây sẽ bị đóng. Hàng đợi cho mỗi client giữ tối đa 4 MiB dữ liệu chưa gửi. HELLO mở phiên giao thức trên socket, chưa đăng nhập tài khoản. Đăng nhập, phục hồi phiên và lọc người nhận event nghiệp vụ đã tích hợp. Timer chạy xen giữa request; lượt xử lý socket luân phiên với ngân sách mềm 25 ms và ưu tiên gửi phản hồi đang chờ. Request nghiệp vụ được đưa vào FIFO riêng từng kết nối, tối đa 4 MiB byte payload chờ trên mỗi kết nối, và xử lý luân phiên một request mỗi vòng select. HELLO/PING không vượt request cũ cùng socket; kết nối khác vẫn được phục vụ trong đợt ghép đề/đăng nhập. Một handler/lượt feed codec vẫn chạy đồng bộ, không bị ngắt giữa transaction hoặc lúc băm mật khẩu; đây không phải bảo đảm thời gian thực cứng.

Server khởi tạo kết nối qua `database_open()` trong `src/database/database.c`. API này mở database ở chế độ đọc/ghi và bật khóa ngoại trên kết nối. [Cài đặt database và chạy dữ liệu mẫu](sql/README.md)

## Triển khai và nghiệm thu V1 phía server

[Cài đặt từ checkout mới, TLS và hai máy](../docs/server-deployment.md). [Ma trận nghiệm thu và phần bàn giao còn lại](../docs/server-v1-acceptance.md).

Log bổ sung session_login/session_resume/session_logout/session_replaced, exam_started/section_changed, attempt_submitted/attempt_timeout và exam_closed/exam_deadline. Event chỉ log metadata sau commit, một lần cho mỗi event dù không có người nhận. Không ghi payload, điểm chi tiết, mật khẩu, token, password hash hoặc lỗi SQL thô. Action lạ được log bằng UNKNOWN_ACTION cố định. database_commit_failed/exam_transaction_failed cho biết lỗi lưu/rollback; kết quả request riêng giữ request_id để đối chiếu.
