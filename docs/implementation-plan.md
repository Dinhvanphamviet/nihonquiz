# Kế hoạch triển khai NihonQuiz V1

Kế hoạch này chia công việc từ [protocol.md](protocol.md) theo module và người phụ trách trong [bảng phân công](PhanCongNhiemVu.md). Tên file/hàm dưới đây là API đề xuất để hai người thống nhất trước khi code, không phải danh sách hàm đã tồn tại. Helper nội bộ có thể bổ sung khi cần; hành vi giao thức phải giữ đúng protocol.

Mục tiêu đầu tiên: Electron gọi được HELLO/PING tới server C. Mục tiêu tiếp theo: một người luyện tập trọn bài, rồi mới mở rộng sang phòng nhiều người. Chưa triển khai quản lý ngân hàng qua giao diện hoặc xem đáp án đúng/giải thích sau thi.

## Quy tắc dùng chung

- Server: `handler` đọc/kiểm tra JSON và tạo response; `service` xử lý nghiệp vụ/quyền; `repository` dùng SQL có tham số. Router không chứa SQL. Service không đọc/ghi socket hoặc phụ thuộc kiểu JSON của thư viện.
- Client: Main giữ socket, request đang chờ và token; Preload cung cấp API cụ thể; Renderer nhận dữ liệu đã loại token. Không expose API gửi action tùy ý hoặc đọc token cho Renderer.
- Các file page phía client đặt tên theo `camelCase`. Kế hoạch chỉ mô tả page phục vụ chức năng nào, không ấn định tên file hoặc tên component page cụ thể.
- `ServiceResult<T>`/`AppError` dưới đây là ký hiệu mô tả kết quả, không phải cú pháp generic của C. Khi viết header C, dùng mã trả về và con trỏ output tương ứng.
- ID/revision/count dùng kiểu số nguyên 64 bit, kiểm tra miền safe integer trước serialize sang JavaScript. Tên đăng nhập, nội dung và tên hiển thị có độ dài rõ ràng, không xử lý chuỗi có NUL ẩn.
- Mỗi allocation/result có đúng một chủ sở hữu và hàm giải phóng. Codec nhận byte có độ dài; không dùng `strlen()` để đo payload UTF-8 hoặc coi buffer socket là chuỗi kết thúc NUL.
- Service điều phối thao tác công khai sở hữu transaction. Repository và helper có hậu tố `_tx` không tự BEGIN/COMMIT; chúng dùng transaction của caller. Không gọi hai service cùng tự BEGIN lồng nhau.
- Thu thập `DomainEvent` trong thao tác; chỉ đưa ra hàng đợi sau commit. Handler xếp response trước event của thao tác đó trên kết nối gọi lệnh.
- Event bus là module nội bộ nối service với danh sách kết nối và serializer. Mỗi event kiểm tra lại phiên/người nhận; không phát dữ liệu bài cá nhân cho cả phòng.
- Cập nhật `server/Makefile` khi thêm file C/thư viện. Test đúng module vừa làm và tích hợp với module phụ thuộc trước khi đánh dấu hoàn thành.

## Danh sách task và phụ thuộc

| Task | Phụ trách chính | Phụ thuộc | Kết quả |
| --- | --- | --- | --- |
| T00 | Mỗi người cài máy mình; Quân giữ Makefile/server, Việt giữ dependency client/JSON/auth | DB v6 đã merge | Baseline chạy được và lựa chọn thư viện có người tích hợp |
| T01 | Mỗi người viết header module mình; file chung có người giữ cụ thể | T00 | Kiểu dữ liệu, mã lỗi, interface chung |
| T02 | Quân | T01 | Config, logger, vòng đời ứng dụng |
| T03 | Việt | T01 | Codec và envelope C/TypeScript |
| T04 | Quân | T02–T03 | Socket/TLS, router, HELLO/PING server |
| T05 | Việt | T03–T04 | Client HELLO/PING thật |
| T06 | Việt | T05 | IPC/Preload và màn hình kết nối |
| T07 | Việt | T01, T04 | Tài khoản, phiên, quyền server |
| T08 | Việt | T06–T07 | UI tài khoản, lưu token, resume |
| T09 | Việt | T01, T07 | Danh mục và ghép đề C |
| T10 | Quân: làm/nộp/chấm; Việt: đọc đáp án và media | T01, T07 | Nghiệp vụ dùng chung, ranh giới hàm ghi rõ bên dưới |
| T11 | Việt; Quân cung cấp API dùng chung T10 | T09–T10 | Luyện tập end-to-end |
| T12 | Quân | T07, T09, T10 | Phòng thi server và event; không phải chờ UI/luyện tập của Việt |
| T13 | Việt | T08, T12 | UI danh sách/phòng chờ |
| T14 | Việt | T06, T08, T10, T11, T15.1 | UI làm bài, media và phục hồi |
| T15 | Việt; API kết quả phòng do Quân ở T12 | T15.1: T07, T10; T15.2: T12, T14, T15.1 | API đọc bài/lịch sử làm sớm; UI kết quả/biểu đồ làm sau |
| T16 | Hai người | Các task trên | Kiểm thử tích hợp và tải |

T09 và T10 có thể làm song song bởi hai người sau khi thống nhất interface T01. T10 phải có sớm để Việt tích hợp luyện tập; không đợi hoàn thành phòng thi mới viết lưu đáp án/chấm điểm. T14 có thể bắt đầu với luyện tập khi T11 chạy được, không phải chờ toàn bộ UI phòng.

Thứ tự bàn giao nghiệp vụ: **Quân hoàn thành các hàm làm bài dùng chung của T10 → Việt gọi lại trong T11 luyện tập**. Phần Quân phải bàn giao trước gồm trạng thái đề/phần đang mở, lưu/đổi/xóa đáp án, nộp/chấm, khóa bài và hoàn tất khi hết giờ. Quân kiểm thử các hàm này với DB/dữ liệu thử mà không cần chờ Việt viết START_PRACTICE hoặc UI. Việt không viết lại nghiệp vụ đó trong practice.

T12 là **lớp quản lý phòng**: tạo/vào/rời phòng, thành viên, chủ phòng, bắt đầu/đóng phòng và kết quả phòng. T12 cũng gọi lõi T10 và bộ ghép T09. Sau khi các API T09/T10 cần dùng đã bàn giao, Quân có thể làm tiếp T12 trong lúc Việt tích hợp T11. “T12 không chờ luyện tập” không có nghĩa Việt làm luyện tập trước khi Quân viết lõi làm bài, cũng không yêu cầu Quân hoàn thành toàn bộ phòng nhiều người rồi Việt mới được dùng lõi đó.

T15 chia hai phần để không tạo phụ thuộc ngầm: **T15.1 là API đọc các lượt/lịch sử cá nhân**, làm ngay khi T07/T10 sẵn sàng, trước phục hồi bài ở T14; **T15.2 là UI kết quả/lịch sử/biểu đồ**. T08 chỉ hoàn tất xác thực lại, chưa được coi là đã hoàn tất phục hồi màn hình thi. T12 và T11 có thể triển khai song song khi T09/T10 đã cung cấp API cần dùng.

### Đối chiếu với 17 mục phân công gốc

Bảng phân công gốc quyết định chủ sở hữu chức năng. Task dưới đây chỉ chia nhỏ và sắp thứ tự triển khai, không chia lại điểm hoặc chuyển chức năng cho người khác. Việc gọi hàm của người kia không chuyển quyền sở hữu hàm đó.

