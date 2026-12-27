# Quy ước API server

Áp dụng cho các header trong thư mục này. Hành vi nghiệp vụ và mã lỗi từng action theo [protocol.md](../../docs/protocol.md); người phụ trách theo [kế hoạch triển khai](../../docs/implementation-plan.md).

## Phân chia header

| Phạm vi | Header | Người phụ trách |
| --- | --- | --- |
| Tài khoản, phiên và quyền | `auth.h`, `users.h`, `password.h`, `session.h`, `permissions.h` | Việt |
| Luyện tập, đọc lựa chọn và lịch sử | `practice.h`, `answer_reader.h`, `history.h` | Việt |
| Codec và DTO dùng chung | `protocol.h`, `models.h`, `errors.h`, `events.h`, `content.h` | Việt; Quân phối hợp dùng model |
| Danh mục cấu hình, bộ ghép/lưu snapshot và cấp media dùng chung | `questions.h`, `exam_plan.h`, `assets.h` | Quân; Việt gọi lại cho luyện tập và tải/hiển thị phía client |
| Làm bài và phòng thi | `exam.h`, `rooms.h` | Quân |
| Hạ tầng server | `net.h`, `router.h`, `config.h`, `logger.h`, `clock.h`, `service_context.h`, `database.h` | Quân |
| Admin quản lý ngân hàng | `question_bank.h` | Việt — đã khai báo DTO/hàm; nghiệp vụ T09.2.2–T09.2.8 |