| Mục gốc | Chủ sở hữu và ranh giới | Task thực hiện |
| --- | --- | --- |
| 1. Xử lý truyền dòng | Việt viết codec C/Node; Quân tích hợp codec vào server I/O | T03, T05; tích hợp ở T04 |
| 2. Socket server | Quân viết accept/recv/send/select, buffer/queue/kết nối và router; interface protocol phối hợp Việt | T01, T04 |
| 3. Tài khoản | Việt làm nghiệp vụ C, request/IPC và UI | T07–T08 |
| 4. Phiên đăng nhập | Việt làm token, resume, logout và client reconnect; Quân gọi detach/check từ vòng socket | T07–T08; tích hợp T04 |
| 5. Quyền | Việt viết hàm kiểm tra dùng chung; Quân gọi tại các service phòng/làm bài | T07; sử dụng ở T10, T12 |
| 6. Luyện tập | Việt sở hữu START_PRACTICE, cấu hình/tạo lượt/chọn đề và UI; dùng hàm đáp án/nộp/chấm của Quân | T09, T11, T14; dùng T10 |
| 7. Tạo phòng | Quân sở hữu CREATE_ROOM; gọi kiểm tra cấu hình/chọn đề của Việt; UI do Việt | T12, dùng T09; T13 |
| 8. Danh sách phòng | Quân làm API server/event; Việt làm UI/cập nhật danh sách | T12–T13 |
| 9. Tham gia phòng | Quân làm membership/server; Việt làm giao diện và request | T12–T13 |
| 10. Bắt đầu/kết thúc phòng | Quân điều phối quyền, deadline và phát đề; gọi bộ ghép của Việt; UI do Việt | T12, phần thời gian/phát đề T10; T13–T14 |
| 11. Đổi đáp án | Quân viết hàm lưu/đổi/xóa đáp án dùng chung; Việt viết API client/UI | T10, T14 |
| 12. Nộp/chấm | Quân viết nghiệp vụ nộp/chấm/timeout; Việt tích hợp luyện tập, UI và lịch sử | T10, tích hợp T11, T14–T15 |
| 13. Kết quả phòng | Quân viết truy vấn/service/handler GET_ROOM_RESULTS; Việt chỉ gọi và hiển thị | T12; UI T15 |
| 14. Log | Quân viết logger; cả hai gọi logger trong phần mình | T02; tích hợp các task nghiệp vụ |
| 15. Câu hỏi/chọn đề | Việt sở hữu danh mục, độ khó, chủ đề, kiểm tra kho và bộ ghép | T09; quản lý ngân hàng qua UI/API được hoãn như phạm vi V1 |
| 16. Lưu trữ/lịch sử/đồ thị | Việt làm lưu snapshot qua bộ ghép, truy vấn lịch sử/lựa chọn cá nhân và đồ thị; Quân cung cấp dữ liệu lưu đáp án và chấm của module exam | T09, phần đọc lựa chọn T10, T15; dùng nghiệp vụ Quân |
| 17. Toàn bộ UI | Việt sở hữu Electron Main/Preload/Renderer, TCP client, IPC và các màn hình | T05–T06, T08, T11, T13–T15 |

T00/T01/T16 là việc nền, thống nhất interface và kiểm tra phối hợp, không phải các chức năng tính điểm mới. UI quản lý ngân hàng ở mục 15/17 chưa thực hiện trong kế hoạch V1 theo quyết định hoãn; không đánh dấu hai mục này hoàn thành toàn bộ chỉ vì đã có bộ ghép đề. Xem đáp án đúng/giải thích sau thi cũng không được tự thêm vào phạm vi.

## T00 — Chốt baseline DB v6

**Phụ trách:** hai người. Không viết lại migration đã được làm ở nhánh database.

- [ ] **T00.1 — mỗi người:** tự cài WSL Ubuntu/toolchain cho phần server và kiểm tra version theo README. Việt chuẩn bị thêm môi trường Windows/Electron để phát triển client; Quân có thể dùng công cụ gửi request để thử server trước khi UI có sẵn.
- [ ] Merge phần DB v6 vào nhánh nền dùng chung.
- [ ] Tạo DB mới bằng `server/sql/init_db.py`, thử DB demo và đường nâng v5 → v6 trên bản sao.
- [ ] Xác nhận `database_open()` kiểm tra schema 6, foreign key bật và bộ test DB pass.
- [ ] Thống nhất host/port, đường dẫn DB, chứng chỉ/key server, CA phía client và cách cấu hình môi trường phát triển. Không hardcode token hoặc đường dẫn máy cá nhân.
- [ ] Chốt thư viện JSON, TLS và băm mật khẩu phía C; đóng gói chúng sau interface ở T01/T07. Bổ sung dependency/build instructions tương ứng.

Phân rõ sản phẩm, không chỉ viết Markdown:

| Phần | Người thực hiện chính | Sản phẩm phải có |
| --- | --- | --- |
| Server C/WSL, TLS và cấu hình chạy | Quân | Build server, dependency TLS và cách nạp chứng chỉ/CA đã thống nhất |
| JSON C và băm mật khẩu | Việt | Thư viện/phiên bản được chọn, cách tích hợp/link và yêu cầu wrapper cho T03/T07 |
| Client Windows/Electron | Việt | Dependency/cấu hình client; xác minh runtime Node/Electron theo repo |
| DB và dữ liệu thử | Cả hai tự chạy; người viết migration hỗ trợ | DB v6 mới và bản nâng cấp chạy qua kiểm tra, không sửa DB gốc để thử |
| `server/Makefile`, server startup config | Quân giữ file | Nhận yêu cầu link/include của Việt, tích hợp một lần để tránh hai patch sửa chồng |
| `client/package.json`, lockfile, cấu hình client | Việt giữ file | Dependency client cài và build được |

Ghi lại lựa chọn và lệnh cài trong README là phần bàn giao; chỉ có nội dung README mà build/link chưa chạy thì T00 chưa xong. Việc chọn thư viện không chuyển quyền sở hữu nghiệp vụ: Việt vẫn viết codec/password/session, Quân vẫn viết transport TLS/socket.

**Hàm hiện có:** `database_open(path)` được tái sử dụng; nâng script SQL không thay thế phần repository nghiệp vụ C.

**Xong khi:** một checkout mới tạo được DB v6 và chạy server kiểm tra DB theo README.

## T01 — Kiểu dữ liệu và interface chung

**File đề xuất:** `server/include/models.h`, `errors.h`, `protocol.h`, `service_context.h`; `client/src/shared/protocol.ts`, `models.ts`, `errors.ts`.

Chốt file trước khi viết, tránh câu “hai người cùng làm” dẫn đến không ai nhận:

| File/nhóm file | Người giữ/viết chính | Người review hoặc sử dụng |
| --- | --- | --- |
| `server/include/protocol.h`, protocol model/validator | Việt | Quân dùng khi tích hợp router/socket |
| `server/include/auth.h`, `session.h`, `permissions.h` | Việt | Quân gọi từ net/rooms/exam |
| `server/include/questions.h`, `exam_plan.h`, `history.h`, `assets.h`, `answer_reader.h` | Việt | Quân review các interface chọn đề/đọc media dùng chung |
| `server/include/net.h`, `router.h`, `logger.h`, `config.h`, `clock.h` | Quân | Việt dùng qua context/interface |
| `server/include/exam.h`, `rooms.h` | Quân | Việt gọi từ practice/client integration |
| `server/include/models.h`, `errors.h` | Việt giữ định nghĩa dùng chung | Hai người review, Quân đóng góp model của rooms/exam trước khi merge |
| `server/include/service_context.h`, tiện ích transaction ở `database.h/.c` | Quân giữ file | Hai người thống nhất lifecycle, Việt dùng ở service của mình |
| Toàn bộ `client/src/shared/*.ts`, IPC DTO | Việt | Đối chiếu protocol và header C |

Tên file có thể gom lại nếu module nhỏ, nhưng không đổi người chịu trách nhiệm chức năng. Không mặc định đưa mọi struct vào models.h hoặc để hai bên tạo hai định nghĩa ExamState khác nhau.

- [ ] Định nghĩa `User`, `SessionInfo`, `ExamConfig`, `ExamState`, `RoomSummary`, `Result`, `Section`, các trang dữ liệu và enum từ protocol. Không dùng một struct khổng lồ cho mọi module.
- [ ] Định nghĩa `ProtocolRequest`, `ProtocolResponse`, `ProtocolEvent`, `DomainEvent`, `AppError`.
- [ ] Chốt `RequestContext`: connection ID/generation, tài khoản/phiên hiện tại; không để handler tin user_id từ payload.
- [ ] Chốt kiểu `ExamPlan`, `AnswerPage`, `GroupPage`, `EventBatch` để module questions/exam/rooms/practice gọi nhau.

| Hàm | Việc cần làm |
| --- | --- |
| `app_error_code_string(code)` | Đổi mã lỗi nội bộ sang mã protocol ổn định |
| `validate_safe_integer(value, min, max)` | Kiểm tra miền số và không ép kiểu |
| `validate_pagination(limit, offset, out)` | Áp mặc định khi bỏ trường, từ chối giá trị sai |
| `database_begin_immediate(db)` / `database_begin_read(db)` | Mở transaction ghi/đọc cho service điều phối; không lồng transaction |
| `database_commit(db)` / `database_rollback(db)` | Kết thúc transaction; rollback khi lỗi và không phát event |
| `models_*_free(result)` | Giải phóng các kết quả có chuỗi/mảng cấp phát |

Với **mỗi hàm được module khác gọi**, header phải chốt đủ: kiểu/thứ tự tham số, mã trả về, kiểu output, nullable, ownership, transaction và tập lỗi nghiệp vụ. `models_*_free` là ký hiệu nhóm; khi thêm một model sở hữu bộ nhớ phải đặt tên hàm free cụ thể ngay cùng header đó.

| Quy ước cần ghi trong header | Yêu cầu |
| --- | --- |
| Input | `const`/borrowed; không giữ con trỏ cây JSON/buffer request sau khi handler kết thúc |
| Output | Caller khởi tạo về 0; thành công chuyển ownership rõ ràng; lỗi để output ở trạng thái có thể free an toàn |
| Bộ nhớ | Mỗi kiểu có chuỗi/mảng sở hữu có hàm free; hàm free chấp nhận object rỗng và đưa về trạng thái rỗng sau giải phóng |
| Chuỗi/byte | Dùng pointer + length cho dữ liệu byte; quy định độ dài/encoding của chuỗi, không trả pointer vào sqlite3_stmt đã finalize |
| Transaction | `_tx` yêu cầu caller đã mở transaction phù hợp; repository không tự mở/commit; ai gọi service điều phối phải biết service có tự sở hữu transaction hay không |
| Lỗi | `AppError`/enum thống nhất; không dùng `false` hoặc NULL để gộp mọi trường hợp thiếu kho, sai quyền và DB bận |
| Kết nối/phiên | Dùng connection ID + generation, không để module auth giữ pointer vào socket đã giải phóng; Việt viết session map, Quân gọi hook từ lifecycle socket |
| Sự kiện | Kết quả service chứa batch sự kiện chờ commit; caller không publish sự kiện từ transaction thất bại |

- [ ] Các interface cần chốt sớm: codec ↔ net, router ↔ handler, auth/session ↔ net, permissions ↔ rooms/exam, chọn đề/snapshot ↔ rooms/practice, exam start/submit ↔ practice, metadata/result ↔ history/asset.
- [ ] Compile một chương trình kiểm tra include các header C, build helper `.c` đã khai báo và chạy TypeScript typecheck. Không ghi nhận T01 xong chỉ vì đã viết mô tả trong MD.
- [ ] Phần implementation nghiệp vụ còn để T03/T07/T09/T10/T12; T01 chỉ viết type/header/helper chung và xác nhận cách ghép module, không phải viết xong server.

**Xong khi:** header C có chữ ký thật được hai người đồng ý, ownership/transaction được ghi cạnh API, helper chung compile được; TypeScript typecheck được các payload và IPC không đưa token cho Renderer.

## T02 — Config, logger và vòng đời server

**Phụ trách:** Quân. **File:** `server/src/logger/logger.c`, `src/config.c`, cập nhật `src/main.c`; header tương ứng.

| Hàm | Việc cần làm |
| --- | --- |
| `config_load(argc, argv, out)` | Đọc host/port, DB, TLS và log từ cấu hình; báo lỗi cấu hình |
| `clock_unix_seconds()` | Mốc UTC cho deadline, DB và server_time |
| `clock_monotonic_ms()` | Đo idle/timeout/backoff, không bị đổi khi chỉnh đồng hồ hệ thống |
| `logger_open(config)` | Mở nơi ghi log |
| `logger_write(level, context, message)` | Thêm thời gian, request_id, action, user/connection/exam ID khi có |
| `logger_request_result(context, error)` | Ghi kết quả một request mà không dump payload |
| `logger_close()` | Flush và đóng log khi dừng |
| `app_init(config, out)` | Mở DB/logger, khởi tạo service, TLS và network |
| `app_run(app)` | Chạy vòng I/O và công việc định kỳ |
| `app_shutdown(app)` | Ngừng nhận kết nối, giải phóng socket/TLS/map phiên, DB và logger |

- [ ] Không log mật khẩu, token, password hash hoặc dữ liệu xác thực trong lỗi thư viện.
- [ ] Ghi cả event nội bộ: kết nối đóng, resume, deadline, tự nộp và lỗi lưu DB.

**Xong khi:** khởi động/dừng không rò tài nguyên; log đối chiếu được request với kết quả.

## T03 — Codec và envelope hai phía

**Phụ trách:** Việt. **File C:** `src/protocol/codec.c`, `message.c`, `validation.c`. **Client:** `main/network/codec.ts`, dùng kiểu shared.

| Hàm C | Hàm TypeScript tương ứng | Việc cần làm |
| --- | --- | --- |
| `frame_decoder_init(decoder)` | `new FrameDecoder()` | Tạo trạng thái nhận từng kết nối |
| `frame_decoder_feed(decoder, bytes, length, on_frame)` | `decoder.feed(chunk)` | Tách nhiều frame, giữ phần dở và kiểm tra độ dài |
| `frame_encode(payload, length, out)` | `encodeFrame(message)` | Header big-endian 4 byte; đo byte UTF-8 |
| `frame_decoder_free(decoder)` | `decoder.reset()` | Giải phóng/reset buffer khi đóng |
| `protocol_parse_request(bytes, length, out)` | `parseServerMessage(bytes)` | Parse JSON/UTF-8, chống key trùng và kiểm tra envelope đúng chiều |
| `protocol_build_success(request, payload, now, out)` | — | Response thành công khớp ID/action |
| `protocol_build_error(request, error, now, out)` | — | Response lỗi không có payload thành công |
| `protocol_build_event(event, now, out)` | — | Serialize event, không có request_id |
| `protocol_message_free(message)` | — | Giải phóng cây JSON và buffer sở hữu |