Contract admin gồm 15 API ở [protocol.md — API admin](../../docs/protocol.md#74-admin-quản-lý-ngân-hàng-câu-hỏi). Tên lệnh nằm cùng 29 lệnh gốc trong `NQ_ACTIONS`/`ProtocolAction` ở `protocol.h`; helper nhận diện/đổi tên hỗ trợ đủ 44 lệnh. Chữ ký handler admin vẫn ở `question_bank.h`. Kiểu TypeScript dùng chung tại `client/src/shared/`: DTO trong `models.ts`, request/response chung trong `protocol.ts`, API Preload trong `desktop.ts` và kiểu lời gọi trong `ipc.ts`. Header, hàm free và chữ ký handler đã có; codec kiểm tra payload runtime ở T03, đăng ký route và nghiệp vụ admin tiếp tục ở T09.2.2–T09.2.8. Chỉ đăng ký route khi có handler thực tế. `ServiceContext.bank_uploads` là registry upload của Việt, được app của Quân quản lý vòng đời khi tích hợp module.

`NQ_BANK_UPLOAD_DEFAULT_LIMITS` là mặc định để tạo registry: 100 MiB/file (104857600 byte), chờ 120 giây từ BEGIN/chunk hợp lệ gần nhất, tối đa 2 upload đồng thời toàn server. Chunk tối đa 49152 byte trước base64. Server ghi vào tệp tạm, dọn khi hủy/hết hạn; không giữ cả file trong RAM. Đây là giới hạn tài nguyên có thể điều chỉnh, không phải schema DB hoặc giới hạn frame.

`questions.h` phục vụ cấu hình và chuẩn bị đề, không chứa CRUD dành cho admin. Hai handler danh mục LIST_TOPICS/LIST_QUESTION_TYPES và GET_ASSET phía server thuộc Quân; mọi API client/UI vẫn thuộc Việt. Mục 15 là admin quản lý kho, bao gồm nội dung/media khi biên tập; việc cấp media bài thi qua assets.h thuộc Quân.

Các header DTO do Việt giữ chỉ định nghĩa kiểu dữ liệu và helper bộ nhớ dùng chung; Quân dùng chúng trong nghiệp vụ exam/assets và event bus. Việt viết kiểm tra phiên/quyền, Quân gọi lại rồi thực hiện thao tác socket hoặc nghiệp vụ thuộc module mình. Lịch sử/đọc lựa chọn của Việt dùng logic quá hạn do Quân cung cấp.

## Comment

T07 của Việt đã triển khai sáu handler tài khoản và các API `auth.h`, `users.h`, `password.h`, `session.h`, `permissions.h`; xem [bàn giao T07](../../docs/implementation-plan.md#bàn-giao-t07--phần-authsessionquyền-của-việt). App/router/net/event bus của Quân còn phải tạo/hủy registry, đăng ký route, xác minh phiên và xử lý SESSION_ENDED theo key ngay cả khi binding đã mất quyền. Chưa coi là auth TCP chạy đầy đủ chỉ vì module đã build. Phần T07 không sửa schema v6 hoặc API nghiệp vụ thi/phòng.

- Đầu mỗi `.h` giữ tên file, người phụ trách, người phối hợp nếu có và tổng quan ngắn.
- Viết bằng tiếng Việt, giữ nguyên tên hàm, kiểu và mã lỗi.
- Khi triển khai, tài liệu từng hàm dùng Doxygen `/** ... */`, mô tả `@param`, `@return` và điều riêng của hàm. Không lặp lại quy ước chung dưới đây.

## Dữ liệu và bộ nhớ

- Đầu vào là dữ liệu mượn trong lời gọi; không giữ lại con trỏ request/JSON/buffer của bên gọi. Con trỏ là bắt buộc trừ khi API cho phép rỗng.
- `StringView` mượn chuỗi UTF-8, không có NUL ẩn; `length` tính theo byte. `OwnedString` sở hữu bộ nhớ malloc và có NUL kết thúc ngoài `length`; `OwnedBytes` sở hữu buffer byte.
- Bên gọi khởi tạo đầu ra bằng `{0}`, không ghi đè kết quả chưa giải phóng. `APP_OK` chuyển quyền sở hữu kết quả cho bên gọi; lỗi vẫn phải để đầu ra giải phóng an toàn.
- Dùng hàm `*_free`/`*_clear` tương ứng; chấp nhận NULL/object rỗng, giải phóng dữ liệu lồng nhau rồi đặt về 0. Token/hash do module sở hữu được xóa bằng hàm clear tương ứng.
- Kết nối từ `database_open` thuộc bên gọi, đóng bằng `sqlite3_close`.
- Không trả con trỏ vào SQLite statement đã finalize hoặc cây JSON request. Kết quả phải độc lập với đầu vào.
- ID, số lượng, revision và timestamp dùng số nguyên trong miền an toàn JavaScript; thời gian UTC tính theo giây. Đồng hồ đơn điệu tính theo mili giây để đo timeout; API clock trả -1 khi lỗi, không lưu/gửi giá trị đó.
- `NullableInt.has_value=false`, `LEVEL_NONE`, `SUBMIT_NONE` hoặc chuỗi nullable có `data=NULL` biểu diễn giá trị không có. `has_result` xác định có kết quả hay chưa.
- `difficulty_quotas[0..4]` ứng với mức 1..5 trong SELECT_TOTAL; `type_quotas` dùng cho SELECT_BY_TYPE. Request JLPT bỏ thời lượng, response cấu hình đã chuẩn hóa có thời lượng.

## Transaction, lỗi và sự kiện

- Repository/helper có hậu tố `_tx` dùng transaction do bên gọi mở; không tự BEGIN/COMMIT/ROLLBACK. Truy vấn dùng transaction đọc, thao tác thay đổi dùng transaction ghi.
- Hàm dịch vụ điều phối tự quản lý transaction; không gọi lồng một dịch vụ khác cũng mở transaction. Khi đã mở transaction, dùng phiên bản `_tx` nếu có.
- Các dịch vụ đọc liên quan thời gian bài thi (`service_get_exam_answers`, `service_list_my_exams`, `service_get_history`, `service_exam_get_asset`) cũng nhận EventBatch đầu ra: khi gọi logic hoàn tất quá hạn của Quân, dùng transaction ghi rồi trả sự kiện sau commit. Repository đọc vẫn dùng snapshot của caller. Thao tác bị từ chối rollback cả sự kiện tạm. Khi request T10 trả EXAM_EXPIRED, server hoàn tất timeout bằng transaction riêng và chỉ trả sự kiện của lần hoàn tất đã commit. Timer tiếp tục xử lý các đề tới hạn.
- `database_begin_read` dùng DEFERRED, snapshot bắt đầu ở lần đọc đầu tiên. BEGIN lồng hoặc COMMIT khi chưa có transaction trả INVALID_STATE; BUSY/LOCKED trả SERVER_BUSY; lỗi DB khác trả INTERNAL_ERROR. COMMIT lỗi phải rollback; rollback lặp lại an toàn khi SQLite đã tự rollback.
- Mỗi đầu ra EventBatch phải rỗng trước lời gọi. Sự kiện từ `_tx` là tạm thời; rollback thì hủy toàn bộ batch. Dịch vụ chỉ trả sự kiện sau commit thành công; bên gọi xếp response trước sự kiện của thao tác đó rồi mới phát.
- Lỗi gửi sự kiện sau commit không làm rollback hoặc gửi lại thao tác ghi. Bên gọi luôn giải phóng batch sau khi dùng.
- `APP_OK` là mã nội bộ, không phải error.code trên mạng; mã không nhận diện được ánh xạ sang INTERNAL_ERROR. Thông báo lỗi dùng chuỗi tĩnh, không chứa SQL hoặc dữ liệu xác thực.
- `protocol_parse_request` là ngoại lệ cho đầu ra chưa đầy đủ: có thể giữ id/action hợp lệ khi trả lỗi để ghép phản hồi; vẫn phải free. `must_close` quyết định đóng kết nối. Build tạo kết quả độc lập; encode trả JSON UTF-8, frame_encode thêm header.

## Context và dữ liệu công khai

- App sở hữu DB/config/logger/session registry; các context mượn chúng. RequestContext là snapshot do server tạo, gồm key kết nối và định danh phiên/user; không lấy danh tính hoặc role từ payload.
- Khi chưa gắn phiên, session_id và user_id bằng 0. Mỗi thao tác cần quyền kiểm tra lại phiên và liên kết ID + generation; role đọc từ DB, admin không tự vượt quyền sở hữu/thành viên.
- Session không giữ con trỏ socket. Net gỡ liên kết khi mất kết nối, không thu hồi token trong DB; đóng socket và cập nhật snapshot sau auth thuộc tầng net.
- ContentDocument giữ JSON document đã kiểm tra; bộ mã hóa nhúng thành object. Snapshot trong ExamPlan là nội bộ, có thể chứa đáp án; API phần thi chỉ xuất trường công khai, không trả đáp án đúng, bản chép lời hoặc storage_key.
- Tầng net sao chép frame vào hàng đợi; buffer truyền vào chỉ được mượn. IO_WANT_READ/WRITE có thể xuất hiện ở cả đọc/ghi/bắt tay; count chỉ có ý nghĩa với IO_OK.
- `asset_read_chunk` nhận media_root và AssetAccess nội bộ, trả AssetChunkData không phụ thuộc đề. Bên gọi kiểm tra quyền trước khi đọc và tạo response thi/admin tương ứng; đường dẫn storage_key luôn được giải quyết an toàn bên trong media_root.