`parseServerMessage` phía client phải kiểm tra kiểu/runtime schema, không chỉ ép `as ResponseMessage`. Bọc thư viện JSON cụ thể trong protocol; các service không nhận con trỏ cây JSON.

**Xong khi:** test header/payload bị chia, nhiều frame, tiếng Nhật, frame quá cỡ, JSON lỗi và buffer còn dở đều đúng.

## T04 — Socket/TLS, router và HELLO/PING server

**Phụ trách:** Quân, Việt hỗ trợ ghép codec. **File:** `src/net/server.c`, `connection.c`, `tls_transport.c`, `event_bus.c`, `src/router.c`, `src/protocol/system_handler.c`.

Quân viết các hàm ở T04; Việt cung cấp codec/serializer T03, quy ước envelope và hook phiên T07 để tích hợp. HELLO/PING ở đây là adapter hệ thống/router của Quân, không chuyển phần đóng gói/parsing message từ Việt sang Quân. Trước T07, chỉ route HELLO/PING và lỗi chưa đăng nhập; sau T07 mới gắn session hook thật, không cần viết lại socket/codec.

| Hàm | Việc cần làm |
| --- | --- |
| `net_server_listen(config, out)` | Bind/listen socket không chặn |
| `net_server_run_once(server, timeout)` | Một vòng select: accept, read/write, công việc định kỳ |
| `net_accept_clients(server)` | Nhận client, cấp connection ID/generation, khởi tạo decoder/TLS |
| `tls_context_create(config, out)` | Nạp chứng chỉ/key, cấu hình TLS |
| `tls_handshake_step(connection)` | Tiến handshake không chặn, theo dõi chờ đọc/chờ ghi |
| `tls_read(connection, buffer, capacity, out_length)` | Nhận byte đã giải mã và báo trạng thái transport |
| `tls_write(connection, bytes, length, out_written)` | Gửi một phần qua TLS |
| `connection_on_readable(connection)` | Đọc, feed codec và chuyển frame hợp lệ cho router |
| `connection_queue_frame(connection, frame)` | Xếp frame gửi và kiểm tra trần 4 MiB |
| `connection_on_writable(connection)` | Gửi tiếp từ offset, không xen frame |
| `connection_check_timeouts(connection, now)` | Frame dở/idle và cleanup |
| `connection_close(connection, reason)` | Gỡ socket; không tự thu hồi token; chống callback socket cũ xóa map mới |
| `router_dispatch(app, context, request)` | Tra action, gọi handler; lệnh lạ trả UNKNOWN_ACTION |
| `handle_hello(context, request)` | Kiểm tra handshake/phiên bản, trả thông số protocol |
| `handle_ping(context, request)` | Trả response rỗng có server_time |
| `event_bus_publish(app, event_batch)` | Lọc người nhận hợp lệ, serialize và xếp event sau commit |

- [ ] Bộ transport trả trạng thái kiểu `OK/WANT_READ/WANT_WRITE/CLOSED/ERROR`; caller không coi WANT_WRITE khi đang đọc là lỗi.
- [ ] Chọn timeout select theo timer gần nhất; không sleep chặn vòng I/O để chờ heartbeat/deadline.
- [ ] Không để công việc chọn đề/băm mật khẩu kéo dài làm bỏ lỡ timer; chốt cơ chế xử lý công việc nặng và đo ở T16, giữ socket I/O theo select.

**Xong khi:** công cụ client gọi được HELLO/PING qua TLS, xử lý được gửi thiếu và client đóng giữa frame.

## T05 — Client network và request broker

**Phụ trách:** Việt. **File:** `main/config.ts`, `main/network/tcp-client.ts`, `request.ts`, `events.ts`.

| Hàm | Việc cần làm |
| --- | --- |
| `loadConnectionConfig()` | Lấy host/port/CA đã cấu hình |
| `connectTransport(config)` | Mở TLS, xác minh chứng chỉ; chưa gửi credential trước khi xong |
| `disconnectTransport(reason)` | Đóng socket và vô hiệu hóa callback generation cũ |
| `sendRequest(action, payload)` | Sinh ID, lưu pending, gửi frame; chỉ Main dùng API tổng quát này |
| `handleResponse(message)` | Ghép đúng request_id/action, resolve/reject promise |
| `handleEvent(message)` | Kiểm tra event và phân phối listener; event lạ bỏ qua |
| `expirePendingRequests(now)` | Timeout 15 giây, ghi nhận kết quả chưa biết |
| `performHello()` | Gửi HELLO trước lệnh nghiệp vụ |
| `startHeartbeat()` / `stopHeartbeat()` | PING theo idle, tránh trùng timer |
| `subscribeEvent(name, listener)` | Đăng ký và trả hàm unsubscribe |
| `handleTransportFailure(error)` | Từ chối pending, giữ thông tin request cũ cần đối chiếu; chưa phát lại thao tác ghi |

**Xong khi:** Electron Main gọi được HELLO/PING thật; mất socket không làm treo promise hoặc áp response sang request khác.

## T06 — IPC/Preload và UI kết nối tối thiểu

**Phụ trách:** Việt. **File:** `shared/channels.ts`, `desktop.ts`, `main/ipc/handlers.ts`, `preload/index.ts`, UI kết nối/app shell.

| Hàm | Việc cần làm |
| --- | --- |
| `assertTrustedIpcSender(event)` | Tái sử dụng kiểm tra cửa sổ/mainFrame đang có cho mọi handler |
| `registerIpcHandlers()` | Đăng ký IPC theo chức năng, không expose ipcRenderer trực tiếp |
| `getConnectionStatus()` | DTO connecting/connected/reconnecting/disconnected và lỗi hiển thị |
| `onConnectionStatus(listener)` | Trả unsubscribe, không rò listener khi đổi màn hình |
| `connect()` / `disconnect()` | Thao tác kết nối do UI yêu cầu, không nhận token từ Renderer |
| `createDesktopApi()` | Xây các API cụ thể liệt kê ở bảng cuối tài liệu |

**Xong khi:** UI có trạng thái kết nối thực và báo lỗi đúng; Renderer không truy cập socket/token.

## T07 — Auth, phiên và quyền server

**Phụ trách:** Việt. **File:** `src/auth/auth_handler.c`, `auth_service.c`, `auth_repository.c`, `password.c`, `session.c`, `permissions.c`.

| Lớp | Hàm | Việc cần làm |
| --- | --- | --- |
| Password | `password_hash(plaintext, out)` | Băm bằng thư viện đã chốt, sinh salt, lưu chuỗi encoded có tham số |
| Password | `password_verify(plaintext, encoded, out_matches)` | Xác minh, không so mật khẩu rõ |
| Repository | `user_insert(input, out)` | Tạo user mặc định role user, ánh xạ username trùng |
| Repository | `user_find_by_username(username, out)` | Lấy dữ liệu xác thực nội bộ |
| Repository | `user_find_by_id(user_id, out)` | Lấy profile và role hiện tại |
| Repository | `user_update_display_name(user_id, name, out)` | Chỉ sửa tên hiển thị |
| Session | `session_create_tx(user_id, now, out_credentials)` | CSPRNG token, hash SHA-256 của ASCII, lưu digest BLOB 32 byte theo DB v6 |
| Session | `session_lookup_valid(token, now, out)` | Tra DB, kiểm tra hạn/thu hồi, trả cùng lỗi INVALID_SESSION |
| Session | `session_bind_connection(session, connection)` | Chuyển map nguyên tử; vô hiệu hóa và đóng socket cũ |
| Session | `session_detach_connection(connection)` | Gỡ map đúng socket/generation, không thu hồi DB |
| Session | `session_revoke_tx(session_id, now)` | Thu hồi phiên hiện tại, không ảnh hưởng phiên độc lập khác |
| Session | `session_check_bound(context, now, out)` | Phiên còn hạn và vẫn thuộc kết nối hiện tại |
| Session | `session_sweep_expired(now, out_events)` | Vô hiệu hóa/đóng kết nối hết hạn |
| Permission | `require_authenticated(context, out_user)` | Kiểm tra auth dùng chung |
| Permission | `require_room_member_tx(user_id, exam_id)` | Tồn tại membership, không chỉ kiểm tra biết ID |
| Permission | `require_room_owner_tx(user_id, exam_id)` | Kiểm tra owner_id |
| Permission | `require_attempt_owner_tx(user_id, exam_id)` | Chỉ bài của người dùng hiện tại |
| Service | `auth_register(input, out_user)` | Validate/chuẩn hóa, băm và tạo user |
| Service | `auth_login(context, input, out)` | Xác minh, tạo phiên và bind sau lưu thành công |
| Service | `auth_resume(context, token, out)` | Resume phiên cũ, không phát hành token mới |
| Service | `auth_logout(context)` | Thu hồi DB trước khi báo thành công; gỡ phiên |
| Service | `auth_get_profile(context, out)` | User hiện tại gồm role, không hash/token |
| Service | `auth_update_profile(context, input, out)` | Sửa tên; nếu đổi tên chủ phòng, phát ROOM_LIST_UPDATED sau commit |

**Handler:** `handle_register`, `handle_login`, `handle_resume_session`, `handle_logout`, `handle_get_profile`, `handle_update_profile`.

**Xong khi:** đăng ký/login/logout/resume đúng; token hết hạn/thu hồi bị từ chối; user không tự cấp admin; đóng socket không mất bài/phiên.

## T08 — UI auth, kho token và reconnect

**Phụ trách:** Việt. **File:** `main/auth/session-store.ts`, `main/network/reconnect.ts`, các trang/hooks trong `features/auth`, `account`.

| Hàm | Việc cần làm |
| --- | --- |
| `saveSessionCredentials(serverIdentity, credentials)` | Giữ token ở Main; nếu lưu đĩa thì dùng safeStorage với backend an toàn |
| `loadSessionCredentials(serverIdentity)` | Chỉ lấy token cho đúng server đã xác minh |
| `clearSessionCredentials(serverIdentity)` | Xóa RAM/đĩa, không lưu mật khẩu |
| `login(input)` | Gọi wire LOGIN; Main giữ session, chỉ trả User cho Renderer |
| `register(input)` | Tạo tài khoản, không tự login |
| `logout()` | Thu hồi nếu online, xóa token và dừng reconnect theo protocol |
| `resumeSession()` | Main tự gửi token, chỉ trả trạng thái/User cho Renderer |
| `scheduleReconnect()` / `cancelReconnect()` | Backoff và jitter, một vòng duy nhất |
| `recoverAuthenticatedState()` | Sau resume khôi phục User/trạng thái đăng nhập; gọi hook phục hồi feature đã đăng ký, không tự viết logic đọc bài/phòng ở auth |
| `useAuth()` / `useConnectionStatus()` | State UI và listener có cleanup |

**Xong khi:** ngắt mạng rồi có lại tự xác thực và phục hồi trạng thái tài khoản; token không xuất hiện ở IPC/Renderer/log; callback socket cũ không làm logout socket mới. Phục hồi phòng chờ thuộc T13, phục hồi bài/đáp án thuộc T14 sau khi T15.1 có API đọc lượt; không chờ các phần đó mới nghiệm thu T08.

## T09 — Danh mục và ghép đề C

**Phụ trách:** Việt. **File:** `src/questions/catalog_handler.c`, `question_repository.c`, `exam_selection.c`, `exam_plan.c`.

| Hàm | Việc cần làm |
| --- | --- |
| `topic_list(filter, out_page)` | Truy vấn/phân trang chủ đề |
| `question_type_list_available(filter, out_page)` | Kho sẵn sàng theo cấp/chủ đề, số lượng từng mức và đơn vị chọn |
| `exam_config_validate(config, out_normalized)` | Kiểm tra quota, cấp/dạng, thời lượng; JLPT lấy thời lượng từ catalog |
| `exam_sections_build(config, out)` | Tạo thứ tự/phân bổ thời lượng các phần |
| `question_candidates_load_tx(config, sections, out)` | Chỉ lấy nhóm hợp lệ, đúng chủ đề/cấp/phần và quy tắc lựa chọn |
| `select_groups_total(candidates, quotas, out)` | Port thuật toán exact-fit từ generate_exam.py, giữ nguyên nhóm và phủ các phần |
| `select_groups_by_type(candidates, quotas, out)` | Dành quota cụ thể trước wildcard, không dùng lại nhóm |
| `exam_plan_build_tx(config, out_plan)` | Ghép nhóm, random và sắp thứ tự dạng theo protocol |
| `exam_plan_validate_payload_sizes(plan)` | Nhóm đơn lẻ phải vừa một response phần thi |
| `exam_plan_store_tx(exam_id, plan)` | Lưu exam_sections/exam_groups với snapshot chuẩn |
| `exam_plan_free(plan)` | Giải phóng candidates/snapshot/buffer |

**Handler:** `handle_list_topics`, `handle_list_question_types`.

- [ ] Không gọi CLI Python qua subprocess cho từng request trên server. Python hiện tại là tài liệu tham chiếu thuật toán và dữ liệu test.
- [ ] CREATE_ROOM kiểm tra khả năng ghép; START_ROOM kiểm tra/ghép lại trong transaction để chống kho đổi giữa hai thời điểm.

**Xong khi:** C ghép được total/by_type giống các ràng buộc của test SQL/Python, báo thiếu kho và rollback đúng.

## T10 — Nghiệp vụ làm bài dùng chung

**Phụ trách:** Quân sở hữu nghiệp vụ làm/nộp/chấm và phát phần thi; Việt sở hữu truy vấn lựa chọn cá nhân phục vụ phục hồi/lịch sử và tải media từ ngân hàng. Việc đặt cùng nhóm T10 không có nghĩa một người phải viết toàn bộ các file. **File:** nhóm `exam_*`, `answer_reader_*` và `asset_*` được tách theo người sở hữu bên dưới.

Phân file từ đầu: Quân giữ `exam_handler.c`, `exam_service.c`, `exam_repository.c`, `exam_timer.c`; Việt viết `answer_reader_handler.c`, `answer_reader_service.c`, `answer_reader_repository.c`, `asset_handler.c`, `asset_service.c`, `asset_repository.c`. Router gọi handler qua header tương ứng; không để hai người cùng thêm handler vào một file. Đọc lựa chọn cá nhân là phần mục 16, media là phần ngân hàng/phát nội dung phục vụ UI; đây là phân chia công việc hỗ trợ trong phạm vi gốc, không tính thêm chức năng hay chuyển quyền ghi/nộp/chấm của Quân.

| Lớp | Hàm | Việc cần làm |
| --- | --- | --- |
| Repository | `exam_find_tx(exam_id, out)` | Lấy trạng thái/cấu hình đề |
| Repository | `attempt_find_tx(exam_id, user_id, out)` | Metadata bài, số đáp án, revision |
| Repository | `exam_sections_load_tx(exam_id, out)` | Sections và offset |
| Repository | `exam_groups_page_tx(exam_id, section, cursor, limit, out)` | Đọc nguyên nhóm, lọc phần trước khi serialize |
| Repository | `answers_page_tx(exam_id, user_id, revision, cursor, limit, out)` | Kiểm tra revision và đọc trang cùng snapshot |
| Repository | `answer_upsert_tx(exam_id, user_id, position, option)` | UPSERT lựa chọn; trigger DB tăng revision |
| Repository | `answer_delete_tx(exam_id, user_id, position)` | Xóa; chưa có thì không đổi revision |
| Repository | `attempt_submit_tx(exam_id, user_id, reason, timestamp)` | Ghi nộp một lần theo vòng đời DB |
| Repository | `attempt_result_load_tx(exam_id, user_id, out)` | Chấm/đọc điểm từ snapshot, không ngân hàng hiện tại |
| Repository | `exam_close_tx(exam_id, closed_at)` | Đóng đề, trigger hoàn tất bài chưa nộp |
| Service | `exam_current_section(exam, sections, now, out)` | Khoảng thời gian [start,end), không tin đồng hồ client |
| Service | `exam_get_state(context, exam_id, out)` | Quyền sở hữu, quá hạn, metadata và result; không nhúng answers |
| Service | `exam_get_answers(context, input, out)` | Trang lựa chọn cá nhân, đọc được sau kết thúc |
| Service | `exam_get_section(context, input, out)` | Chỉ phần hiện tại của bài chưa nộp; whitelist trường công khai |
| Service | `exam_update_answer(context, input, out)` | Kiểm tra bài/phần/câu/lựa chọn rồi lưu và trả revision |
| Service | `exam_clear_answer(context, input, out)` | Điều kiện như update; xóa idempotent khi chưa có |
| Service | `exam_submit(context, exam_id, out_result)` | Nộp lặp trả kết quả cũ; practice đóng đề cùng transaction |
| Helper | `exam_start_tx(exam_id, now, out)` | Ghi started_at sau khi plan/snapshot hợp lệ; caller sở hữu transaction |
| Helper | `exam_finalize_due_tx(exam_id, now, out_events)` | Hoàn tất đề quá hạn trước xử lý nghiệp vụ |
| Timer | `exam_timer_tick(now, out_events)` | Quét hết hạn và chuyển phần; chạy khi startup và trong loop |
| Asset | `asset_find_authorized_tx(context, exam_id, asset_id, out)` | Asset thuộc snapshot của phần đang mở |
| Asset | `asset_read_chunk(asset, offset, length, out)` | Đọc theo ID ánh xạ, base64, EOF; không nhận đường dẫn từ client |
| Service | `exam_get_asset(context, input, out)` | Kiểm tra quyền/thời gian mỗi chunk rồi đọc |

**Handler:** `handle_get_exam`, `handle_get_exam_answers`, `handle_get_exam_section`, `handle_get_asset`, `handle_update_answer`, `handle_clear_answer`, `handle_submit_exam`.

Ranh giới từng nhóm hàm:

- **Quân:** `exam_find_tx`, `attempt_find_tx`, `exam_sections_load_tx`, `exam_groups_page_tx`, `answer_upsert_tx`, `answer_delete_tx`, `attempt_submit_tx`, `attempt_result_load_tx`, `exam_close_tx`, `exam_current_section`, `exam_get_state`, `exam_get_section`, `exam_update_answer`, `exam_clear_answer`, `exam_submit`, `exam_start_tx`, `exam_finalize_due_tx`, `exam_timer_tick`. Handler GET_EXAM, GET_EXAM_SECTION, UPDATE_ANSWER, CLEAR_ANSWER, SUBMIT_EXAM tương ứng do Quân viết.
- **Việt:** `answers_page_tx`, `exam_get_answers`, `asset_find_authorized_tx`, `asset_read_chunk`, `exam_get_asset`; handler GET_EXAM_ANSWERS và GET_ASSET. Khi kiểm tra phần thi/đề còn mở, gọi logic thời gian dùng chung của Quân và hàm quyền do Việt đã viết ở T07, không tự tạo thuật toán deadline thứ hai.
- **Cùng thống nhất:** DTO/state và header; Việt gọi các hàm của Quân từ luyện tập/UI. Không viết lại các hàm lưu/nộp/chấm trong module practice hoặc history.

- [ ] GET_EXAM_ANSWERS kiểm tra revision/count/page trong một read transaction; không giữ transaction giữa hai trang.
- [ ] Khi đọc/ghi liên quan bài thi, xử lý quá hạn trước; timer không phụ thuộc client gửi request.
- [ ] Chuyển phần chỉ phát metadata; client gọi lấy phần hiện tại. Không gửi transcript/đáp án đúng.
- [ ] Event: ATTEMPT_UPDATED, ATTEMPT_SUBMITTED, SECTION_CHANGED, EXAM_CLOSED; ROOM_LIST_UPDATED khi đóng phòng.

**Xong khi:** repository/service kiểm thử được không cần socket; hai chế độ dùng cùng hàm lưu/nộp/chấm, không tăng revision thủ công ngoài trigger.

## T11 — Luyện tập end-to-end đầu tiên

**Phụ trách chính:** Việt, đúng mục 6 phân công; Việt viết mọi hàm trong task này. Quân cung cấp API dùng chung T10 và hỗ trợ tích hợp, không nhận thay nghiệp vụ START_PRACTICE. **File:** `src/practice/practice_handler.c`, `practice_service.c`, `practice_repository.c`; UI tối thiểu trong `features/practice`, `exam`.

| Hàm | Việc cần làm |
| --- | --- |
| `practice_start(context, config, out_state)` | Một transaction: tạo exam practice, auto owner attempt, ghép/lưu plan, bắt đầu và trả state |
| `practice_exam_insert_tx(user_id, config, out_id)` | INSERT exams practice; không chèn owner attempt lần hai vì DB đã có trigger |
| `handle_start_practice(context, request)` | Adapter action START_PRACTICE |
| `startPractice(config)` | Main/Preload/feature API tới server |
| Page thiết lập luyện tập | Chọn cấu hình, báo thiếu kho và bắt đầu |

**Xong khi:** client Main/công cụ gửi request tạo lượt, tải câu, chọn/đổi/xóa đáp án, nộp và nhận điểm thật từ DB. Có thể thêm UI tối thiểu ngay lúc này; UI đầy đủ ở T14 không phải điều kiện chặn T11. Test rollback không để lại practice dở khi ghép đề thất bại.

## T12 — Phòng thi server

**Phụ trách:** Quân. **File:** `src/rooms/room_handler.c`, `room_service.c`, `room_repository.c`.

| Lớp | Hàm | Việc cần làm |
| --- | --- | --- |
| Repository | `room_insert_tx(owner, code, config, out_id)` | Tạo exams room, DB tự enroll owner |
| Repository | `room_find_by_code_tx(code, out)` | Tra mã phòng đã chuẩn hóa |
| Repository | `room_summary_load_tx(exam_id, out)` | RoomSummary từ dữ liệu có quyền |
| Repository | `room_list_tx(filter, out_page)` | Danh sách trạng thái/limit/offset, has_more đúng |
| Repository | `room_members_page_tx(exam_id, filter, out)` | Trang thành viên |
| Repository | `room_member_insert_tx(exam_id, user_id)` | JOIN khi chờ, không dùng REPLACE |
| Repository | `room_member_delete_tx(exam_id, user_id)` | LEAVE khi chờ, không xóa owner |
| Repository | `room_results_page_tx(exam_id, filter, out)` | Kết quả phòng đóng, mỗi dòng kèm tên hiển thị |
| Service | `room_code_generate(out)` | Mã ngẫu nhiên, xử lý collision và retry có giới hạn |
| Service | `room_create(context, config, out)` | Kiểm tra cấu hình/khả năng ghép rồi tạo phòng |
| Service | `room_list(context, filter, out)` | Quét quá hạn trước khi trả trạng thái |
| Service | `room_join(context, code, out)` | Waiting, idempotent khi đã là thành viên; thêm mới mới phát event |
| Service | `room_get(context, exam_id, out)` | Thành viên đọc room/config |
| Service | `room_list_members(context, input, out)` | Kiểm tra membership rồi phân trang |
| Service | `room_leave(context, exam_id)` | Không cho owner rời, chỉ lúc chờ |
| Service | `room_start(context, exam_id, out)` | Owner/waiting; ghép lại, lưu snapshot, exam_start_tx trong một transaction |
| Service | `room_close(context, exam_id, out)` | Owner; finalize và sự kiện, lặp trả thời điểm cũ |
| Service | `room_get_results(context, input, out)` | Thành viên và phòng đóng |

**Handler:** `handle_create_room`, `handle_list_rooms`, `handle_join_room`, `handle_get_room`, `handle_list_room_members`, `handle_leave_room`, `handle_start_room`, `handle_close_room`, `handle_get_room_results`.

**Xong khi:** ít nhất hai client dùng một phòng; chỉ owner start/close; client khác không xem/sửa bài; event chi tiết và danh sách đúng người nhận, đúng thứ tự.

## T13 — UI danh sách và phòng chờ

**Phụ trách:** Việt. **File:** các trang/API/hooks trong `features/rooms`.

| Hàm/component | Việc cần làm |
| --- | --- |
| `createRoom(config)` / `joinRoom(code)` | Gọi API cụ thể qua Preload |
| `listRooms(filter)` / `getRoom(examId)` | Danh sách và chi tiết |
| `listRoomMembers(input)` | Phân trang thành viên |
| `leaveRoom(examId)` / `startRoom(examId)` / `closeRoom(examId)` | UI theo quyền, server vẫn kiểm tra |
| `useRoomList()` | Cache, filter, phân trang, một request đang chờ |
| `scheduleRoomListRefresh()` | Gộp ROOM_LIST_UPDATED 300 ms, giữ dirty nếu đang tải |
| `useRoom(examId)` | ROOM_UPDATED, EXAM_STARTED, EXAM_CLOSED và unsubscribe |
| Page danh sách phòng, tạo phòng và phòng chờ | Tạo/vào phòng, thành viên, nút bắt đầu |

**Xong khi:** danh sách cập nhật cả với người chưa tham gia; giữ filter nhưng reset trang khi đổi dữ liệu; response cũ không ghi đè màn hình/kết nối mới.

## T14 — UI làm bài, media và phục hồi

**Phụ trách:** Việt. **File:** `features/exam/`, `main/network/asset-client.ts`; dùng chung cho room/practice.

| Hàm/component | Việc cần làm |
| --- | --- |
| `getExam(examId)` | Metadata và revision của bài |
| `getExamAnswers(input)` | Một trang lựa chọn |
| `loadAnswersAtRevision(examId, revision)` | Đọc đủ các trang vào buffer; ANSWERS_CHANGED thì lấy state và bắt đầu lại |
| `getExamSection(input)` | Một trang nhóm phần hiện tại |
| `loadCurrentSection(examState)` | Đọc đủ nhóm, thay theo key, không nối trùng |
| `updateAnswer(input)` / `clearAnswer(input)` | Lưu lựa chọn; trạng thái pending/saved/failed |
| `submitExam(examId)` | Nộp, xử lý timeout bằng đọc lại, không tự đoán đã thất bại |
| `downloadAsset(examId, metadata)` | Chunk đúng quyền, kiểm SHA-256, cache theo phiên bản và server |
| `releaseAssetUrls()` | Revoke ObjectURL và cleanup media khi đổi bài/đóng màn hình |
| `recoverExamView(examId)` | Resume xong đọc state, answers cùng revision và phần hiện tại; không tạo lại bài |
| `useExam(examId)` | Điều phối request/event, khóa thao tác khi phục hồi hoặc đã nộp |
| `useExamClock(serverTime, section)` | Đồng hồ hiển thị từ server, không cấp quyền hoặc tự sửa timestamp nộp |
| `ContentRenderer()` | Hiển thị node văn bản/ruby/bảng/ô trống/ảnh/audio; không đưa nội dung vào HTML thô |
| Component câu hỏi và page làm bài dùng chung | Câu, lựa chọn, tiến độ, trạng thái lưu và nộp bài |

**Xong khi:** chuyển phần đúng, chỉ phần hiện tại tải được; mất mạng khôi phục đủ lựa chọn đã lưu; đã nộp sớm không sửa dù phòng còn running.

## T15 — Kết quả, lịch sử và biểu đồ

**Phụ trách chính:** Việt làm mọi hàm history/UI trong bảng task này. Quân đã sở hữu repository/service/handler GET_ROOM_RESULTS ở T12 và module chấm ở T10; T15 chỉ gọi/tích hợp các API đó, không giao lại hoặc viết trùng. Quân không được giao phần UI/biểu đồ.

**File:** `src/history/history_handler.c`, `history_service.c`, `history_repository.c`; `features/results`, `history`.

**T15.1 — API đọc cá nhân:** Việt viết `my_exams_page_tx`, `history_page_tx`, `history_list_my_exams`, `history_get`, hai handler và API Main/Preload `listMyExams`/`getHistory`. Phụ thuộc T07 và các helper metadata/deadline của Quân ở T10; không phụ thuộc T12 hoặc UI T14. Phần này làm sớm để T14 phục hồi bài mà không gọi API chưa tồn tại.

**T15.2 — giao diện kết quả/lịch sử/biểu đồ:** Việt viết page kết quả cá nhân, kết quả phòng và lịch sử có biểu đồ; cùng `getRoomResults` phía client và `buildHistorySeries` sau khi T12/T14 sẵn sàng. Repository/service/handler kết quả phòng phía C vẫn do Quân ở T12, không nằm trong phần Việt viết lại.

| Hàm | Việc cần làm |
| --- | --- |
| `my_exams_page_tx(user_id, filter, out)` | Các attempts của người dùng, gồm chờ/đang chạy/kết thúc |
| `history_page_tx(user_id, filter, out)` | Bài đã nộp từ attempt_history, sắp thứ tự theo protocol |
| `history_list_my_exams(context, input, out)` | Service kiểm tra auth và quét deadline |
| `history_get(context, input, out)` | Service lịch sử cá nhân |
| `handle_list_my_exams(context, request)` | Action LIST_MY_EXAMS |
| `handle_get_history(context, request)` | Action GET_HISTORY |
| `listMyExams(filter)` / `getHistory(filter)` | Client API có phân trang |
| `getRoomResults(input)` | Client API kết quả phòng |
| `buildHistorySeries(results)` | Chuẩn bị dữ liệu biểu đồ từ số câu đúng/tổng câu và thời gian |
| Page kết quả cá nhân, kết quả phòng và lịch sử | Hiển thị kết quả, lịch sử và biểu đồ |

Không tính lại điểm từ câu ngân hàng mới. Không thêm endpoint thống kê chỉ để vẽ biểu đồ nếu GET_HISTORY đã đủ; nếu cần nhiều trang phải tải rõ ràng, không lấy trang đầu rồi gọi đó là toàn bộ lịch sử. Chốt thư viện biểu đồ đang dùng trong client và đồng bộ với README/phân công.

**Xong khi:** cá nhân chỉ thấy bài của mình, thành viên xem kết quả phòng sau đóng, biểu đồ dùng đúng dữ liệu và trạng thái rỗng/lỗi.

## Bảng nối 29 action → handler → API client

Toàn bộ API client/Preload ở cột cuối do **Việt** viết, kể cả khi handler C tương ứng do Quân viết. API Main có thể trả wire payload. API Preload cho Renderer phải loại SessionCredentials; không expose resumeSession nhận token từ UI.

| Action | Handler C | Người viết handler C | API client/Preload — Việt |
| --- | --- | --- | --- |
| HELLO | handle_hello | Quân | performHello — chỉ Main |
| PING | handle_ping | Quân | heartbeat — chỉ Main |
| REGISTER | handle_register | Việt | register |
| LOGIN | handle_login | Việt | login → User, token giữ ở Main |
| RESUME_SESSION | handle_resume_session | Việt | resumeSession — chỉ Main |
| LOGOUT | handle_logout | Việt | logout |
| GET_PROFILE | handle_get_profile | Việt | getProfile |
| UPDATE_PROFILE | handle_update_profile | Việt | updateProfile |
| LIST_TOPICS | handle_list_topics | Việt | listTopics |
| LIST_QUESTION_TYPES | handle_list_question_types | Việt | listQuestionTypes |
| CREATE_ROOM | handle_create_room | Quân | createRoom |
| LIST_ROOMS | handle_list_rooms | Quân | listRooms |
| JOIN_ROOM | handle_join_room | Quân | joinRoom |
| GET_ROOM | handle_get_room | Quân | getRoom |
| LIST_ROOM_MEMBERS | handle_list_room_members | Quân | listRoomMembers |
| LEAVE_ROOM | handle_leave_room | Quân | leaveRoom |
| START_ROOM | handle_start_room | Quân | startRoom |
| CLOSE_ROOM | handle_close_room | Quân | closeRoom |
| GET_ROOM_RESULTS | handle_get_room_results | Quân | getRoomResults |
| START_PRACTICE | handle_start_practice | Việt | startPractice |
| LIST_MY_EXAMS | handle_list_my_exams | Việt | listMyExams |
| GET_EXAM | handle_get_exam | Quân | getExam |
| GET_EXAM_ANSWERS | handle_get_exam_answers | Việt | getExamAnswers |
| GET_EXAM_SECTION | handle_get_exam_section | Quân | getExamSection |
| GET_ASSET | handle_get_asset | Việt | downloadAsset — Main tải/kiểm tra, UI nhận dữ liệu hiển thị |
| UPDATE_ANSWER | handle_update_answer | Quân | updateAnswer |
| CLEAR_ANSWER | handle_clear_answer | Quân | clearAnswer |
| SUBMIT_EXAM | handle_submit_exam | Quân | submitExam |
| GET_HISTORY | handle_get_history | Việt | getHistory |

## T16 — Kiểm thử tích hợp và chốt V1

**Phụ trách:** cả hai; Quân chuẩn bị công cụ tải/socket, Việt kiểm tra codec/client/khôi phục.

| Nhóm | Hàm/công cụ test đề xuất | Điều kiện đạt |
| --- | --- | --- |
| Codec | `test_frame_fragmentation`, `test_coalesced_frames`, `test_utf8_and_limits` | Không mất/trộn frame, từ chối input lỗi |
| Socket | `test_partial_writes`, `test_disconnect_mid_frame`, `test_slow_reader` | Buffer/queue có giới hạn, cleanup đúng |
| TLS | `test_valid_ca`, `test_wrong_certificate` | Credential chỉ đi qua kênh đã xác minh |
| Auth | `test_register_login_logout`, `test_session_resume_and_expiry` | Phiên đúng vòng đời, không cấp quyền từ client |
| Quyền | `test_cross_user_attempt_access`, `test_non_owner_room_actions` | Không truy cập tài nguyên trái quyền |
| Chọn đề | `test_total_and_type_selection`, `test_plan_rollback` | Quota đúng, nhóm nguyên, không snapshot dở |
| Làm bài | `test_answer_revision`, `test_submit_once`, `test_deadline_boundary` | Lưu/nộp đúng một lần, đúng thời gian |
| Phân trang | `test_answers_changed_during_paging`, `test_large_answer_history` | Không trộn revision, mỗi frame trong trần |
| Reconnect | `test_lost_response_after_commit`, `test_resume_replaces_old_socket` | Không tự tạo trùng bài, socket cũ mất quyền |
| Restart | `test_restart_with_overdue_exams` | Quét quá hạn và trả đúng kết quả lịch sử |
| Event/UI | `test_room_list_refresh_during_request`, `test_section_change_recovery` | Không mất dirty flag hoặc áp response cũ |
| Tải | `run_multi_client_scenario(50)` | 50 client cùng kết nối/lưu bài; timer, heartbeat và phản hồi được đo |

Các hàm test là tên ca đề xuất, chọn framework phù hợp từng phần. Không thay test TCP/TLS bằng test trực tiếp SQL rồi coi luồng mạng đã chạy.

- [ ] Thực hiện đủ ca mục 12 protocol, gồm dữ liệu nhạy cảm không rò trong log/IPC/payload làm bài.
- [ ] Đo độ trễ khi nhiều client cùng bắt đầu/nộp, đặc biệt ghép đề và băm mật khẩu; xử lý công việc nặng để vòng I/O không bị chặn kéo dài.
- [ ] Build server với cảnh báo compiler, chạy test bộ nhớ/tài nguyên phù hợp môi trường và kiểm tra đóng socket nhiều lần.
- [ ] Client typecheck/build thành công; timer/listener/ObjectURL được cleanup.
- [ ] README có cách tạo DB, cấu hình TLS, chạy hai máy và chạy test; kiểm tra từ checkout mới.

## Các mốc để merge theo từng phần

1. **Nền mạng:** T00–T06 — Electron HELLO/PING server C qua TLS.
2. **Tài khoản:** T07–T08 — login/logout/resume và profile thật.
3. **Một người làm bài:** T09–T11, T15.1 và UI tối thiểu T14 — luyện tập hoàn chỉnh, đọc lại được bài sau reconnect.
4. **Nhiều người:** T12–T14 — phòng thi hoàn chỉnh, event và reconnect.
5. **Lịch sử và hoàn thiện:** T15.2–T16 — UI kết quả/biểu đồ, kiểm thử tải và hướng dẫn chạy.

Không cần hoàn thiện giao diện đẹp ở mốc đầu. Mỗi PR nên có một hành vi thử được, interface cần thiết và kiểm thử tương ứng; tránh một PR chứa toàn bộ server hoặc toàn bộ client.
