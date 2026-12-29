# Kế hoạch triển khai NihonQuiz V1

## Điều chỉnh form đọc và độ khó hiện tại

Đọc ngắn: phân loại bốn ô ở đầu, nhập trực tiếp đoạn đọc/câu hỏi/đáp án; bỏ khối Đoạn đọc dùng chung. Các dạng đọc đều đặt ô chữ trước nút ảnh tùy chọn; thêm đoạn đọc là thao tác chính. Form nhóm đặt độ khó nhóm cùng hàng với ba bộ chọn phân loại, không còn hàng riêng. Bàn giao và regression tại [development.md](development.md#bàn-giao-đọc-ngắn-trực-tiếp-và-hàng-phân-loại-bốn-cột). Các mô tả vị trí control cũ bên dưới được thay thế bởi mục này.

## Quy tắc hiện tại: một điểm tạo, form theo dạng

Một nút **Thêm câu hỏi**, tự chọn đơn/nhóm sau khi chọn cấp/chủ đề/dạng. Đọc ngắn đơn; đọc vừa/dài/tra cứu nhóm; ngữ pháp văn bản/nghe tổng hợp nhóm. Bảng đủ 21 dạng và giới hạn cấp đọc dài ở [bank-authoring-units.md](bank-authoring-units.md). Các mô tả bố cục cũ phía dưới là lịch sử. Giữ DB/protocol/catalog ghép đề và dữ liệu cũ.

### Điều chỉnh UX: sáu dạng nghe soạn từng câu

Đã thay luồng tạo nghe theo nhóm bằng form một câu với audio/tranh, lựa chọn và độ khó riêng; không có audio chung/thêm câu/độ khó nhóm trong form mới. Giữ aggregate/catalog/schema/protocol hiện tại và toàn bộ nhóm nghe cũ; không sửa player/chọn đề của Quân. Regression model và Electron mới `bank-listening-question.cjs`; cập nhật hồi quy 21 dạng. Bàn giao tại [development.md](development.md#bàn-giao-soạn-nghe-từng-câu).

### Tiến độ bổ sung: hoàn thiện bốn mẫu nhóm tối giản

Đã triển khai ngữ pháp trong văn bản, sáu biến thể đọc, ba dạng nghe chữ/ảnh và ba dạng nghe số theo tinh thần mẫu text/★: textarea trực tiếp, media/bảng tại chỗ, không furigana hay công cụ định dạng lặp. Nhóm đồng nhất phân loại một lần, từng câu có độ khó riêng; chèn ô trống tự liên kết/tạo câu và chọn câu bằng chip. Mọi mẫu có Lưu nháp / Lưu và sử dụng với xác thực/focus lỗi. Dữ liệu cũ khác phân loại, ID/target/media/bảng và lựa chọn dư được giữ. Đổi dạng nhóm mới có nội dung cần xác nhận; form đã lưu không bị reset.

Bốn mẫu này đã hoàn thành đợt đơn giản hóa UX; các ghi chú “còn lại/tiếp theo” trong mục lịch sử bên dưới đã được thay thế. Regression model mới `group-authoring.test.cjs`, Electron `bank-group-editors.cjs`, hồi quy 21 dạng `bank-authoring.cjs`. Bàn giao/lệnh chạy tại [development.md](development.md#bàn-giao-bốn-mẫu-nhóm-còn-lại). Chỉ Renderer/model/tests/docs và scripts; giữ DB/schema/protocol/Main/net/server/phần Quân, không seed DB người dùng.

### Tiến độ bổ sung: nội dung tối giản, bỏ furigana

Đã bỏ panel/tab định dạng ở text/★ và nút định dạng hướng dẫn; bỏ tạo ruby/cách đọc trên editor chung, gỡ QuestionFormatting/DocumentFormatting. Ruby cũ render chữ gốc và giữ reading/ID trong dữ liệu khi sửa/lưu. Tài liệu legacy phức tạp có editor thu gọn chỉ khi cần; media đọc/nghe và DB/protocol/Main/net/server/phần Quân không đổi. Regression model/render và các suite Electron đã cập nhật theo form tối giản. Chi tiết [bàn giao](development.md#bàn-giao-nội-dung-tối-giản-không-furigana).

### Tiến độ bổ sung: reset mẫu mới khi đổi dạng

Form tạo mới chưa có ID hỏi xác nhận trước khi bỏ nội dung đã nhập; chấp nhận thì reset prompt/lựa chọn/target/đáp án và trạng thái editor theo mẫu mới. Aggregate một câu reset cả tài liệu chung, nhóm nhiều câu chỉ reset câu hiện tại. Hủy/Escape giữ nguyên, không ghi DB; bản ghi đã lưu không tự bị xóa khi đổi dạng. Có 4 test model và suite Electron `test:bank:new-type:electron`, cập nhật regression phân loại/hướng dẫn. Chỉ renderer/tests/docs, giữ DB/protocol/phần Quân. Chi tiết tại [development.md](development.md#bàn-giao-đổi-dạng-khi-tạo-mới).

### Tiến độ bổ sung: định dạng gọn và preview ★ liền dòng

Đã thay phần Nâng cao dài bằng Định dạng và sắp xếp theo tab một mục mỗi lần, thêm/sửa/bỏ ruby trực tiếp, cây bố cục cũ thu riêng và label menu ngắn. Bỏ nút chuyển nhóm/đơn cuối trang. Render paragraph chỉ chứa bốn slot inline trong prompt ★, giữ ngắt dòng thật và bố cục dữ liệu cũ. Có regression ruby/render + Electron đo vị trí text, thêm reading/lưu/F5/tab/reorder và không có nút chuyển form. Chỉ renderer/tests/docs, giữ DB/schema/protocol/Main/net/server/phần Quân. Bàn giao tại [development.md](development.md#bàn-giao-định-dạng-và-preview-câu-hỏi).

### Tiến độ bổ sung: thu gọn hướng dẫn câu đơn

Đã thay khối bổ sung/nâng cao chung bằng hướng dẫn tùy chọn gọn; định dạng chỉ mở khi yêu cầu. Câu đơn mới không có ngữ liệu chung rỗng, stimuli cũ và transcript có mục riêng để giữ/sửa. Nút chuyển form nhóm/đơn cuối trang đã bỏ theo yêu cầu mới nhất; không thay selection_unit, câu hỏi/đáp án/ngữ liệu hay tự ghi DB. Nhóm đọc/nghe/ngữ pháp đoạn văn giữ đầy đủ ngữ liệu chung theo catalog. Có regression Electron `bank-instructions.cjs`, cập nhật suite ngân hàng tổng thể và [bàn giao](development.md#bàn-giao-hướng-dẫn-ngữ-liệu-và-chuyển-nhóm). Lượt này chỉ renderer/tests/docs; giữ DB/schema/protocol/Main/net/server và phần Quân.

### Tiến độ bổ sung: mẫu sắp xếp câu ★

Đã triển khai mẫu `sentence_composition`: đầu/cuối câu tùy chọn, bốn vị trí ★ tự chuẩn bị, bốn ô mảnh câu/radio; không phải tạo cây node/ID/target thủ công. Câu đơn dùng Lưu nháp / Lưu và sử dụng. Nâng cao chứa định dạng/nội dung cũ/sắp xếp, thao tác cắt dữ liệu có xác nhận. Giữ slot/ID/reading/wrapper và mảnh cũ; câu sai mẫu không bị tự thay thế. Không thêm thứ tự lời giải ngoài protocol chỉ lưu đáp án tại ★. Các mẫu text/đoạn văn/đọc/nghe giữ đúng phạm vi đã có; bốn mẫu sau vẫn còn đợt đơn giản hóa UX riêng.

Regression mới tại `composition.test.cjs` và `bank-composition.cjs`, kèm hồi quy mẫu text/21 dạng. Bàn giao/lệnh chạy ở [development.md](development.md#bàn-giao-mẫu-sắp-xếp-câu-). Lượt này chỉ renderer/model/tests/docs, không sửa DB/schema/protocol/Main/net/server hoặc phần Quân; không seed DB người dùng.

### Tiến độ bổ sung: mẫu câu chữ thông thường

Đã triển khai form gọn cho 7 dạng text theo catalog và custom: textarea câu hỏi, phương án A–D/radio, đánh dấu từ/chèn ô trống trực tiếp, Nâng cao chỉ mở khi cần. Giữ ruby/ID/target/paragraph và toàn bộ rich content cũ; bổ sung ô thiếu nhưng không tự cắt nội dung. Câu đơn mẫu text có Lưu nháp / Lưu và sử dụng cuối trang với kiểm tra/focus lỗi; các family ★, ngữ pháp đoạn văn, đọc và nghe giữ luồng hiện có. Chưa tính các family này đã hoàn tất đợt đơn giản hóa UX tiếp theo.

Regression tại `simple-text.test.cjs` (8 ca model) và `bank-simple-text.cjs` (Electron → Main → C TLS/DB tạm), cùng các suite ngân hàng/21 dạng/phân loại/phiên bản hiện có. Bàn giao và lệnh chạy tại [development.md](development.md#bàn-giao-mẫu-câu-chữ-thông-thường), kế hoạch tại [bank-authoring-ux-plan.md](bank-authoring-ux-plan.md). Lượt này chỉ renderer/model/tests/docs, không đổi DB/schema/protocol hoặc Main/net/server/phần Quân; không seed lại DB người dùng.

Kế hoạch này chia công việc từ [protocol.md](protocol.md) theo module và người phụ trách trong [bảng phân công](PhanCongNhiemVu.md). Tên file/hàm dưới đây là API đề xuất để hai người thống nhất trước khi code, không phải danh sách hàm đã tồn tại. Helper nội bộ có thể bổ sung khi cần; hành vi giao thức phải giữ đúng protocol.

Mục tiêu đầu tiên: Electron gọi được HELLO/PING tới server C. Mục tiêu tiếp theo: một người luyện tập trọn bài, rồi mới mở rộng sang phòng nhiều người. Chưa triển khai quản lý ngân hàng qua giao diện hoặc xem đáp án đúng sau thi.

## Quy tắc dùng chung

- Quy ước API và comment header ghi tập trung tại [server/include/README.md](../server/include/README.md). Header hiện chỉ giữ người phụ trách và tổng quan đầu file; tài liệu từng hàm sẽ bổ sung bằng Doxygen khi triển khai. Chỉ dẫn TypeScript như `// @ts-expect-error` giữ cú pháp compiler yêu cầu.
- Server: `handler` đọc/kiểm tra JSON và tạo response; `service` xử lý nghiệp vụ/quyền; `repository` dùng SQL có tham số. Router không chứa SQL. Service không đọc/ghi socket hoặc phụ thuộc kiểu JSON của thư viện.
- Client: Main giữ socket, request đang chờ và token; Preload cung cấp API cụ thể; Renderer nhận dữ liệu đã loại token. Không expose API gửi action tùy ý hoặc đọc token cho Renderer.
- Các file page phía client đặt tên theo `camelCase`. Kế hoạch chỉ mô tả page phục vụ chức năng nào, không ấn định tên file hoặc tên component page cụ thể.
- `ServiceResult<T>`/`AppError` dưới đây là ký hiệu mô tả kết quả, không phải cú pháp generic của C. Khi viết header C, dùng mã trả về và con trỏ output tương ứng.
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
| T09.1 | Quân | T01, T07 | Danh mục phục vụ cấu hình và bộ chọn/ghép/lưu snapshot đề dùng chung |
| T09.2 | Việt | T07 và đặc tả quản trị; UI dùng T06, preview dùng helper media T10 | Admin DB v6: đã có contract, danh mục và đọc nhóm; các bước ghi/media/UI còn lại không chặn T11/T12 |
| T10 | Quân: làm/nộp/chấm và cấp media server; Việt: đọc lựa chọn cá nhân | T01, T07 | Nghiệp vụ dùng chung, GET_ASSET server và ranh giới hàm ghi rõ bên dưới |
| T11 | Việt; Quân cung cấp API dùng chung T09.1/T10 | T09.1, T10 | Luyện tập end-to-end |
| T12 | Quân | T07, T09.1, T10 | Phòng thi server và event; không phải chờ UI/luyện tập/admin của Việt |
| T13 | Việt | T08, T12 | UI danh sách/phòng chờ |
| T14 | Việt | T06, T08, T10, T11, T15.1 | UI làm bài, media và phục hồi |
| T15 | Việt; API kết quả phòng do Quân ở T12 | T15.1: T07, T10; T15.2: T12, T14, T15.1 | API đọc bài/lịch sử làm sớm; UI kết quả/biểu đồ làm sau |
| T16 | Hai người | Các task thi/luyện tập; admin có nghiệm thu riêng T09.2.8 | Kiểm thử tích hợp và tải |

T09.1 và phần lõi/media server T10 đều do Quân phụ trách, có thể triển khai độc lập sau T01 rồi bàn giao cho Việt. Việt có thể làm T08 và phần đọc lựa chọn cá nhân của T10 trong lúc chờ. Không đợi hoàn thành phòng thi mới bàn giao chọn đề, lưu đáp án và chấm điểm. T14 có thể bắt đầu với luyện tập khi T11 chạy được. T09.2 thuộc admin, không phải điều kiện để chạy bộ ghép với ngân hàng hiện có.

Thứ tự bàn giao nghiệp vụ: **Quân hoàn thành bộ ghép T09.1 và lõi làm bài T10 → Việt gọi lại trong T11 luyện tập**. Phần bàn giao gồm kiểm tra cấu hình/kho, chọn nhóm, dựng phần thi, lưu snapshot, bắt đầu, đọc trạng thái, lưu/đổi/xóa đáp án, nộp/chấm, khóa bài và hoàn tất khi hết giờ. Quân kiểm thử bằng DB/dữ liệu thử; Việt điều phối START_PRACTICE và UI, không viết lại bộ ghép hoặc lõi làm bài.

T12 là **lớp quản lý phòng**: tạo/vào/rời phòng, thành viên, chủ phòng, bắt đầu/đóng phòng và kết quả phòng. T12 gọi bộ ghép T09.1 và lõi T10 của Quân. Sau khi bàn giao các API đó, Quân làm T12 trong lúc Việt tích hợp T11; hai bên không viết hai bộ ghép riêng.

T15 chia hai phần để không tạo phụ thuộc ngầm: **T15.1 là API đọc các lượt/lịch sử cá nhân**, làm ngay khi T07/T10 sẵn sàng, trước phục hồi bài ở T14; **T15.2 là UI kết quả/lịch sử/biểu đồ**. T08 chỉ hoàn tất xác thực lại, chưa được coi là đã hoàn tất phục hồi màn hình thi. T12 và T11 có thể triển khai song song khi T09.1/T10 đã cung cấp API cần dùng.

### Đối chiếu với 17 mục phân công gốc

Bảng phân công đã làm rõ theo yêu cầu: mục 15 là Việt làm admin quản lý kho; bộ chọn/ghép đề dùng chung thuộc Quân ở mục 7/10. Task dưới đây chia nhỏ và sắp thứ tự, giữ nguyên điểm từng mục. Việc Việt gọi bộ ghép từ luyện tập không chuyển quyền sở hữu bộ ghép.

| Mục gốc | Chủ sở hữu và ranh giới | Task thực hiện |
| --- | --- | --- |
| 1. Xử lý truyền dòng | Việt viết codec C/Node; Quân tích hợp codec vào server I/O | T03, T05; tích hợp ở T04 |
| 2. Socket server | Quân viết accept/recv/send/select, buffer/queue/kết nối và router; interface protocol phối hợp Việt | T01, T04 |
| 3. Tài khoản | Việt làm nghiệp vụ C, request/IPC và UI | T07–T08 |
| 4. Phiên đăng nhập | Việt làm token, resume, logout và client reconnect; Quân gọi detach/check từ vòng socket | T07–T08; tích hợp T04 |
| 5. Quyền | Việt viết hàm kiểm tra dùng chung; Quân gọi tại các service phòng/làm bài | T07; sử dụng ở T10, T12 |
| 6. Luyện tập | Việt nhận cấu hình, tạo lượt và điều phối START_PRACTICE/UI; gọi bộ ghép và lõi làm bài của Quân | T11, T14; dùng T09.1/T10 |
| 7. Tạo phòng | Quân làm CREATE_ROOM và bộ kiểm tra cấu hình/kho, chọn/ghép đề dùng chung; UI do Việt | T09.1, T12; T13 |
| 8. Danh sách phòng | Quân làm API server/event; Việt làm UI/cập nhật danh sách | T12–T13 |
| 9. Tham gia phòng | Quân làm membership/server; Việt làm giao diện và request | T12–T13 |
| 10. Bắt đầu/kết thúc phòng | Quân điều phối quyền, deadline, ghép/lưu snapshot, phát đề và cấp media qua GET_ASSET; Việt tải/hiển thị media phía client | T09.1, T12, phần thời gian/phát đề/media server T10; T13–T14 |
| 11. Đổi đáp án | Quân viết hàm lưu/đổi/xóa đáp án dùng chung; Việt viết API client/UI | T10, T14 |
| 12. Nộp/chấm | Quân viết nghiệp vụ nộp/chấm/timeout; Việt tích hợp luyện tập, UI và lịch sử | T10, tích hợp T11, T14–T15 |
| 13. Kết quả phòng | Quân viết truy vấn/service/handler GET_ROOM_RESULTS; Việt chỉ gọi và hiển thị | T12; UI T15 |
| 14. Log | Quân viết logger; cả hai gọi logger trong phần mình | T02; tích hợp các task nghiệp vụ |
| 15. Admin quản lý kho | Việt làm API/UI admin quản lý ngân hàng theo DB v6; bộ ghép thuộc Quân | T09.2.1–T09.2.8 |
| 16. Lưu trữ/lịch sử/đồ thị | Việt tích hợp lưu trữ, đọc lựa chọn/lịch sử và đồ thị; Quân viết lưu snapshot, ghi đáp án, nộp/chấm và lưu kết quả dùng chung | Phần đọc T10, T11, T15; dùng T09.1 và lõi T10 |
| 17. Toàn bộ UI | Việt sở hữu Electron Main/Preload/Renderer, TCP client, IPC và các màn hình, kể cả admin | T05–T06, T08, T11, T13–T15; UI admin T09.2 |

T00/T01/T16 là việc nền, không phải chức năng tính điểm mới. T09.2 có task riêng cho mục 15, chưa triển khai và không chặn các luồng thi/luyện tập; bộ ghép T09.1 không thay thế mục 15. Xem đáp án đúng sau thi dành cho người thi vẫn chưa nằm trong protocol hiện tại; quyền quản trị đáp án trong ngân hàng thuộc T09.2.

## T00 — Chuẩn bị môi trường và DB v6

**Phụ trách:** mỗi người chuẩn bị WSL/toolchain trên máy mình; Việt chuẩn bị thêm client Windows. Quân giữ Makefile server, Việt cung cấp yêu cầu thư viện JSON/auth và giữ dependency client.

- [x] DB v6 đã merge, không viết lại schema/migration.
- [x] Cài GCC/Make, pkg-config, Python và thư viện SQLite, Jansson, OpenSSL, libsodium trong WSL trên máy hiện tại.
- [x] Chốt Jansson >=2.14 cho JSON, OpenSSL >=3.0 cho TLS, libsodium >=1.0.18 cho Argon2id/token; Makefile lấy cờ include/link qua pkg-config.
- [x] Tạo DB v6 bằng script có sẵn, build và chạy executable C mở DB; 16 test DB pass. Đường nâng v5 → v6 đã được kiểm tra giữ nguyên dữ liệu/lịch sử.
- [x] Client Windows cài theo lockfile và typecheck/build thành công.
- [x] Ghi lệnh cài/build/chạy ngắn gọn trong [development.md](development.md); mỗi thành viên khác tự kiểm tra máy mình.

**Sản phẩm:** Makefile link đúng thư viện, DB v6 mở được và hai phía build được. Dùng trực tiếp init_db.py, make, make run và npm; không cần launcher, script kiểm tra môi trường riêng hoặc file .env cho bước này.

**Để đúng task:** struct/header và quy tắc bộ nhớ/transaction làm ở T01; cấu hình server ở T02; cấu hình kết nối client ở T05; chứng chỉ và TLS transport ở T04/T05; băm mật khẩu/session ở T07. T00 chọn/cài thư viện nhưng không viết sớm các phần nghiệp vụ đó.

**Xong khi:** một checkout mới tạo được DB v6 và chạy server kiểm tra DB theo README, client build được. Trên máy hiện tại đã kiểm chứng ngày 01/12/2026.

## T01 — Kiểu dữ liệu và interface chung

**File đề xuất:** `server/include/models.h`, `errors.h`, `protocol.h`, `service_context.h`; `client/src/shared/protocol.ts`, `models.ts`, `errors.ts`.

Chốt file trước khi viết, tránh câu “hai người cùng làm” dẫn đến không ai nhận:

| File/nhóm file | Người giữ/viết chính | Người review hoặc sử dụng |
| --- | --- | --- |
| `server/include/protocol.h`, protocol model/validator | Việt | Quân dùng khi tích hợp router/socket |
| `server/include/auth.h`, `users.h`, `password.h`, `session.h`, `permissions.h` | Việt | Quân gọi từ net/rooms/exam |
| `server/include/questions.h`, `exam_plan.h`, `assets.h` | Quân | Việt gọi danh mục/cấu hình, bộ ghép từ practice và GET_ASSET từ client |
| `server/include/practice.h`, `history.h`, `answer_reader.h` | Việt | Gọi lại bộ ghép và lõi làm bài của Quân |
| `server/include/question_bank.h` — DTO/API admin | Việt | Quân dùng dữ liệu ngân hàng hợp lệ cho bộ ghép; [API admin tại mục 7.4](protocol.md#74-admin-quản-lý-ngân-hàng-câu-hỏi) |
| `server/include/net.h`, `router.h`, `logger.h`, `config.h`, `clock.h` | Quân | Việt dùng qua context/interface |
| `server/include/exam.h`, `rooms.h` | Quân | Việt gọi từ practice/client integration |
| `server/include/models.h`, `errors.h`, `events.h`, `content.h` | Việt giữ định nghĩa dùng chung | Hai người review, Quân dùng trong bộ ghép/rooms/exam |
| `server/include/service_context.h`, tiện ích transaction ở `database.h/.c` | Quân giữ file | Hai người thống nhất lifecycle, Việt dùng ở service của mình |
| Toàn bộ `client/src/shared/*.ts`, IPC DTO | Việt | Đối chiếu protocol và header C |

Người giữ `models.h`/`content.h`/`events.h` phụ trách định nghĩa DTO và helper bộ nhớ dùng chung. Nghiệp vụ đọc/phát đề, cấp media và phát sự kiện vẫn do Quân viết ở module tương ứng. `src/common/models.c` tập trung helper giải phóng của T01; mỗi người bổ sung helper cho model module mình qua người giữ file chung, giữ một định nghĩa duy nhất.

Tên file có thể gom lại nếu module nhỏ, nhưng không đổi người chịu trách nhiệm chức năng. Không mặc định đưa mọi struct vào models.h hoặc để hai bên tạo hai định nghĩa ExamState khác nhau.

- [x] Định nghĩa `User`, `SessionInfo`, `ExamConfig`, `ExamState`, `RoomSummary`, `Result`, `Section`, các trang dữ liệu và enum từ protocol. Không dùng một struct khổng lồ cho mọi module.
- [x] Định nghĩa `ProtocolRequest`, `ProtocolResponse`, `ProtocolEvent`, `DomainEvent`, `AppError`.
- [x] Chốt `RequestContext`: connection ID/generation, tài khoản/phiên hiện tại; không để handler tin user_id từ payload.
- [x] Chốt kiểu `ExamPlan`, `AnswerPage`, `GroupPage`, `EventBatch` để module questions/exam/rooms/practice gọi nhau.

| Hàm | Việc cần làm |
| --- | --- |
| `app_error_code_string(code)` | Đổi mã lỗi nội bộ sang mã protocol ổn định |
| `validate_safe_integer(value, min, max)` | Kiểm tra miền số và không ép kiểu |
| `validate_pagination(limit, offset, out)` | Áp mặc định khi bỏ trường, từ chối giá trị sai |
| `database_begin_immediate(db)` / `database_begin_read(db)` | Mở transaction ghi/đọc cho service điều phối; không lồng transaction |
| `database_commit(db)` / `database_rollback(db)` | Kết thúc transaction; rollback khi lỗi và không phát event |
| `models_*_free(result)` | Giải phóng các kết quả có chuỗi/mảng cấp phát |

Header chốt chữ ký, mã trả về và kiểu đầu ra của các API. Quy ước bộ nhớ, transaction và sự kiện áp dụng theo [README của include](../server/include/README.md), không lặp lại cạnh mỗi nhóm hàm. Những điều riêng của từng hàm sẽ ghi bằng Doxygen khi triển khai. `models_*_free` là ký hiệu nhóm; mỗi model sở hữu bộ nhớ có hàm free cụ thể.

- [x] Các interface cần chốt sớm: codec ↔ net, router ↔ handler, auth/session ↔ net, permissions ↔ rooms/exam, chọn đề/snapshot ↔ rooms/practice, exam start/submit ↔ practice, metadata/result ↔ history/asset.
- [x] Compile một chương trình kiểm tra include các header C, build helper `.c` đã khai báo và chạy TypeScript typecheck. Không ghi nhận T01 xong chỉ vì đã viết mô tả trong MD.
- [x] Phần implementation nghiệp vụ còn để T03/T07/T09.1/T09.2/T10/T12; T01 chỉ viết type/header/helper. Contract admin T09.2.1 đã gộp vào danh sách action và request/response chung; chưa đăng ký route.

**Xong khi:** header C có chữ ký thật được hai người đồng ý, quy ước API chung được ghi tập trung, helper chung compile được; TypeScript typecheck được các payload và IPC không đưa token cho Renderer.

### Bàn giao T01 — cả hai phần

Cả hai phần T01 đã được triển khai trên nhánh `chore/t01-interfaces` theo yêu cầu làm tiếp phần Quân. Bảng phân công chủ sở hữu module ở trên giữ nguyên. Các chữ ký cụ thể trong header là API để triển khai tiếp; tên hàm ở các bảng task phía dưới vẫn là mô tả ban đầu. Ví dụ, helper được ghép trong transaction dùng hậu tố `_tx`; decoder dùng `create/destroy` vì kiểu được giữ opaque. Chưa có xác nhận review trực tiếp của Quân; checklist dưới đây ghi nhận sản phẩm code và kiểm tra kỹ thuật.

- [x] Model C và TypeScript cho cấu hình, tài khoản/role/phiên, phòng, bài làm, nội dung/media, kết quả và phân trang; `AnswerPage` luôn có revision. `GroupPage` C tương ứng `SectionPage` trên wire.
- [x] Envelope request/response/event cho 42 action (29 gốc + 15 admin), 30 mã lỗi, 8 event và batch sự kiện nội bộ. `NQ_ACTIONS`/`ProtocolAction` và helper nhận diện tên C bao gồm đủ 44 lệnh; TypeScript dùng chung Action/RequestPayloads/ResponsePayloads/RequestMessage/ResponseMessage. `protocol.h` khai báo 10 handler gốc của Việt; hai handler danh mục và GET_ASSET thuộc Quân. Chữ ký 15 handler admin vẫn trong `question_bank.h`, hành vi tại mục 7.4 của protocol; chưa đăng ký route.
- [x] Header của Việt cho auth/user repository, password/session/permissions, practice, đọc lựa chọn, lịch sử và DTO dùng chung; áp dụng quy ước API chung trong README của include.
- [x] Helper thực thi: đổi tên action/lỗi/dạng câu hỏi; kiểm tra safe integer, trường JSON số nguyên và phân trang; free kết quả lồng nhau và xóa token/hash khỏi buffer do helper sở hữu.
- [x] DTO và tên kênh IPC. `PlannedDesktopAPI` mô tả các phương thức sẽ nối vào Preload ở task sau; `DesktopAPI` hiện tại vẫn chỉ có phương thức đã thực thi. Login trả `User` cho Renderer; không có phương thức lấy token, resume hoặc gửi action tùy ý.
- [x] C compile/link và test helper; ASan/UBSan; TypeScript kiểm tra cả payload hợp lệ và payload phải bị từ chối; client build và 16 test schema hiện tại đều pass.

**Phần T01 do Quân phụ trách đã bổ sung:**

- [x] `service_context.h`: định nghĩa `ServiceContext` (DB/config/logger/session registry) và `RequestContext` (connection ID + generation, handshake, định danh phiên/user do server giữ). Module dịch vụ không có con trỏ socket. Quyền vẫn phải được kiểm tra lại qua session/DB.
- [x] Header net/router/config/logger/clock và API vòng đời app; trạng thái TLS `OK/WANT_READ/WANT_WRITE/CLOSED/ERROR`, queue/close theo key, giới hạn 50 client, hook detach/refresh phiên và event bus. `router.h` khai báo 19 handler của Quân, gồm LIST_TOPICS/LIST_QUESTION_TYPES/GET_ASSET; cùng 10 handler gốc và 15 handler admin của Việt, test kiểm tra tổng 42 action phủ đúng một lần và cùng chữ ký callback.
- [x] `assets.h` thuộc Quân: tra cứu/kiểm tra quyền media, đọc chunk và dịch vụ GET_ASSET; Việt phụ trách gọi tải, ghép, kiểm tra và hiển thị phía client ở T14.
- [x] `questions.h`/`exam_plan.h` thuộc Quân: danh mục cấu hình, kiểm tra kho, chọn nhóm, dựng phần và lưu snapshot dùng chung. Việt gọi lại khi điều phối luyện tập; admin quản lý kho có header/contract riêng của Việt ở T09.2.1.
- [x] Header `exam.h`/`rooms.h`: model/trang dữ liệu và API repository/service; `service_exam_start_tx`, `service_exam_finalize_due_tx`, `service_exam_get_state_tx`, `service_exam_require_active_section_tx` để practice/history/asset gọi mà không lồng transaction hoặc viết lại logic thời gian. Hàm free cho các output mới đã thực thi.
- [x] `database.h/.c`: thực thi begin đọc/ghi, commit, rollback và ánh xạ BUSY/LOCKED. Test xác nhận không lồng BEGIN, rollback giữ dữ liệu cũ, commit thất bại chưa được coi là thành công, rollback sau SQLite tự rollback, và hai kết nối tranh khóa trả SERVER_BUSY.
- [x] Makefile server compile/link helper T01; có `make -C server test` và `make -C server sanitize`. Module mạng, logger/config và nghiệp vụ thi/phòng chỉ có interface; implementation tiếp tục ở T02/T04/T10/T12.

Các header đã rút gọn comment theo [quy ước API chung](../server/include/README.md); chỉ giữ người phụ trách và tổng quan đầu file. Tài liệu Doxygen từng hàm sẽ bổ sung khi triển khai. Codec, handler nghiệp vụ, mật khẩu/session thực tế và IPC runtime sẽ làm ở T03/T06/T07 trở đi, không có stub trả thành công giả trong T01.

Lệnh kiểm tra T01 nằm trong [development.md](development.md#4-kiểm-tra-t01).

## T02 — Config, logger và vòng đời server

**Phụ trách:** Quân. **File:** `server/src/logger/logger.c`, `src/config.c`, `src/common/clock.c`, `src/app.c`, `src/main.c` và các header tương ứng.

| Hàm | Việc cần làm |
| --- | --- |
| `config_load(argc, argv, out)` | Đọc host/port, DB, TLS, log và media_root từ cấu hình; báo lỗi cấu hình |
| `clock_unix_seconds()` | Mốc UTC cho deadline, DB và server_time |
| `clock_monotonic_ms()` | Đo idle/timeout/backoff, không bị đổi khi chỉnh đồng hồ hệ thống |
| `logger_open(config)` | Mở nơi ghi log |
| `logger_write(level, context, message)` | Thêm thời gian, request_id, action, user/connection/exam ID khi có |
| `logger_request_result(context, error)` | Ghi kết quả một request mà không dump payload |
| `logger_close()` | Flush và đóng log khi dừng |
| `app_init(config, out)` | Mở DB/logger, khởi tạo service, TLS và network |
| `app_run(app)` | Chạy vòng I/O và công việc định kỳ |
| `app_shutdown(app)` | Ngừng nhận kết nối, giải phóng socket/TLS/map phiên, DB và logger |

- [x] Không log mật khẩu, token, password hash hoặc dữ liệu xác thực trong lỗi thư viện.
- [x] Ghi cả event nội bộ: kết nối đóng, resume, deadline, tự nộp và lỗi lưu DB.

**Xong khi:** khởi động/dừng không rò tài nguyên; log đối chiếu được request với kết quả.

**Bàn giao T02 — nền server đã triển khai**

- [x] Đọc cấu hình từ dòng lệnh, kiểm tra cổng, giới hạn client và cặp đường dẫn TLS. Có đồng hồ Unix UTC và đồng hồ đơn điệu.
- [x] Logger ghi JSON theo dòng, có metadata để đối chiếu request với kết quả. Kết quả dùng mã ổn định; các điểm gọi T02 chỉ ghi thông báo cố định.
- [x] `app_init` sở hữu bản sao cấu hình, logger và DB v6. `app_run` kiểm tra khởi động; `app_shutdown` giải phóng tài nguyên và hỗ trợ gọi lại an toàn. Lỗi mở DB được ghi bằng mã sự kiện cố định.
- [x] Trên WSL, build và kiểm thử C, ASan/UBSan, 16 test SQLite, chạy với DB v6 thật và kiểm tra lỗi cấu hình/log/DB.

T04 tích hợp khởi tạo TLS, vòng I/O và đóng kết nối qua API ở trên. Các module phiên và bài thi sẽ gọi logger cho resume, deadline, tự nộp và lỗi ghi DB nghiệp vụ khi có phần xử lý tương ứng.

## T03 — Codec và envelope hai phía

**Phụ trách:** Việt. **File C:** `src/protocol/codec.c`, `message.c`, `validation.c`. **Client:** `main/network/protocol-codec.ts`, dùng kiểu shared.

| Hàm C | Hàm TypeScript tương ứng | Việc cần làm |
| --- | --- | --- |
| `frame_decoder_create(out_decoder)` | `new FrameDecoder()` | Tạo trạng thái nhận từng kết nối |
| `frame_decoder_feed(decoder, bytes, length, on_frame)` | `decoder.feed(chunk)` | Tách nhiều frame, giữ phần dở và kiểm tra độ dài |
| `frame_encode(payload, length, out)` | `encodeFrame(message)` | Header big-endian 4 byte; đo byte UTF-8 |
| `frame_decoder_destroy(decoder)` | `decoder.reset()` | Giải phóng/reset buffer khi đóng |
| `protocol_parse_request(bytes, length, out)` | `parseServerMessage(bytes)` | Parse JSON/UTF-8, chống key trùng và kiểm tra envelope đúng chiều |
| `protocol_build_success(request, payload, now, out)` | — | Response thành công khớp ID/action |
| `protocol_build_error(request, error, now, out)` | — | Response lỗi không có payload thành công |
| `protocol_build_event(event, now, out)` | — | Tạo ProtocolEvent độc lập, không có request_id |
| `protocol_response_encode` / `protocol_event_encode` | — | Serialize object thành byte JSON; frame_encode thêm header sau đó |
| `protocol_request_free` / `protocol_response_free` / `protocol_event_free` | — | Giải phóng cây JSON hoặc dữ liệu event sở hữu |

`parseServerMessage` phía client phải kiểm tra kiểu/runtime schema, không chỉ ép `as ResponseMessage`. Bọc thư viện JSON cụ thể trong protocol; các service không nhận con trỏ cây JSON.

**Xong khi:** test header/payload bị chia, nhiều frame, tiếng Nhật, frame quá cỡ, JSON lỗi và buffer còn dở đều đúng.

### Bàn giao T03 — codec và envelope của Việt

- [x] C: `codec.c` thực thi create/feed/destroy, frame_encode và helper has_pending cho T04; header 4 byte big-endian, giới hạn payload 1 MiB, giữ byte dở, giao frame theo thứ tự và ngừng khi lỗi không phục hồi.
- [x] C: `message.c` parse request bằng Jansson với kiểm tra key trùng/Unicode/envelope; giữ ID/action để trả lỗi khi hợp lệ, trả must_close đúng nhóm lỗi. `validation.c` kiểm tra payload wire cho 42 action, gồm BANK_*, không truy vấn DB hoặc thay thế validator nghiệp vụ.
- [x] C: build/deep-copy success và event, build error với details object và answers_revision cho ANSWERS_CHANGED; serialize response/8 event, kiểm tra kích thước toàn envelope. Hàm free T01 tiếp tục dùng cho output.
- [x] Client: `main/network/protocol-codec.ts` có FrameDecoder/feed/reset/finish, encodeFrame và parseServerMessage; `wire-validation.ts` kiểm tra 44 payload request/response, 8 event và DTO lồng nhau ở runtime. JSON/UTF-8/key trùng/NUL/surrogate được kiểm tra trước khi dùng DTO; event mở rộng trả null, mã lỗi mở rộng vẫn được nhận.
- [x] Bên nhận chấp nhận trường bổ sung ở payload không có trường bắt buộc. Client đối chiếu token JSON gốc cho trường số nguyên, gồm timestamp, ID/revision, trường lồng trong mảng và số cố định của envelope; không để JSON.parse làm tròn số thực rồi lọt validator. Trường chưa biết vẫn được bỏ qua và giá trị gốc sau parse được giữ khi trả message.
- [x] Client kiểm tra request trước `JSON.stringify` và kiểm tra lại JSON thực gửi: chặn `NaN`/`Infinity` tại trường đã biết trước khi bị đổi thành `null`, vẫn nhận `null` đúng schema. `ExamState` kiểm tra liên trường trạng thái/thời điểm/phần thi/số câu/attempt/result; nhận trường hợp nộp sớm khi phòng còn `running`, luyện tập đã nộp phải `finished`.
- [x] Response bắt đầu kiểm tra riêng theo action: `START_ROOM` chỉ nhận `room/running`, `START_PRACTICE` chỉ nhận `practice/running`; `GET_EXAM` dùng validator trạng thái tổng quát. Fixture bắt đầu phòng dùng bài `room`; test từ chối sai mode và trạng thái trước/sau khi chạy, vẫn nhận trường mở rộng V1.
- [x] Kiểm thử frame chia nhỏ/dính nhau, EOF, lỗi JSON/Unicode/envelope, giới hạn byte, request/response/event, dữ liệu nullable và quyền sở hữu bộ nhớ. Có fixture request dùng chung; C `--emit-messages` kiểm tra response/event C → TypeScript, `--read-frames` kiểm tra request TypeScript → C.
- [x] Makefile/build và hướng dẫn bàn giao cập nhật; không triển khai socket/TLS/router, hàng đợi gửi, timer hoặc nghiệp vụ của Quân.

T04 của Quân tích hợp decoder/serializer vào vòng I/O. T05 của Việt nối transport/client broker, kiểm tra ID/action của response với request đang chờ và timeout; T03 không giữ pending request hoặc tự retry thao tác ghi.

#### Bàn giao codec T03 cho T04

- Mỗi kết nối sở hữu một FrameDecoder, tạo bằng `frame_decoder_create` và hủy bằng `frame_decoder_destroy` khi EOF/đóng kết nối. Decoder chỉ giữ byte frame dở và cấp phát tối đa 1 MiB payload sau khi kiểm tra header. `frame_decoder_has_pending` cho biết có header/payload dở; T04 dùng đồng hồ đơn điệu để quản lý hạn 15 giây, không đặt timer trong codec.
- `frame_decoder_feed` gọi FrameConsumer đồng bộ cho từng payload hoàn chỉnh, theo thứ tự nhận. Byte callback được mượn trong lời gọi; callback không được hủy decoder hoặc feed đệ quy. Callback gọi `protocol_parse_request` để kiểm tra JSON/envelope/payload trên dây trước khi giao router.
- Lỗi frame làm decoder ngừng. Parser trả `must_close=true` cho JSON/Unicode lỗi, thiếu cặp ID/action hợp lệ hoặc sai phiên bản. Lỗi envelope có ID/action hợp lệ, UNKNOWN_ACTION và INVALID_PAYLOAD có thể dựng error response bằng request đầu ra; luôn gọi `protocol_request_free`, kể cả khi parse thất bại. Với sai phiên bản, xếp response UNSUPPORTED_VERSION rồi đóng theo T04.
- Callback đã xử lý lỗi có thể phục hồi phải trả APP_OK để codec tiếp tục frame sau. Callback trả mã khác APP_OK làm decoder ngừng và không được dùng tiếp; T04 đóng kết nối, hủy decoder. Codec không gọi router, ghi log hoặc thao tác socket.
- `protocol_build_success` deep-copy JSON payload; `protocol_build_event` sao chép các trường sở hữu bộ nhớ của event. AppError.message trong response lỗi mượn chuỗi tĩnh đã làm sạch của service. Bộ encode xuất byte JSON không có NUL/header; sau đó gọi `frame_encode` và API queue của Quân. Buffer encode/frame thuộc caller, giải phóng bằng `owned_bytes_free` sau khi queue đã sao chép.
- Bộ encode đo toàn bộ JSON envelope; vượt 1 MiB trả PAYLOAD_TOO_LARGE và không có frame đầu ra. Bên gọi dựng error response nhỏ; riêng thao tác ghi/bắt đầu đề phải kiểm tra khả năng encode trước commit theo protocol. Codec không mở transaction hoặc rollback thay service.
- Kiểm tra request ở T03 chỉ bao gồm kiểu, trường, enum, miền số, biến thể cấu hình/nội dung và định dạng base64. Quyền, trim/chuẩn hóa tên, kiểm tra DB/catalog, cặp quota trùng, tham chiếu asset/target, khả năng ghép đề và vòng đời bài/upload thuộc service ở T07/T09/T10/T12.
- Parser không nhận RequestContext và không biết kết nối đã HELLO/gắn phiên hay chưa. T04/T07 kiểm tra trạng thái handshake/phiên theo protocol trước khi thực hiện nghiệp vụ; parse thành công không cấp quyền cho request. Frame/JSON lỗi vẫn đóng ngay theo mục 2.2.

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

- [x] Bộ transport trả trạng thái kiểu `OK/WANT_READ/WANT_WRITE/CLOSED/ERROR`; caller không coi WANT_WRITE khi đang đọc là lỗi.
- [x] Chọn timeout select theo timer gần nhất; không sleep chặn vòng I/O để chờ heartbeat/deadline.
- [x] Chốt cơ chế giữ socket I/O theo select: request nghiệp vụ vào FIFO riêng từng kết nối, xử lý luân phiên một request mỗi vòng; HELLO/PING chỉ đi nhanh khi không có request cũ cùng kết nối. Ưu tiên gửi queue, timer chạy sau từng request và ngân sách đọc socket mềm 25 ms. DB/session vẫn chỉ dùng trên luồng select; handler/hash không bị ngắt giữa chừng. Đã đo tải nghiệp vụ ở T16, không cam kết thời gian thực cứng.

**Xong khi:** công cụ client gọi được HELLO/PING qua TLS, xử lý được gửi thiếu và client đóng giữa frame.

### Bàn giao T04 — TCP/TLS và HELLO/PING

- [x] Nối OpenSSL và listener TCP không chặn vào vòng đời ứng dụng. Chạy `select()` theo timer gần nhất, giới hạn kết nối và dọn socket/TLS khi dừng.
- [x] Mỗi kết nối có decoder, timer và hàng đợi riêng. Xử lý frame bị chia, nhiều frame chung một lần đọc, EOF giữa frame, gửi tiếp từ offset cũ và giới hạn hàng đợi. Giữ danh sách 64 request ID gần nhất để phát hiện việc dùng lại ID trong cửa sổ này.
- [x] Router xử lý HELLO/PING thật, bảo toàn thứ tự ưu tiên lỗi của protocol và gửi UNSUPPORTED_VERSION trước khi đóng. Kiểm thử thực qua TLS bằng `make -C server test-network`. Cả 8 ca đạt trên bản build thường và bản có ASan/UBSan. Bộ test C hiện có và 16 ca SQLite cũng đạt.
- [x] Đã nối kiểm tra/gỡ session T07, detach khi đóng socket, thay binding khi resume và lọc event theo phiên/quyền/membership thật. Test TLS kiểm session thay thế/hết hạn/thu hồi và audience bài/phòng.
- [x] Đo tải kết hợp nghiệp vụ chọn đề/băm mật khẩu ở T16 khi các module tương ứng có mặt.

## T05 — Client network và request broker

**Phụ trách:** Việt. **File:** `main/config.ts`, `main/network/tcp-client.ts`, `request-broker.ts`, `protocol-events.ts`.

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

### Bàn giao T05 — client TLS và request broker của Việt

- [x] `main/config.ts` đọc `client/.env` và bốn biến `NIHONQUIZ_HOST`, `NIHONQUIZ_PORT`, `NIHONQUIZ_CA_PATH`, `NIHONQUIZ_SERVER_NAME`; biến môi trường ghi đè file. Có `.env.example` để sao chép, `.env` cục bộ được Git bỏ qua; đường dẫn CA tương đối tính từ thư mục file cấu hình. Kiểm tra host/port và CA PEM; mặc định host `localhost`, port `8443`, CA phải được cấu hình khi kết nối. Server name mặc định theo host, có thể cấu hình riêng khi kết nối bằng IP tới chứng chỉ DNS.
- [x] `main/network/tcp-client.ts` dùng TLS xác minh CA/tên server, chỉ gửi HELLO sau `secureConnect` được xác thực và chỉ nhận lời gọi nghiệp vụ khi HELLO thành công. Timeout mở TLS/HELLO, generation và cleanup socket/decoder/timer hoạt động độc lập từng kết nối.
- [x] `main/network/request-broker.ts` sinh ID riêng từng kết nối, ghép cả ID/action, timeout 15 giây và từ chối toàn bộ pending khi mất socket. Request đã giao cho socket có thể chưa biết kết quả; request còn trong hàng đợi hết hạn không được gửi tiếp. Metadata đối chiếu chỉ có ID/action/generation, không giữ payload xác thực; response đến muộn được nhận diện nhưng không áp lại vào Promise/thao tác mới.
- [x] `getUncertainRequests()` trả snapshot các mục chưa đối soát; `acknowledgeUncertainRequests(records)` xác nhận đúng bộ ID/action/generation, gọi lại an toàn. Lịch sử kết nối đã đóng giữ tối đa 256 mục gần nhất; xác nhận mục trên kết nối hiện tại không xóa thông tin đối chiếu response muộn, không lưu lại mục đã xác nhận khi kết nối đóng.
- [x] Broker của kết nối đang mở giữ tối đa 256 ID tổng cộng trong pending và bảng ghép response muộn (`MAX_TRACKED_REQUESTS`); tập acknowledged là tập con của bảng này. Khi đầy, request mới bị từ chối cục bộ bằng `REQUEST_LIMIT`, chưa cấp ID/gửi frame và `outcomeUnknown = false`. Không xóa ID cũ trên socket còn mở; response muộn hợp lệ giải phóng chỗ, hoặc bên gọi đóng/mở kết nối mới. Heartbeat không cấp được request thì đóng transport theo luồng lỗi sẵn có; không tự retry thao tác ghi.
- [x] Transport dùng `FrameDecoder.feed(chunk, onFrame)` để giao từng payload ngay khi hoàn chỉnh. Response hợp lệ trước frame lỗi vẫn được ghép; dừng tại frame lỗi, không xử lý phần phía sau. Test cùng luồng byte với nhiều cách chia chunk và đổi generation trong callback cho kết quả nhất quán.
- [x] Hàng đợi giới hạn 4 MiB, tính cả `TLSSocket.writableLength`; `write()` trả false nghĩa frame đã được Node nhận, chờ drain rồi gửi frame kế tiếp, không gửi lại frame cũ. Frame nhận dở có hạn 15 giây từ byte đầu tiên; heartbeat PING sau 20 giây không gửi request, tối đa một heartbeat đang chờ.
- [x] `main/network/protocol-events.ts` phân phối event đã qua codec cho listener nội bộ Main, trả unsubscribe và cô lập lỗi sync/async của listener. Event chưa biết tên tiếp tục được bỏ qua theo V1.
- [x] T05 cung cấp HELLO/PING khi mở kết nối, giữ app chạy nếu chưa cấu hình hoặc kết nối lỗi; khi thoát dọn transport. Với UI T08 hiện tại, Main chỉ khởi tạo transport lúc mở app, chờ người dùng xác nhận kết nối, không tự HELLO theo env/cài đặt đã lưu. IPC/Preload/UI được bổ sung tại T06 bên dưới; token/reconnect/resume thuộc T08. Không sửa code server của Quân.
- [x] Kiểm thử client với socket/đồng hồ điều khiển được; Node và Electron Main Windows gọi server C T04 thật trong WSL qua TLS. Hướng dẫn cấu hình và các lệnh test ở [development.md](development.md#6-client-network-t05).

## T06 — IPC/Preload và UI kết nối tối thiểu

**Phụ trách:** Việt. **File:** `shared/channels.ts`, `desktop.ts`, `main/ipc/ipc-handlers.ts`, `main/network/connection-controller.ts`, `preload/index.ts`, `renderer/hooks/useConnectionStatus.ts`, UI kết nối/app shell. Tái sử dụng transport T05; không sửa server C/DB/router của Quân.

| Hàm | Việc cần làm |
| --- | --- |
| `assertTrustedIpcSender(event)` | Tái sử dụng kiểm tra cửa sổ/mainFrame đang có cho mọi handler |
| `registerIpcHandlers(connection, getWindow, rendererUrl)` | Đăng ký IPC theo chức năng, trả hàm cleanup; không expose ipcRenderer trực tiếp |
| `getConnectionStatus()` | DTO connecting/connected/reconnecting/disconnected và lỗi hiển thị |
| `onConnectionStatus(listener)` | Trả unsubscribe, không rò listener khi đổi màn hình |
| `connect()` / `disconnect()` | Thao tác kết nối do UI yêu cầu, không nhận token từ Renderer |
| `createDesktopApi()` | Nối API kết nối của T06; API nghiệp vụ trong bảng cuối tài liệu được nối ở task tương ứng, chỉ đưa vào DesktopAPI khi chạy thật |

**Xong khi:** UI có trạng thái kết nối thực và báo lỗi đúng; Renderer không truy cập socket/token.

### Bàn giao T06 — IPC/Preload và màn hình kết nối của Việt

- [x] Main khởi tạo một `TcpClient` và một `ConnectionController` trước cửa sổ; khởi động và nút UI cùng dùng controller này. `connect()` đồng thời dùng chung Promise; khi đã kết nối không mở thêm socket. Mỗi lần thử mới đọc lại cấu hình ở Main.
- [x] `TcpClient.subscribeStatus()` thông báo connecting/connected/disconnected, kể cả mất mạng và lỗi heartbeat/frame. Chỉ connected sau TLS đã xác minh và response HELLO hợp lệ; callback socket cũ vẫn được chặn bằng generation T05. Listener không được làm gián đoạn transport.
- [x] IPC kiểm tra đúng cửa sổ do Main quản lý, mainFrame và URL Renderer đã cấu hình cho cả bốn handler; từ chối đối số thừa. Sự kiện trạng thái chỉ gửi tới cửa sổ hợp lệ còn sống; cleanup gỡ handler và listener khi thoát ứng dụng.
- [x] `DesktopAPI`/Preload có đúng năm phương thức: `getAppInfo`, `connect`, `disconnect`, `getConnectionStatus`, `onConnectionStatus`. Không expose IPC thô, action tùy ý, cấu hình TLS hoặc token. API nghiệp vụ còn ở PlannedDesktopAPI/PlannedBankDesktopAPI.
- [x] `onConnectionStatus` chỉ truyền DTO, loại event Electron và trả unsubscribe gọi lặp an toàn. Hook đăng ký trước khi đọc snapshot; connect/disconnect thành công dùng result.data làm trạng thái dự phòng nếu thao tác còn hiện hành và chưa có event mới hơn trong lúc chờ. Bộ đếm cập nhật chặn snapshot ban đầu về muộn, kết quả/lỗi IPC cũ sau event mới và callback sau unmount/thao tác khác. Khôi phục được UI khi lần đọc trạng thái đầu lỗi nhưng Main đã connected nên connect không phát event mới.
- [x] App.tsx giữ cấu trúc div tối thiểu, thêm trạng thái thật, lỗi và hai button HTML kết nối/ngắt kết nối (có thể ngắt để hủy khi đang kết nối). Connected chỉ có nghĩa server sẵn sàng, chưa có đăng nhập. Lỗi cấu hình/TLS/giao thức dùng thông báo cố định; không chuyển message/details/stack của thư viện sang Renderer.
- [x] Phân biệt lỗi mạng/DNS (`CONNECTION_ERROR`) với lỗi chứng chỉ/bắt tay TLS (`TLS_ERROR`) dựa trên mã lỗi Node/OpenSSL, không suy ra từ việc secureConnect đã xảy ra hay chưa. ETIMEDOUT khi mở kết nối và timer mở kết nối trả CONNECT_TIMEOUT; lỗi không nhận diện dùng CONNECTION_ERROR. Áp dụng cho lỗi đồng bộ khi tạo socket và sự kiện error; giữ nguyên xác minh CA/tên server, cleanup và metadata request T05.
- [x] 14 test IPC/controller/Preload/hook và 36 test mạng đạt; contract, codec, typecheck và build đạt. Regression ghép hook với ConnectionController thật cho ca đọc trạng thái đầu lỗi rồi connect thành công không có event mới; kiểm tra event mới ưu tiên hơn IPC, fallback connect/disconnect, snapshot ban đầu về muộn và cleanup. Electron thật chạy UI production với Preload sandbox qua server C trong WSL, kiểm tra nút bấm, sự kiện/unsubscribe, khôi phục sau reload/lỗi đọc đầu không có event mới, cửa sổ lạ, cổng không có server trả CONNECTION_ERROR khác lỗi chứng chỉ TLS_ERROR, thử lại và mất kết nối. Hướng dẫn ở [development.md](development.md#7-ipcpreload-và-ui-kết-nối-t06).

**T08 dùng lại:** `ConnectionController` sở hữu trạng thái kết nối hiện tại; Main giữ instance `network`/`connection` và `.env`, hook `useConnectionStatus` đã có. `ConnectionStatus` giữ enum reconnecting để tương thích contract nhưng T06 chưa phát trạng thái này và không tự reconnect. T08 bổ sung backoff/resume/kho token và trạng thái xác thực, không tạo transport thứ hai. Ngắt kết nối không gửi LOGOUT hoặc thu hồi phiên. Đối soát request chưa rõ kết quả vẫn ở Main qua API T05 và task nghiệp vụ, không mở API chung cho Renderer ở T06. Không thay đổi wire protocol hoặc xử lý quyền/DB/server của Quân.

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
| Session | `repo_create_session_tx(user_id, now, out_credentials)` | CSPRNG token, hash SHA-256 của ASCII, lưu digest BLOB 32 byte theo DB v6 |
| Session | `session_lookup_valid(token, now, out)` | Tra DB, kiểm tra hạn/thu hồi, trả cùng lỗi INVALID_SESSION |
| Session | `session_bind_connection(session, connection)` | Việt chuyển map nguyên tử, vô hiệu liên kết cũ và trả key cũ; net của Quân đóng socket tương ứng |
| Session | `session_detach_connection(connection)` | Gỡ map đúng socket/generation, không thu hồi DB |
| Session | `repo_revoke_session_tx(session_id, now)` | Thu hồi phiên hiện tại, không ảnh hưởng phiên độc lập khác |
| Session | `session_check_bound(context, now, out)` | Phiên còn hạn và vẫn thuộc kết nối hiện tại |
| Session | `session_sweep_expired(now, out_events)` | Việt xác định phiên hết hạn và trả SESSION_ENDED theo key; net của Quân gửi/đóng kết nối |
| Session | `session_binding_lookup(connection, out)` | Việt cung cấp bản sao liên kết trong map; net của Quân dùng để cập nhật RequestContext sau auth |
| Permission | `require_authenticated(context, out_user)` | Kiểm tra auth dùng chung |
| Permission | `require_room_member_tx(user_id, exam_id)` | Tồn tại membership, không chỉ kiểm tra biết ID |
| Permission | `require_room_owner_tx(user_id, exam_id)` | Kiểm tra owner_id |
| Permission | `require_attempt_owner_tx(user_id, exam_id)` | Chỉ bài của người dùng hiện tại |
| Service | `service_register(input, out_user)` | Validate/chuẩn hóa, băm và tạo user |
| Service | `service_login(context, input, out)` | Xác minh, tạo phiên và bind sau lưu thành công |
| Service | `service_resume_session(context, token, out)` | Resume phiên cũ, không phát hành token mới |
| Service | `service_logout(context)` | Thu hồi DB trước khi báo thành công; gỡ phiên |
| Service | `service_get_profile(context, out)` | User hiện tại gồm role, không hash/token |
| Service | `service_update_profile(context, input, out)` | Sửa tên; nếu đổi tên chủ phòng, phát ROOM_LIST_UPDATED sau commit |

**Handler:** `handle_register`, `handle_login`, `handle_resume_session`, `handle_logout`, `handle_get_profile`, `handle_update_profile`.

**Bàn giao với Quân:** Việt viết registry/session và các hàm kiểm tra quyền; Quân gọi chúng từ vòng net và service exam/rooms/assets. Quân mở/đóng socket, cập nhật snapshot kết nối và phát sự kiện; Việt không thao tác socket server trong module auth. `service_update_profile` chỉ tạo tín hiệu ROOM_LIST_UPDATED khi cần, event bus của Quân mới gửi tín hiệu đó.

**Xong khi:** đăng ký/login/logout/resume đúng; token hết hạn/thu hồi bị từ chối; user không tự cấp admin; đóng socket không mất bài/phiên.

### Bàn giao T07 — phần auth/session/quyền của Việt

Các mục sau ghi sản phẩm T07 đã triển khai và điểm tích hợp dành cho tầng mạng của Quân.

- [x] `src/auth/password.c`: Argon2id13 bằng libsodium, mức interactive (opslimit 2, memlimit 64 MiB với thư viện hiện tại), salt ngẫu nhiên nằm trong hash encoded; UTF-8 8–128 byte, không trim mật khẩu. Sai username/password cùng INVALID_CREDENTIALS; username không có dùng dummy hash nội bộ để vẫn xác minh mật khẩu.
- [x] Tầng auth nhận đúng marker `disabled-demo-account` đã có trong demo.sql, dùng dummy hash rồi luôn trả INVALID_CREDENTIALS, không tạo phiên/binding. Chỉ khớp marker đầy đủ theo byte; chuỗi gần giống hoặc hash thật bị hỏng vẫn INTERNAL_ERROR. Không thay password_verify, dữ liệu demo hoặc schema để bỏ qua xác minh.
- [x] `auth_repository.c`: statement có bind cho users DB v6, mặc định role user; username chuẩn hóa ASCII lower ở service; profile không chứa hash. Trùng username trả USERNAME_TAKEN; BUSY/LOCKED trả SERVER_BUSY, lỗi khác dùng thông báo tĩnh.
- [x] `auth_service.c`: REGISTER, LOGIN, RESUME_SESSION, LOGOUT, GET_PROFILE, UPDATE_PROFILE đúng header T01. Tên trim khoảng trắng Unicode theo quy tắc trim của client, giới hạn 1–200 byte UTF-8. Băm/xác minh ngoài transaction ghi; service tự BEGIN/COMMIT và rollback khi lỗi. Đổi tên chủ phòng tạo ROOM_LIST_UPDATED sau commit; đổi tên không có phòng hoặc tên không đổi không phát invalidation.
- [x] Guard REGISTER/LOGIN/RESUME kiểm tra binding hiện tại với DB trước khi trả ALREADY_AUTHENTICATED. LOGIN/RESUME dùng now của request; REGISTER giữ chữ ký T01 và chỉ đọc đồng hồ UTC khi còn binding cần xác minh. Phiên hết hạn/thu hồi hoặc snapshot has_session đã mất binding trả INVALID_SESSION, không tự tạo user/phiên, đổi map hoặc phát event. Lỗi DB được giữ nguyên; chỉ rollback snapshot do guard tự mở, không rollback transaction caller.
- [x] `session.c`: token 32 byte CSPRNG → 64 hex thường; SHA-256 của 64 byte ASCII lưu BLOB 32 byte theo schema v6. TTL tuyệt đối 86400 giây, không gia hạn/xoay khi resume. Token sai định dạng INVALID_PAYLOAD; không có/hết hạn/thu hồi đều INVALID_SESSION. Không lưu token gốc trong registry.
- [x] Registry quản lý bằng ID+generation, một phiên chỉ có một key. Chuẩn bị slot/batch trước commit; commit lỗi không đổi map hoặc phát event. Resume vô hiệu binding cũ trước khi trả SESSION_REPLACED theo key cũ. Detach chỉ gỡ liên kết, không thu hồi DB. `session_sweep_expired` tự mở snapshot đọc, thu thập hết hạn/thu hồi, thành công mới detach và trả SESSION_ENDED; không tự gửi/đóng socket.
- [x] `permissions.c`: require_authenticated/phiên bản _tx, require_admin_tx, kiểm tra chủ phòng, membership attempts và chủ attempt của room/practice. Danh tính lấy từ registry đã xác minh DB, role đọc lại từ users; không tin user_id/session_id trong payload/snapshot để cấp quyền và không có admin bypass. Resource thiếu/sai mode trả ROOM_NOT_FOUND hoặc EXAM_NOT_FOUND; sai chủ/thành viên trả FORBIDDEN.
- [x] `auth_handler.c`: sáu handler đã chạy với request parser/response encoder T03; đúng payload User/SessionCredentials/SessionInfo, chỉ LOGIN xuất token gốc. Các response tài khoản bị chặn kích thước bởi giới hạn username/tên/token, nhỏ hơn frame 1 MiB. Hàm handler được build/link nhưng chưa đăng ký vào router của Quân.
- [x] Doxygen ở các API header thuộc Việt và handler đã triển khai; có bước xử lý trong các hàm service/session dài. Không thay đổi chữ ký contract T01. Hàm clear/free đã có ở models.c được tái sử dụng.
- [x] `auth_test.c` kiểm thử trên schema.sql v6 thật trong SQLite RAM: mật khẩu/salt, chuẩn hóa, username trùng, role, token/hash/TTL, nhiều phiên độc lập, resume thay binding, logout, hết hạn/thu hồi, rollback commit, DB bị khóa, transaction lồng, khôi phục sau tạo lại registry, generation cũ, quyền và sáu payload handler. Không cần seed tài khoản hoặc sửa DB thật. Makefile có test-auth; test chung và ASan/UBSan được mở rộng chạy module này.
- [x] Regression trước lượt sweep: key còn binding nhưng phiên hết hạn/thu hồi trả INVALID_SESSION cho login/resume/register, với cả has_session=true/false; không đổi user/session DB, không cướp binding phiên độc lập, output/batch rỗng. Kiểm tra thêm snapshot mất binding, lỗi đọc DB và transaction caller; phiên hợp lệ vẫn ALREADY_AUTHENTICATED.
- [x] Regression nạp nguyên schema.sql + demo.sql vào DB RAM riêng: ba tài khoản demo đều INVALID_CREDENTIALS, kể cả password trùng dummy; output/event rỗng, không có session/binding. Kiểm tra handler LOGIN, chuỗi gần marker, hash Argon2id thật bị sửa hỏng vẫn INTERNAL_ERROR; user có tên bắt đầu demo_ nhưng hash hợp lệ vẫn đăng nhập được. Tổng 15 nhóm test T07.

**Tích hợp T07 của Quân tại tầng net/router/app:**

1. App tạo `ServiceContext.sessions` bằng session_registry_create trước phục vụ request, destroy khi shutdown. Registry chạy trên cùng luồng select; không gọi bind/service đồng thời từ worker. Nếu tách Argon2id sang worker, trả kết quả về vòng I/O và kiểm tra lại key trước commit/bind.
2. Router đăng ký sáu action tới sáu handler đã khai báo; giữ precedence HELLO/auth/payload của protocol. Sau login/resume/logout, dùng session_binding_lookup cập nhật RequestContext; identity trong payload không được cấp quyền. Có handler không đồng nghĩa action đã chạy qua TCP ở bản hiện tại.
3. Trước mỗi request cần phiên và trước event cá nhân, net gọi repo_check_bound_session_tx trong transaction của mình hoặc require_authenticated khi chưa có transaction. SessionRegistry chỉ là binding; session_binding_lookup không thay kiểm tra DB/hạn/thu hồi. Không chỉ tin has_session cache.
4. EOF/lỗi/đóng gọi session_detach_connection với key đầy đủ. Tối thiểu mỗi giây gọi session_sweep_expired khi chưa có transaction đang mở, rồi gửi SESSION_ENDED theo key và đóng. Khi request phát hiện INVALID_SESSION, trả lỗi trước rồi đóng theo protocol.
5. EventBus phải xử lý AUDIENCE_CONNECTION + SESSION_ENDED theo key đầy đủ kể cả binding đã bị gỡ/chuyển; không bỏ event này vì require_authenticated/connection_refresh_session trả lỗi. Mọi event cá nhân khác vẫn kiểm tra phiên. Sau resume: response tới socket mới trước event thay thế/đóng socket cũ; socket cũ không được thực hiện nghiệp vụ từ lúc map chuyển.
6. UPDATE_PROFILE trả EventBatch sau commit, net xếp response trước ROOM_LIST_UPDATED rồi giải phóng batch. Lỗi gửi sau commit không rollback hoặc chạy lại thao tác ghi. Không log password/token/hash hay nguyên payload xác thực.

Guard mới không thay trách nhiệm net: gặp INVALID_SESSION vẫn trả response lỗi trước rồi đóng/gỡ đúng key; không coi binding còn trong RAM là phiên hợp lệ. Module auth giữ binding khi từ chối để net/sweep còn xử lý vòng đời theo protocol, không tự gửi SESSION_ENDED hoặc đóng socket.

**Kiểm thử tích hợp T07:** `make -C server test-network` chạy với TLS và DB v6 tạm. Các ca kiểm tra gồm đăng ký/đăng nhập/đọc/sửa hồ sơ, resume thay socket cũ, logout, hết hạn/thu hồi và thứ tự response trước event trên kết nối gọi. Đo tải Argon2id trong vòng select thuộc T16. Lệnh chạy ở [development.md](development.md#8-auth-phiên-và-quyền-server-t07).

## T08 — UI auth, kho token và reconnect

**Phụ trách:** Việt. **File:** `main/auth/session-store.ts`, `main/network/reconnect-scheduler.ts`, các trang/hooks trong `features/auth`, `account`.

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
| `useAuth()` / `useConnectionStatus()` | State UI và listener có cleanup; tái sử dụng hook kết nối đã làm ở T06 |

**Xong khi:** ngắt mạng rồi có lại tự xác thực và phục hồi trạng thái tài khoản; token không xuất hiện ở IPC/Renderer/log; callback socket cũ không làm logout socket mới. Phục hồi phòng chờ thuộc T13, phục hồi bài/đáp án thuộc T14 sau khi T15.1 có API đọc lượt; không chờ các phần đó mới nghiệm thu T08.

### Bàn giao T08 — logic client, giao diện để sau

Đợt đầu triển khai logic Main/IPC/Preload và kiểm thử, để UI lại sau. Phần UI và nghiệm thu với server C được bổ sung ở mục bàn giao client auth bên dưới; các quy tắc lưu phiên/reconnect của đợt đầu tiếp tục được sử dụng.

- [x] `main/auth/session-store.ts`: save/load/clear token theo danh tính host, port, TLS serverName và SHA-256 nội dung CA. Chỉ Main đọc token. Dùng safeStorage bất đồng bộ của Electron 45, bản mã nằm trong userData/sessions; không có backend bảo mật hoặc backend Linux không xác minh được thì chỉ dùng RAM. File hỏng/sai danh tính/quá lớn bị loại. Thứ tự I/O và phiên bản thao tác ngăn mã hóa/giải mã đang chờ khôi phục token đã xóa.
- [x] `main/auth/auth-controller.ts`: register/login/logout/getProfile/updateProfile, trạng thái tài khoản và resume nội bộ. Đăng ký không tự đăng nhập; login chỉ trả User qua IPC. Main chủ động lấy đúng bốn trường User, không chuyển trường mở rộng có thể chứa dữ liệu nhạy cảm. Lỗi dùng code/message cố định và details rỗng.
- [x] `main/network/reconnect-scheduler.ts`: một timer, backoff 1/2/4/8/15 giây + jitter 0–500 ms; reset khi resume thành công. Tái sử dụng một TcpClient/ConnectionController; mất mạng mở TLS/HELLO rồi resume cùng token. Chỉ retry lỗi vận chuyển hoặc SERVER_BUSY; mất response resume đóng socket chưa rõ trạng thái trước khi thử trên socket mới. Không tự gửi lại LOGIN/REGISTER hoặc thao tác ghi khác.
- [x] Request/kết quả tài khoản được gắn với operation và generation hiện hành. Callback cũ không cập nhật User/token sau logout hoặc kết nối mới. SESSION_ENDED expired/revoked và INVALID_SESSION xóa token; replaced dừng reconnect ở kết nối cũ và giữ token. Dùng server_time từ response đã ghép đúng request và đồng hồ đơn điệu để kiểm tra hạn, không dựa vào đồng hồ Windows.
- [x] Logout online chỉ thành công khi server xác nhận; offline xóa phiên cục bộ và dừng retry, trả CONNECTION_CLOSED để không khẳng định đã thu hồi từ xa. Logout ngay khi app chưa từng kết nối được vẫn xóa token đã lưu cho server cấu hình. Không đọc được/xóa được kho phiên thì trả lỗi cục bộ SESSION_STORAGE_ERROR; token bị chặn nạp lại trong tiến trình hiện tại, chưa thể bảo đảm xóa bản mã nếu hệ điều hành từ chối ghi/xóa.
- [x] Đã nối API tài khoản trong DesktopAPI, IPC có kiểm tra sender/mainFrame/URL và payload, Preload chỉ expose phương thức cụ thể. RESUME_SESSION và token không được expose. Main khởi tạo AuthController trước khi mở kết nối và dọn timer/listener khi thoát.
- [x] `registerRecoveryHook` là điểm nối nội bộ Main cho feature phục hồi sau resume. T08 chỉ khôi phục trạng thái tài khoản; T13/T14/T15.1 cung cấp logic đọc lại phòng/lượt/đáp án, không gọi CREATE/JOIN/START để phục hồi.
- [x] Test auth kết hợp codec/transport thật với socket và đồng hồ giả, test IPC/Preload, lưu/xóa token, race mã hóa/giải mã và reconnect; test Electron riêng chạy IPC/sandbox/safeStorage thật với mạng giả. Hướng dẫn ở [development.md](development.md#9-logic-xác-thực-client-t08).
- [x] Regression logout khi đổi server: online dùng danh tính TLS của kết nối hiện tại; offline dùng snapshot cấu hình của lần kết nối đang chờ/đã thử, kể cả thất bại. Nếu chưa có lần thử thì đọc cấu hình hiện tại. Chốt danh tính trước khi xóa bất đồng bộ, không xóa phiên server khác hoặc tự resume lại token vừa logout khi server hoạt động trở lại.
- [x] Regression hết hạn offline: deadline đơn điệu được giữ độc lập với socket khi mất mạng, retry thất bại hoặc ngắt chủ động; hết hạn xóa RAM/bản mã, dừng resume/retry của phiên đó và chuyển unauthenticated. Timer bị dọn khi xóa/thay token hoặc thoát app; timer server cũ không đóng kết nối/HELLO mới của server khác. Deadline cần mẫu server_time đã xác minh trong tiến trình hiện tại; token lưu từ lần mở app trước được đối chiếu sau TLS/HELLO.
- [x] Regression logout online: Main ghi nhận phiên server xác nhận ngay sau LOGIN/RESUME_SESSION trên đúng identity/generation, độc lập AuthState và thao tác lưu token. Logout khi LOGIN đang chờ mã hóa vẫn gửi đúng một LOGOUT trên socket giữ phiên. Marker bị xóa khi mất/thay kết nối, kết thúc phiên hoặc shutdown; phản hồi cũ không gắn lại marker sau logout.
- [x] Xóa token cục bộ và yêu cầu thu hồi server được thực hiện độc lập. Xóa file lỗi vẫn gửi LOGOUT nếu socket/generation/danh tính còn khớp; lỗi local vẫn trả SESSION_STORAGE_ERROR, ưu tiên lỗi này nếu cả hai bước lỗi. Chỉ trả thành công khi cả xóa cục bộ và response LOGOUT đều thành công. Regression dùng lỗi unlink EACCES, kiểm tra bản mã còn trên đĩa nhưng Main đã chặn nạp lại, server nhận đúng một LOGOUT; không gửi hoặc đóng nhầm generation thay thế.

**UI của Việt:** đã bổ sung page/hook auth, giao diện profile và tích hợp vào API trên trong đợt client auth bên dưới. Kết nối TLS/HELLO và xác thực tài khoản được hiển thị riêng.

**Phần server của Quân:** app/router/net đã nối sáu handler T07, registry, RequestContext, detach/sweep và SESSION_ENDED. Các API tài khoản có thể gọi qua TLS với server C. Page/hook auth và UI vẫn thuộc T08 của Việt.

### Bàn giao T08 — giao diện client auth và tích hợp

- [x] Lấy giao diện trang chào, đăng nhập/đăng ký, minh họa, trang chủ, sidebar/header và component shadcn từ `NihonQuiz-FE-Prototype`. Thư mục prototype chỉ được đọc; không mang các API/mock phiên, transport hoặc nghiệp vụ thi từ prototype sang dự án. Các page mới dùng tên camelCase, nằm trong `features/auth/pages` và `features/home/pages` theo cấu trúc client hiện có. Hiệu ứng Three.js trang chào được tải riêng khi mở trang chào.
- [x] `AuthProvider`/`useAuth` nhận `getAuthState` và `onAuthState` thật, đăng ký listener trước khi đọc snapshot. Event mới hơn, lần đọc mới hơn, thao tác mới hơn và unmount ngăn kết quả cũ ghi đè. Có retry khi đọc snapshot lỗi và fallback từ kết quả action khi Main không phát event mới; REGISTER không thiết lập trạng thái authenticated.
- [x] Form gọi `window.desktop.register/login`; chỉ cho gửi khi kết nối đã sẵn sàng và không đang khôi phục phiên. Kiểm tra username ASCII 3–32 ký tự, tên sau trim 1–200 byte UTF-8, mật khẩu 8–128 byte UTF-8 và xác nhận mật khẩu; không trim mật khẩu. Chặn gửi trùng; xóa mật khẩu khỏi form sau khi action hoàn tất, không lưu form vào storage hoặc tự phát lại request không rõ kết quả. Đăng ký thành công chuyển sang đăng nhập, không tự LOGIN.
- [x] Thông báo UI tách bỏ trống/quá ngắn/quá dài/ký tự không được hỗ trợ, không đưa byte/UTF-8 hoặc thuật ngữ IPC/TLS/hàng đợi ra màn hình. Giới hạn byte vẫn được kiểm đúng protocol, không đổi thành giới hạn số ký tự. Lỗi action tài khoản hiển thị tại form/dialog gọi action; banner chung chỉ giữ lỗi đọc trạng thái và đăng xuất để không lặp thông báo hoặc làm mất lỗi logout khi chuyển về login. Có regression cho câu chữ và vị trí hiển thị.
- [x] Cảnh báo chưa kết nối khi đăng nhập/đăng ký dùng toast Sonner với nút `Kết nối` mở dialog. Toast đặt dưới phải, dùng chung ID để không xếp chồng; không hiển thị khung cảnh báo này trong form. Test UI xác nhận cả hai form không gửi request khi offline và nút trên toast mở được kết nối thật.
- [x] HashRouter dùng trang chào/login/register công khai và `/app` cần AuthState authenticated. Trong lúc kiểm tra/khôi phục phiên chưa kết luận người dùng đã đăng xuất; khi thu hồi/hết phiên quay về login. F5 đọc snapshot Main; mở lại app dùng kho token và resume đã có ở Main. Khôi phục ở đây chỉ là tài khoản, không phải phòng/bài thi.
- [x] Hồ sơ gọi GET_PROFILE khi mở dialog và UPDATE_PROFILE chỉ với `display_name`; tên thật cập nhật trên header/trang chủ. Đăng xuất gọi LOGOUT qua Main; lỗi xóa token/không xác nhận thu hồi vẫn hiển thị kể cả Main đã chuyển unauthenticated. Có nút hủy khôi phục và đăng xuất khi đang restoring. Không có đổi username/password hoặc tự chọn role.
- [x] Dùng lại một ConnectionController và hook T06. Dialog có `Địa chỉ máy chủ`, `Cổng`, `Lưu và kết nối`, ngắt/hủy và trạng thái/lỗi thật. Hai IPC cụ thể `getConnectionSettings`/`saveAndConnect` chỉ đọc/ghi host/port; Main kiểm tra lại payload, lưu nguyên tử trong userData, cấu hình đã lưu ưu tiên hơn host/port trong env. CA/serverName tiếp tục do Main lấy từ cấu hình TLS; không thêm sendRequest tùy ý, API token hoặc tùy chọn bỏ xác minh TLS.
- [x] Khi đổi đích, lưu thành công rồi dừng transport/retry cũ và gọi AuthController.connect để dùng đúng phiên server; callback cũ không gắn lại user. Nếu kết nối đang mở đã đúng toàn bộ danh tính TLS của cấu hình vừa lưu thì giữ transport/phiên đó. Lỗi ghi không đóng kết nối cũ, file hỏng có thể sửa bằng lưu mới, kết nối thất bại vẫn giữ IP/cổng cho lần sau. Không làm mất thông báo lỗi mạng ngay khi chuyển sang trạng thái reconnecting. Test persistence/IPC/lỗi ghi/payload/giữ CA và UI đổi cổng rồi quay về đích cũ đã được bổ sung.
- [x] Mở app không tự kết nối kể cả khi env/IP/cổng/token đã lưu. `getConnectionSettings` trả data=null nếu chưa lưu; lần đầu form để trống cả hai ô, placeholder chỉ là ví dụ. Các lần sau điền lại địa chỉ đã lưu để người dùng xác nhận hoặc sửa rồi bấm `Lưu và kết nối`. Giữ reconnect/resume sau khi đã chủ động kết nối, không tạo vòng retry lúc khởi động. Bỏ banner kết nối trên trang chào ban đầu; có test production Main cho hồ sơ mới và hồ sơ đã lưu.
- [x] IPC chỉ bỏ phần hash khi so khớp trang Renderer để chuyển route không bị từ chối. Vẫn kiểm đúng cửa sổ, webContents, mainFrame, protocol/host/port/path/query; không cho tài liệu khác hoặc cửa sổ khác gọi IPC. Event cũng đến đúng trang khi hash thay đổi.
- [x] Test hook/validation và regression IPC; test Electron thật qua TLS tới server C với DB v6, chứng chỉ, tài khoản và hồ sơ Electron tạm riêng. Nghiệm thu form offline/UTF-8, đăng ký không tự login, sai/đúng mật khẩu có khoảng trắng, sửa hồ sơ, F5, reconnect/resume, LOGOUT và phiên bị thu hồi; kiểm tra Renderer không có token/storage phiên và cửa sổ lạ bị chặn. Cách chạy ở [development.md](development.md#giao-diện-auth-và-tích-hợp-server-c-t08).

**Phạm vi còn lại:** các nút tới phòng thi/luyện tập/lịch sử chỉ mở trang thông báo chưa hoàn thiện; chưa nối API hay mang dữ liệu thi giả vào các màn hình này. T11/T13/T14/T15 và UI ngân hàng thuộc các task riêng. Lượt này không đổi protocol/DTO, schema hoặc bất kỳ file server/router/net/helper thi của Quân.

## T09.1 — Danh mục cấu hình và bộ ghép đề dùng chung

**Phụ trách:** Quân. **Header:** `questions.h`, `exam_plan.h`. **File C:** `src/questions/catalog_handler.c`, `question_repository.c`, `exam_selection.c`, `exam_plan.c`. Việt viết các API client/UI gọi danh mục, rồi gọi bộ ghép từ practice; không triển khai thuật toán hoặc repository ghép đề riêng.

Phạm vi là đọc danh mục và kho hợp lệ để cấu hình/chọn đề, chuẩn hóa cấu hình, tạo phần, chọn nhóm, kiểm tra kích thước và lưu snapshot. Đây là lõi dùng chung cho mục 7/10 và được Việt tái sử dụng ở mục 6; không phải API admin mục 15.

| Hàm | Việc cần làm |
| --- | --- |
| `service_topic_list(filter, out_page)` | Truy vấn/phân trang chủ đề |
| `service_question_type_list_available(filter, out_page)` | Kho sẵn sàng theo cấp/chủ đề, số lượng từng mức và đơn vị chọn |
| `service_exam_config_validate_tx(config, out_normalized)` | Kiểm tra quota, cấp/dạng, thời lượng; JLPT lấy thời lượng từ catalog |
| `service_exam_sections_build_tx(config, out)` | Tạo thứ tự/phân bổ thời lượng các phần |
| `repo_question_candidates_load_tx(config, sections, out)` | Chỉ lấy nhóm hợp lệ, đúng chủ đề/cấp/phần và quy tắc lựa chọn |
| `select_groups_total(candidates, quotas, out)` | Port thuật toán exact-fit từ generate_exam.py, giữ nguyên nhóm và phủ các phần |
| `select_groups_by_type(candidates, quotas, out)` | Dành quota cụ thể trước wildcard, không dùng lại nhóm |
| `service_exam_plan_build_tx(config, out_plan)` | Ghép nhóm, random và sắp thứ tự dạng theo protocol |
| `exam_plan_validate_payload_sizes(plan)` | Nhóm đơn lẻ phải vừa một response phần thi |
| `repo_exam_plan_store_tx(exam_id, plan)` | Lưu exam_sections/exam_groups với snapshot chuẩn |
| `exam_plan_free(plan)` | Giải phóng candidates/snapshot/buffer |

**Handler:** `handle_list_topics`, `handle_list_question_types`.

**Bàn giao cho Việt:** toàn bộ API trong `questions.h`/`exam_plan.h`, gồm config/section, chọn/ghép/lưu snapshot và các hàm free. `service_start_practice` mở transaction rồi gọi các helper `_tx`; không gọi lại dịch vụ tự mở transaction. Hai API LIST_TOPICS/LIST_QUESTION_TYPES dành cho cấu hình thi/luyện tập vẫn thuộc nhóm 29 action gốc; không dùng chúng làm API quản trị.

- [x] Bộ ghép chạy trực tiếp trong server C. Python là tài liệu tham chiếu thuật toán và dữ liệu test.
- [x] T12 gọi bộ ghép từ CREATE_ROOM để kiểm tra khả năng ghép. START_ROOM kiểm tra và ghép lại trong transaction vì kho có thể thay đổi giữa hai thao tác.

### Bàn giao T09.1

- Router xử lý `LIST_TOPICS` và `LIST_QUESTION_TYPES` qua TCP/TLS khi có phiên T07 hợp lệ. Hai route được kiểm tra với registry trong test C, và `LIST_TOPICS` có thêm ca kiểm thử qua TLS.
- Để kiểm tra kho, gọi `service_exam_plan_build_tx` trong transaction đọc hoặc ghi rồi giải phóng kết quả bằng `exam_plan_free`. Hàm trả `INSUFFICIENT_QUESTIONS` nếu không thể ghép đúng quota và phủ các phần. Nếu một nhóm đã chọn vượt giới hạn frame dành cho người thi, hàm trả `PAYLOAD_TOO_LARGE`.
- Khi bắt đầu luyện tập hoặc thi phòng, mở transaction ghi bằng `database_begin_immediate`, gọi lại `service_exam_plan_build_tx`, rồi dùng `repo_exam_plan_store_tx` để lưu các phần và snapshot vào đề chưa bắt đầu. T11/T12 tiếp tục gọi lõi T10 để bắt đầu kỳ thi và commit. Nếu một bước lỗi, caller rollback transaction.
- Chạy `make -C server test-exam-plan` để kiểm tra danh mục, ghép đề custom/JLPT, thiếu kho, giới hạn kích thước và rollback snapshot với DB v6.

**Xong khi:** C ghép được total/by_type giống các ràng buộc của test SQL/Python, báo thiếu kho và rollback đúng.

## T09.2 — Admin quản lý ngân hàng câu hỏi

**Phụ trách:** Việt, mục 15 và UI mục 17. **Trạng thái hiện tại:** T09.2.1–T09.2.6 đã có contract và dịch vụ; T09.2.7 đã nối đủ 13 handler/route admin, Main/Preload và UI; T09.2.8 đã có kiểm thử xuyên UI → IPC → C TLS → DB/tệp tạm. Vòng đời registry upload đã tích hợp vào app/loop, kèm kiểm thử khởi tạo, timer, shutdown và rollback khi khởi tạo lỗi. Các đoạn bàn giao theo từng mốc bên dưới giữ lịch sử phạm vi ở thời điểm triển khai; xem bàn giao T09.2.7/T09.2.8 cho trạng thái tích hợp hiện tại. Quân tiếp tục sở hữu bộ ghép, chấm điểm và vòng đời bài/phòng; admin gọi lại dịch vụ đã có, không thay đổi schema hoặc nghiệp vụ thi.

**File khi triển khai:** `server/include/question_bank.h`; `src/question_bank/questions/bank_handler.c`, `bank_service.c`, `bank_repository.c`, `bank_validation.c`, `bank_upload.c`; tái sử dụng `require_admin_tx` đã có trong T07, không viết lại kiểm tra quyền. Client dùng các file chung trong `shared/`: DTO ở `models.ts`, request/response ở `protocol.ts`, API Preload ở `desktop.ts`, kiểu lời gọi ở `ipc.ts`; triển khai API Main/Preload và page quản lý kho ở các task sau. Giữ comment tổng quan đầu header; Doxygen từng hàm bổ sung khi triển khai. Không đưa CRUD admin vào `questions.h` hoặc đổi chủ sở hữu `assets.h`.

### Dữ liệu bắt buộc khớp DB v6

| Dữ liệu | Nơi lưu hiện có và cách dùng |
| --- | --- |
| Chủ đề | `topics(id, name)`, tên UNIQUE, không rỗng. Chủ đề gắn ở `questions.topic_id`, không có `question_groups.topic_id` |
| Nhóm | `question_groups(id, instructions_json, transcript, difficulty, is_active)`; difficulty nhóm được NULL hoặc 1..5 |
| Ngữ liệu | `stimuli(group_id, position, label, content_json)`; khóa chính `(group_id, position)` |
| Câu hỏi | `questions(id, group_id, position, topic_id, jlpt_level, question_type, difficulty, prompt_json, target_ref_id, correct_option_position, is_active)`; difficulty câu bắt buộc 1..5 |
| Đáp án/lựa chọn | `question_options(question_id, position, presentation, content_json)`; đáp án đúng là `questions.correct_option_position`. Không ghi đáp án đúng vào bảng `answers` của người thi |
| Kiểu lựa chọn | `presentation='content'` cần document có blocks không rỗng; `number_only` bắt buộc `content_json=NULL` |
| Cấp/dạng | `jlpt_level` và `question_type` cùng NULL hoặc cùng có giá trị, cặp phải tồn tại trong `jlpt_level_question_types`; đọc quy tắc ở `jlpt_question_types` |
| Media | `assets(id, kind, storage_key, media_type, sha256, byte_size)`; id/khóa lưu trữ là phiên bản bất biến. Trigger cấm UPDATE/DELETE và cấm dùng lại id/storage_key |
| Tình trạng đủ điều kiện | Suy ra từ `bank_ready_groups`, gồm `jlpt_options_valid`; không có cột `status`, `is_ready` hay `published_at` |
| Đề đã tạo | `exam_groups.group_id` tham chiếu nhóm và `payload_json` chứa snapshot. Không sửa snapshot để đồng bộ với ngân hàng |

Không giả định có `updated_at`, revision ngân hàng, lịch sử phiên bản nhóm hoặc bảng upload. SQL dùng cột có thật; trạng thái tạm và tiến độ upload thuộc bộ nhớ/tệp tạm của server. Contract DTO/action được khai báo ở [protocol.md — API admin](protocol.md#74-admin-quản-lý-ngân-hàng-câu-hỏi); 15 action quản trị dùng chung hệ action/envelope với 29 action thi/luyện tập, kiểm tra quyền riêng ở handler/dịch vụ admin.

### T09.2.1 — Tạo question_bank.h, DTO và đặc tả action admin

**Phụ trách:** Việt. **Đầu ra đã có:** [question_bank.h](../server/include/question_bank.h), DTO ở [models.ts](../client/src/shared/models.ts), request/response ở [protocol.ts](../client/src/shared/protocol.ts), API ở [desktop.ts](../client/src/shared/desktop.ts)/[ipc.ts](../client/src/shared/ipc.ts), hàm free trong `src/common/models.c` và [contract 15 API admin](protocol.md#74-admin-quản-lý-ngân-hàng-câu-hỏi). C include/link/test bộ nhớ và TypeScript typecheck đã pass. T07 là phụ thuộc khi thực thi kiểm tra quyền; registry, repository/service/handler, runtime validation và IPC/route vẫn triển khai ở các bước sau.

- [x] Tạo `question_bank.h` với include guard, người phụ trách/tổng quan đầu file; tách API nhóm, chủ đề, danh mục và media admin. Khai báo chữ ký các hàm `bank_*` trong T09.2.2–T09.2.6; chưa viết nghiệp vụ trong task này.
- [x] Khai báo `require_admin_tx` ở `permissions.h` của Việt; hàm free cho từng DTO sở hữu chuỗi/mảng và kiểu kết quả validate. Thống nhất con trỏ input/output, tham số now, mã lỗi và transaction theo README include.

- [x] Khai báo contract admin dùng chung action/envelope version 1, quyền, payload/response, giới hạn kích thước, phân trang, lỗi, quy tắc sửa nhóm và tải media trong protocol chính. Shared types và API Preload dự kiến đã có, chưa thay đổi API Preload đang chạy.
- [x] Định nghĩa `BankFilter`, `BankGroupInput`, `BankQuestionInput`, `BankGroupSummary`, `BankGroupDetail`, `BankGroupPage`, `BankWriteResult`, `BankAssetPage`, `BankAssetChunk` và hàm free tương ứng trong `question_bank.h`/shared types. Dùng lại `Topic` và `AssetMetadata` khi phù hợp.
- [x] `BankGroupInput` chứa metadata nhóm, mảng stimuli, questions và options; câu có topic_id riêng, correct_option_position và is_active. ID câu/nhóm mới do server cấp.
- [x] `BankGroupSummary` có số câu, is_referenced, eligible_now và jlpt_options_valid nullable. Bộ lọc phân biệt cấp câu/nhóm và omit/null; implementation EXISTS sẽ làm ở repository T09.2.3.
- [x] Chốt phân trang limit 1..100/offset, thứ tự nhóm/chủ đề id giảm dần, asset id tăng dần; nhóm đầy đủ phải vừa frame 1 MiB, vượt trần trả PAYLOAD_TOO_LARGE.
- [x] Đặc tả 15 action quản trị nhóm, chủ đề, danh mục dạng và upload/xem trước media riêng. GET_ASSET của Quân vẫn cần exam_id/phần thi; không dùng nó để xem trước nhóm chưa đưa vào đề.
- [x] Chốt mã lỗi theo contract; dùng mã sẵn có, không lộ SQL.
- [x] T01 chốt đủ 44 tên action trong protocol.h và helper đổi tên/nhận diện; request/response admin gộp vào kiểu chung TypeScript. Mặc định upload đã có ở NQ_BANK_UPLOAD_DEFAULT_LIMITS: 100 MiB/file, chờ 120 giây giữa các chunk, tối đa 2 upload đồng thời.
- [x] T03 có kiểm tra kiểu/trường payload runtime cho BANK_* theo contract chung, chưa kiểm tra quyền hoặc dữ liệu DB.
- [x] T09.2.7 hoàn thiện validator nghiệp vụ/handler admin và đăng ký router khi có handler thực tế, rồi nối Main/Preload/UI và kiểm thử runtime/IPC. Không tạo handler giả trả thành công; chỉ thêm phương thức vào DesktopAPI khi Main/Preload đã nối đầy đủ.

**Xong khi:** header C include/compile được; DTO TypeScript typecheck được; chữ ký và contract khớp cột DB v6, khai báo rõ mọi action cần admin. Test kiểm tra dữ liệu runtime ở codec/handler và test chặn user thường hoàn thiện cùng các task nghiệp vụ tiếp theo. Không đánh dấu đã có API chạy thật chỉ vì đã khai báo tên hàm/action.

### T09.2.2 — Quyền admin và danh mục soạn câu hỏi

| Hàm cần viết | Thao tác cụ thể |
| --- | --- |
| `require_admin_tx(context, request_context, now, out_user, error)` | Đã có ở T07, chỉ tái sử dụng. Dùng transaction của caller, gọi kiểm tra phiên hiện tại rồi đọc `users.role`; chỉ chấp nhận admin. User đầu ra thuộc caller |
| `repo_bank_list_topics_tx(db, page, out, error)` | SELECT từ topics, có phân trang |
| `repo_bank_create_topic_tx(db, name, out, error)` | INSERT topics, lấy id mới; tên trùng/không hợp lệ là lỗi nhập |
| `repo_bank_update_topic_tx(db, topic_id, name, out, error)` | UPDATE name, giữ nguyên id và tham chiếu; id không có là lỗi nhập |
| `repo_bank_get_type_catalog_tx(db, out, error)` | Đọc jlpt_question_types và jlpt_level_question_types: code/category/position/option_count/selection_unit cùng các cấp được dùng |
| `service_bank_list_topics`, `bank_create_topic`, `bank_update_topic`, `service_bank_get_type_catalog` | Dịch vụ tự mở transaction đọc/ghi tương ứng, gọi require_admin_tx, gọi repository rồi commit |

Đây là danh mục soạn câu hỏi, đọc được cả dạng chưa có câu nào trong kho. LIST_QUESTION_TYPES của Quân chỉ liệt kê kho sẵn sàng phục vụ chọn đề nên không thay thế danh mục admin. Không mở API sửa các bảng quy tắc JLPT/thời lượng ở task này. topics không có is_active; chỉ thêm/đổi tên, chưa giao chức năng tắt hoặc xóa chủ đề đang được questions/exams tham chiếu.

#### Bàn giao T09.2.2 — danh mục admin phía server

- [x] `src/question_bank/questions/bank_repository.c`: repo_bank_list_topics_tx, repo_bank_create_topic_tx, repo_bank_update_topic_tx, repo_bank_get_type_catalog_tx dùng statement có bind và transaction caller. Chủ đề id DESC, limit+1 để xác định has_more; đổi tên không thay ID hoặc tham chiếu. Danh mục lấy đủ 21 dạng/cấp từ hai bảng JLPT, theo position và levels N1..N5, không phụ thuộc câu hỏi sẵn sàng.
- [x] `bank_service.c`: bốn service tự mở transaction đọc/ghi, gọi require_admin_tx của T07 để đọc lại phiên/role. Không tin user_id/role trong payload hoặc snapshot client. Commit lỗi rollback; BEGIN lồng bị từ chối và không rollback transaction caller. Chỉ chuyển quyền sở hữu DTO sau commit.
- [x] `bank_validation.c`: kiểm tra UTF-8/NUL, trim khoảng trắng Unicode hai đầu, giữ nguyên hoa/thường và nội dung giữa tên; tên rỗng/sai/trùng hoặc ID thiếu trả INVALID_PAYLOAD. Không thêm giới hạn ký tự tùy ý; frame V1 vẫn là giới hạn byte. Tên trùng tuân theo UNIQUE của topics trong DB v6.
- [x] Tạo/sửa dự trù kích thước response theo JSON escape, ID và envelope tối đa trước COMMIT; vượt 1 MiB trả PAYLOAD_TOO_LARGE và rollback. Với danh sách, service chỉ chặn payload đã vượt trần; handler dùng codec đo toàn response theo request_id/action/server_time thực tế, không dự trù envelope cực đại làm từ chối trang hợp lệ. Trang thật sự vượt frame trả lỗi, không tự cắt thiếu items; response dở được giải phóng.
- [x] `bank_handler.c`: handle_bank_list_topics/create_topic/update_topic/get_type_catalog xuất đúng Page<Topic>, {topic} và {items: BankType[]}. Pagination chỉ mặc định khi omit; trường bổ sung bị bỏ qua. Kiểm tra envelope trước nghiệp vụ; không phát event danh mục, không có SQL trong handler.
- [x] Doxygen cho tám API repository/service tại question_bank.h và bốn handler đã triển khai; hàm xử lý dài có chú thích các bước. Không đổi chữ ký T01, không sửa phần khai báo các API admin chưa triển khai.
- [x] Makefile có test-bank-catalog; test chung/sanitizer bao gồm module này. bank_catalog_test.c có 15 nhóm kiểm thử trên schema.sql v6 thật: quyền hiện tại, phiên/generation/hết hạn/thu hồi, Unicode/duplicate, pagination, catalog khi kho rỗng, reference, request/response codec, frame, nested transaction, commit veto, BUSY/commit BUSY và lỗi SQL. DB mặc định trong RAM; chỉ test khóa DB dùng file tạm tự dọn, không dùng server/data.
- [x] Regression PR #18: tạo chủ đề sát trần qua handler CREATE rồi đọc bằng LIST limit=1 qua handler/codec thật, với tên ASCII/tên chứa dấu nháy phải escape, request ID thường/tối đa và has_more. Test thêm dữ liệu import có payload vừa trần nhưng toàn response vượt trần: handler trả PAYLOAD_TOO_LARGE, output/batch rỗng, không đổi DB. Kiểm tra trước COMMIT của tạo/sửa giữ nguyên; không đổi schema, contract wire hoặc code Quân.

**Phần Quân tích hợp ở T09.2.7:** đã đăng ký `BANK_LIST_TOPICS`, `BANK_CREATE_TOPIC`, `BANK_UPDATE_TOPIC` và `BANK_GET_TYPE_CATALOG`. Kiểm thử TLS xác nhận cả bốn lệnh, lỗi dành cho kết nối chưa đăng nhập/user thường, và quyền thay đổi theo role hiện tại trong DB. Các route admin tiếp theo được nối khi có handler.

**Còn lại của Việt:** T09.2.3 trở đi cho nhóm/câu hỏi, media/upload, API client và UI. Không thêm Main/Preload/Renderer hoặc chuyển PlannedBankDesktopAPI sang DesktopAPI ở T09.2.2. Hướng dẫn kiểm tra ở [development.md](development.md#10-danh-mục-admin-ngân-hàng).

### T09.2.3 — Đọc ngân hàng đầy đủ, kể cả nhóm bị tắt

| Hàm cần viết | Thao tác cụ thể |
| --- | --- |
| `repo_bank_list_questions_tx(db, filter, out, error)` | SELECT question_groups, đếm câu, áp filter và has_more; thêm eligible_now từ bank_ready_groups |
| `repo_bank_get_question_tx(db, group_id, out, error)` | Đọc trực tiếp question_groups, stimuli, questions, question_options; xếp position tăng dần, trả cả đáp án đúng/transcript cho admin |
| `repo_bank_group_is_referenced_tx(db, group_id, out_referenced, error)` | EXISTS trên exam_groups với mọi trạng thái đề, kể cả đề đang chờ |
| `repo_bank_get_question_readiness_tx(db, group_id, out, error)` | Đọc bank_ready_groups để lấy điều kiện chọn hiện tại và jlpt_options_valid; không có dòng thì eligible_now=false |
| `service_bank_list_questions(context, request_context, filter, now, out, error)` | Transaction đọc + quyền admin + repository trang |
| `service_bank_get_question(context, request_context, group_id, now, out, error)` | Transaction đọc + quyền admin + chi tiết nhóm và tình trạng được tham chiếu |

Không dùng bank_group_payloads làm API đọc toàn bộ ngân hàng: view chỉ có nhóm sẵn sàng và còn chứa storage_key nội bộ. DTO admin lấy trường cần thiết từ các bảng; không gửi storage_key hoặc đường dẫn server cho Renderer.

#### Bàn giao T09.2.3 — đọc nhóm ngân hàng phía server

- [x] `bank_repository.c`: triển khai `repo_bank_list_questions_tx`, `repo_bank_get_question_tx`, `repo_bank_group_is_referenced_tx`, `repo_bank_get_question_readiness_tx` trên DB v6. Đọc nhóm/câu đang tắt, nhóm rỗng và nhóm chưa đủ điều kiện từ bảng gốc; chỉ readiness lấy từ `bank_ready_groups`. Không sửa schema hoặc các view/bộ ghép.
- [x] Filter cấp câu dùng cùng một `EXISTS`; không lấy nhóm chỉ vì mỗi câu khớp một điều kiện khác nhau. Omit không lọc; null cấp/dạng lọc custom, null độ khó nhóm lọc nhóm chưa gắn mức. ID giảm dần, limit mặc định 20, miền 1..100, offset không âm trong miền JS an toàn; lấy limit+1 cho has_more.
- [x] Chi tiết đọc instructions/transcript/difficulty/is_active, stimuli, questions, options và metadata asset được tham chiếu. Ngữ liệu/câu/lựa chọn theo position tăng dần, asset theo id; có topic_id, difficulty, is_active, correct_option_position và ID câu. Không lọc bỏ câu tắt, không thay null bằng chuỗi rỗng. Asset không trùng và không mang storage_key; không đọc byte tệp.
- [x] `is_referenced` kiểm tra mọi `exam_groups`, bao gồm đề đang chờ. `eligible_now=false` và `jlpt_options_valid=null` khi không có dòng readiness; false ở jlpt_options_valid vẫn có thể hợp lệ cho custom. Không tự viết lại quy tắc JLPT/ghép đề trong module admin.
- [x] `bank_service.c`: `service_bank_list_questions` và `service_bank_get_question` mở transaction đọc, gọi `require_admin_tx` để xác minh DB/role hiện tại rồi đọc cùng snapshot; chỉ trả DTO sau COMMIT. Lỗi giải phóng dữ liệu đọc dở, không rollback transaction có sẵn của caller.
- [x] `bank_handler.c`: `handle_bank_list_questions` và `handle_bank_get_question` ánh xạ DTO vào envelope V1, bỏ qua trường bổ sung; kiểm tra kiểu khi gọi trực tiếp. `QUESTION_NOT_FOUND` cho group_id không có; không phát event. Handler đo toàn bộ response theo envelope thực tế bằng codec, vượt 1 MiB trả `PAYLOAD_TOO_LARGE` và không giữ response thành công dở.
- [x] Repository giới hạn dữ liệu đọc bằng cận dưới kích thước wire, không dùng envelope dự trù để từ chối nhóm còn vừa trần. Document JSON được compact khi sao chép; whitespace từ dữ liệu import không làm sai giới hạn wire. Không chia nhỏ nhóm hoặc thêm giới hạn số câu riêng ngoài protocol.
- [x] `bank_groups_test.c` có 15 nhóm test trên schema v6 RAM và file tạm cho BUSY/snapshot: quyền/role/phiên/generation, pagination/filter cùng câu, omit/null, nhóm tắt/rỗng/readiness, thứ tự và bộ nhớ độc lập/tăng mảng lồng nhau, media dedup/không lộ đường dẫn, tham chiếu đề đang chờ, handler/codec request/response, frame đúng trần/vượt trần/escape, dữ liệu import, transaction lồng/COMMIT lỗi/SQL lỗi và snapshot khi kết nối khác cập nhật. Makefile test/sanitize có thêm bộ này; lệnh riêng `make -C server test-bank-groups`.
- [x] Regression PR #20: `BANK_LIST_QUESTIONS` kiểm tra topic_id tồn tại trong `topics` ở cùng snapshot sau xác minh admin; ID thiếu trả `INVALID_PAYLOAD` theo protocol 7.4.5, kể cả offset ngoài kết quả. Chủ đề tồn tại nhưng chưa có câu/nhóm hoặc không khớp các filter khác vẫn trả trang rỗng. Test repository/service/handler và response lỗi qua codec; anonymous/user vẫn nhận lỗi quyền trước kiểm tra tồn tại. Test WAL xác nhận topic được tạo bởi kết nối khác sau khi snapshot mở chưa được thấy cho đến lần đọc mới. Không sửa protocol hoặc code Quân.

**Tích hợp của Quân ở T09.2.7:** router đã nối `BANK_LIST_QUESTIONS` và `BANK_GET_QUESTION` vào hai handler của T09.2.3. Test TLS kiểm tra thứ tự HELLO/xác thực, quyền admin hiện tại, danh sách và chi tiết nhóm đã tắt, cùng mã lỗi cho ID chủ đề hoặc nhóm không tồn tại.

**Phần tiếp nối của Việt:** T09.2.4 đã có phần ghi nhóm/câu/options ở tầng C bên dưới; bật/tắt ở T09.2.5, media/upload ở T09.2.6 và API client/UI ở T09.2.7. Không chuyển PlannedBankDesktopAPI vào DesktopAPI trong lượt đọc server này. Hướng dẫn kiểm thử ở [development.md](development.md#11-đọc-nhóm-ngân-hàng-admin-t0923).

### T09.2.4 — Thêm/sửa nhóm, câu và lựa chọn trong một transaction

| Hàm cần viết | Thao tác cụ thể |
| --- | --- |
| `bank_group_validate_input(input, out_issues, error)` | Kiểm tra document/nodes, mảng/position, kiểu và giới hạn số, target_ref_id, option/correct_option_position; không đọc DB |
| `bank_group_prepare_edit(detail, out_edit, error)` / `bank_group_edit_free` | Chuyển DTO đã đọc thành input biên tập mượn document/chuỗi; sở hữu mảng riêng, chuẩn hóa stimuli.position theo thứ tự cũ để lưu dữ liệu v6 có vị trí hổng |
| `bank_group_validate_links_tx(db, input, out_issues, error)` | Kiểm tra topic tồn tại, cặp cấp/dạng, asset_version_id và kind; mượn transaction caller |
| `repo_bank_create_question_tx(db, input, out_group_id, error)` | INSERT question_groups, stimuli, questions và question_options; id câu mới lấy từ DB |
| `repo_bank_update_question_metadata_tx(db, group_id, input, error)` | UPDATE instructions_json/transcript/difficulty/is_active của nhóm chưa bị đề tham chiếu |
| `repo_bank_update_question_replace_children_tx(db, group_id, input, error)` | Với nhóm chưa bị tham chiếu: xóa options của câu cũ, xóa questions rồi stimuli; ghi lại toàn bộ stimuli/questions/options và lấy ID câu mới |
| `service_bank_create_question(context, request_context, input, now, out_result, error)` | Một BEGIN IMMEDIATE: quyền admin, validate, chèn aggregate, kiểm tra nếu bật, commit và trả BankWriteResult; client tải lại chi tiết |
| `service_bank_update_question(context, request_context, group_id, input, now, out_result, error)` | Một BEGIN IMMEDIATE: quyền admin, đọc nhóm và kiểm tra tham chiếu; sửa trực tiếp hoặc tạo nhóm mới theo quy tắc bên dưới |

- [x] Khóa ngoại `(questions.id, correct_option_position)` đến question_options là DEFERRABLE INITIALLY DEFERRED: chèn câu trước rồi options trong cùng transaction; chỉ báo thành công sau COMMIT. Không tự bật/tắt foreign_keys hoặc dùng REPLACE để né lỗi.
- [x] Nhóm chưa được exam_groups tham chiếu được sửa tại chỗ; giữ ID nhóm; ID câu được DB cấp khi thay toàn bộ nội dung, client đọc lại bằng BANK_GET_QUESTION. Khi bỏ một câu/lựa chọn, sửa correct_option_position và vị trí cùng transaction, không để đáp án trỏ lựa chọn bị xóa.
- [x] Nhóm đã có bất kỳ tham chiếu exam_groups nào: tạo nhóm/ID câu mới từ nội dung sửa, đặt nhóm cũ is_active=0 trong cùng transaction, giữ nguyên câu cũ và snapshot. `BankWriteResult` trả group_id thực tế, previous_group_id và created_version để UI chuyển sang nhóm mới. Đây là kết quả thao tác, không giả định DB có cột version/parent_id.
- [x] Quy tắc tạo nhóm mới khi đã được tham chiếu là lựa chọn ở tầng dịch vụ để bảo vệ dữ liệu, không phải trigger buộc ngân hàng bất biến. Kiểm tra tham chiếu và ghi phải nằm trong cùng BEGIN IMMEDIATE; không kiểm tra trước transaction rồi mới cập nhật.
- [x] Không xóa cứng nhóm đã dùng, không sửa exam_groups/answers/attempts từ API admin hoặc tính lại dữ liệu của các view room_results/attempt_history. Phòng đang chờ có snapshot cũ sẽ được Quân ghép/kiểm tra lại khi START_ROOM; admin không sửa thay plan của phòng.
- [x] Ghi dạng lưu tạm bằng is_active=0, không tạo cột status='draft'. Mọi dòng vẫn phải thỏa CHECK/FK của DB; không thể commit câu thiếu lựa chọn được trỏ bởi correct_option_position. Bản lưu tạm có thể chưa thỏa view bank_ready_groups.
- [x] Schema chưa có revision để chống ghi đè giữa nhiều admin. Đặc tả T09.2.1 phải ghi rõ chưa có optimistic locking; UI tải lại sau lưu, không gửi lại thao tác ghi khi mất response. Không thêm tham số expected_revision giả định có cột tương ứng.

#### Bàn giao T09.2.4 — thêm/sửa nhóm phía server

- `bank_group_validation.c`: `bank_group_validate_input` và `bank_group_validate_links_tx`. Kiểm tra UTF-8/NUL trước khi tạo chuỗi, parse document một lần rồi dùng lại `protocol_validate_request_payload` của T03 trên cây JSON để kiểm tra kiểu/nodes/số nguyên; không serialize rồi parse lại để kiểm tra kiểu. Kiểm tra vị trí, đáp án, ID node duy nhất và target đúng nguồn. Mảng không cần gửi theo thứ tự nhưng position phải đủ 1..count. Link topic, cặp cấp/dạng, asset và kind được kiểm tra trong snapshot caller. `BankValidation` sở hữu issues kể cả khi lỗi, không trả issues trong wire details.
- `bank_group_write.c`: ba repository `repo_bank_create_question_tx`, `repo_bank_update_question_metadata_tx`, `repo_bank_update_question_replace_children_tx`. Caller quản lý transaction và rollback; hai hàm sửa tại chỗ từ chối nhóm đã có exam_groups. Chèn câu trước options để dùng FK hoãn của DB v6; không dùng REPLACE hoặc thay foreign_keys. Document compact, giữ trường/trình bày V1 và bỏ trường mở rộng chưa biết.
- `bank_service.c`: `service_bank_create_question`/`service_bank_update_question` xác minh lại phiên/role bằng `require_admin_tx` trong BEGIN IMMEDIATE. Kiểm tra tham chiếu và ghi cùng transaction. Nhóm chưa tham chiếu giữ group_id, thay con bằng ID DB cấp. Nhóm đã tham chiếu tạo aggregate mới rồi tắt nhóm cũ; không sửa stimuli/câu/options cũ, snapshot, answers/attempts hoặc kết quả.
- Nhóm tắt có thể chưa đủ điều kiện kho (rỗng, chưa đủ options/slot/ngữ liệu), nhưng phải thỏa cấu trúc và CHECK/FK. Nhóm bật phải có dòng bank_ready_groups trước COMMIT; jlpt_options_valid=false vẫn được dùng cho custom. Không thêm trần số câu cố định; test có nhóm 501 câu.
- Trước COMMIT, service tải lại đầy đủ nhóm và dùng serializer admin chung từ `bank_handler.c` để kiểm tra response BANK_GET_QUESTION với request_id/server_time dài nhất. Hai helper nội bộ `bank_group_detail_json`/`bank_group_readback_fits` dùng chung ánh xạ, không thêm handler ghi. Không lưu nhóm rồi mới phát hiện không đọc lại được vì frame. COMMIT lỗi FK trả INVALID_PAYLOAD; lỗi DB khác giữ INTERNAL_ERROR/SERVER_BUSY. Mọi lỗi rollback cả bản mới và cờ bản cũ.
- `bank_write_test.c` có 17 nhóm test trên schema/demo v6: CRUD, bản nháp/readiness/JLPT ba hoặc bốn lựa chọn theo catalog, nội dung/target/Unicode/extension V1, links media, ★, quyền/phiên/role, transaction lồng, tạo phiên bản cho đề chờ/đã đóng, rollback ghi/COMMIT/FK, DB bận, nhóm lớn, biên response đúng 1 MiB, lỗi cấp phát, đọc/lưu nhóm nháp lồng sâu, ngữ liệu v6 có vị trí hổng và ownership/cấp phát input biên tập. ASan/UBSan chạy qua `make -C server sanitize-bank-write`; test mới được thêm vào test/sanitize chung.

**Regression phân loại cấp phát:** input hợp lệ nhưng thiếu bộ nhớ phải trả INTERNAL_ERROR, không thêm issues dữ liệu. Builder JSON truyền riêng mã lỗi; parser document đối chiếu cả mã Jansson và ENOMEM từ allocator POSIX (Jansson có nhánh báo syntax khi malloc thất bại). Bitmap position trả AppErrorCode để phân biệt calloc lỗi với vị trí sai. Encoder dự trù đọc lại nhận DTO do server dựng nên lỗi INVALID_PAYLOAD nội bộ được đổi thành INTERNAL_ERROR. Chỉ chuyển khai báo validator payload T03 có sẵn sang protocol.h của Việt; không đổi xử lý request trên socket hoặc parser. Test quét lần lượt điểm cấp phát JSON của validator/service bằng allocator Jansson, mô phỏng ba bitmap qua linker wrap calloc chỉ trong test, xác nhận rollback nếu hết bộ nhớ sau khi đã tạo nhóm mới/tắt nhóm cũ và xác nhận thao tác thành công sau khi phục hồi allocator. Không thêm hook lỗi vào production.

**Regression PR #25 — độ sâu document:** bỏ trần 128 tầng riêng trong bước thu ID/target của validator ghi. Document ở cả đọc và ghi đều qua Jansson với cùng tùy chọn JSON_REJECT_DUPLICATES; ghi tiếp tục chịu CHECK JSON của SQLite v6, kiểm tra nội dung/liên kết và frame 1 MiB. Không thêm giới hạn tầng thấp hơn trong bước duyệt node để từ chối dữ liệu v6 mà luồng đọc vẫn xử lý được. Test tạo nhóm nháp trực tiếp trên DB với instructions, stimuli, prompt có target và option có media ở 129/256/480 tầng paragraph; đọc bằng service_bank_get_question, dựng lại input từ DTO đã đọc, lưu nguyên nhóm và đọc lại để đối chiếu nội dung, target, đáp án, metadata media và group_id. Target sai vẫn bị từ chối. Không sửa parser chung, schema, bộ ghép hoặc nghiệp vụ phòng thi.

**Regression PR #25 — vị trí ngữ liệu v6:** `bank_group_prepare_edit` trong bank_service.c chuyển `BankGroupDetail` sang `BankGroupEdit`: tạo mảng stimuli/questions/options riêng, mượn nguyên chuỗi/document từ DTO nguồn. Giữ nguồn sống đến khi gọi xong service ghi; dùng bank_group_edit_free trước hoặc sau khi free nguồn (hàm free chỉ dọn mảng), không dùng input sau khi nguồn đã giải phóng. Helper sắp stimuli theo position cũ rồi đánh lại 1..n; từ chối vị trí nguồn không dương hoặc trùng. Không sửa DTO nguồn, không thay position câu/options, nội dung hoặc ID node/target; không đọc/ghi DB, không kiểm quyền thay service. Validator/wire vẫn bắt buộc 1..n, không tự chấp nhận request bị hổng.

Test đọc nhóm demo 30 có stimuli.position=2 nhưng vẫn bank_ready_groups, chuẩn bị input rồi chỉ đổi transcript và lưu thành phiên bản mới: ngữ liệu mới có position=1, câu/target/đáp án/nội dung giữ nguyên, ngữ liệu cũ vẫn position=2 và snapshot/kết quả không đổi. Test nhóm chưa tham chiếu có vị trí 2/7 lưu tại chỗ thành 1/2 theo đúng thứ tự. Có thêm test nguồn mảng đảo thứ tự, nguồn trùng/không dương, ba điểm calloc lỗi với output rỗng, nguồn không đổi và free lặp an toàn; regression document lồng sâu dùng cùng helper thật thay vì tự ánh xạ trong test.

**Tích hợp sau ở T09.2.7:** Việt viết `handle_bank_create_question` và `handle_bank_update_question`, chuyển wire DTO sang BankGroupInput (borrowed strings cần sống đến hết lời gọi), giải phóng JSON/buffer tạm, trả đúng BankWriteResult. Khi C biên tập DTO đã đọc, dùng bank_group_prepare_edit rồi lưu edit.input và dọn bank_group_edit_free. Khi làm client/UI biên tập, áp dụng cùng quy tắc sắp position ngữ liệu cũ rồi đánh lại 1..n trên bản sao trước khi gửi; không đổi response đọc hoặc nới validator handler để tự sửa input mạng sai. Quân đăng ký hai route khi có handler thật. Hiện chưa có handler/route ghi, Main/Preload hoặc UI ghi; không gửi TCP hai action này để nghiệm thu T09.2.4. Không đánh dấu T09.2.5/T09.2.6/T09.2.7 xong theo phần ghi này. Cách chạy test tại [development.md](development.md#ghi-nhóm-ngân-hàng-admin-t0924).

### T09.2.5 — Bật/tắt nhóm và kiểm tra kho dùng được

| Hàm cần viết | Thao tác cụ thể |
| --- | --- |
| `repo_bank_set_question_active_tx(db, group_id, active, error)` | UPDATE question_groups.is_active; không thay is_active của các câu một cách ngầm định |
| `service_bank_set_question_active(context, request_context, group_id, active, now, out, error)` | Một transaction ghi + quyền admin; bật rồi kiểm tra view và frame công khai trước commit, tắt thì giữ nguyên nội dung/tham chiếu |

- [x] Khi bật, tạm đặt is_active=1 trong transaction rồi kiểm tra tồn tại ở bank_ready_groups; lỗi thì rollback cả cờ bật. View đã lọc is_active nên không kiểm tra view khi nhóm còn tắt rồi kết luận nội dung sai.
- [x] Kiểm tra riêng payload công khai của nhóm bằng exam_plan_group_fits trước khi commit bật; dự phòng metadata tối đa V1, vượt frame trả PAYLOAD_TOO_LARGE và rollback. Không áp trần raw snapshot/admin detail lên transcript riêng tư, không chặn thao tác tắt vì nội dung quá lớn.
- [x] Đối chiếu đầy đủ các điều kiện view: vị trí câu/options liền mạch, mọi câu active, tối thiểu hai options, đáp án đúng tồn tại, cùng cấp/dạng hoặc cùng custom NULL, target/ID tham chiếu duy nhất, node hợp lệ, asset đúng kind, ngữ liệu đọc/nghe và cấu trúc ★.
- [x] jlpt_options_valid=false vẫn có thể hợp lệ cho đề custom; service trả đúng flag để phân biệt với kho dùng được cho JLPT. Lấy option_count/selection_unit từ catalog, không cố định mọi dạng đều bốn lựa chọn. Phần hiển thị flag trên UI thuộc T09.2.7, chưa triển khai ở lượt server này.
- [x] difficulty nhóm được NULL; difficulty câu không được NULL. Bộ ghép dùng selection_difficulty theo selection_unit của view; admin không tự ghi trường selection_difficulty hoặc question_count vào bảng nhóm.

#### Bàn giao T09.2.5 — bật/tắt nhóm phía server

- `repo_bank_set_question_active_tx` trong bank_repository.c chỉ UPDATE question_groups.is_active bằng ID bind, không đổi cờ từng câu, nội dung, difficulty, assets hoặc exam_groups. Yêu cầu transaction caller, không tự commit/rollback hoặc kiểm quyền. ID sai miền trả INVALID_PAYLOAD; ID không tồn tại trả QUESTION_NOT_FOUND; gọi lặp trên nhóm hợp lệ vẫn thành công.
- `service_bank_set_question_active` trong bank_service.c mở BEGIN IMMEDIATE rồi gọi require_admin_tx để xác minh phiên/role hiện tại. Sau UPDATE mới đọc summary và bank_ready_groups qua helper nội bộ repo_bank_get_question_summary_tx. Bật mà không có dòng sẵn sàng trả INVALID_PAYLOAD; helper repo_bank_group_public_fits_tx tiếp tục kiểm tra frame công khai và trả PAYLOAD_TOO_LARGE nếu vượt trần. Mọi lỗi rollback cờ; tắt không yêu cầu nhóm sẵn sàng hoặc đo frame, không tự tắt/bật các câu. Chỉ chuyển summary sau COMMIT; lỗi ghi/đọc/COMMIT rollback, BEGIN lồng không rollback transaction caller.
- Trả đủ BankGroupSummary: id, question_count, difficulty nullable, is_active, is_referenced, eligible_now và jlpt_options_valid nullable. Nhóm tắt trả eligible_now=false, jlpt_options_valid=null. Nhóm bật có jlpt_options_valid=false vẫn được dùng cho custom; không cố định bốn lựa chọn hoặc tự gán difficulty nhóm NULL. Summary không sở hữu buffer cần free.
- Bật/tắt không tạo phiên bản nội dung mới dù nhóm đã được đề tham chiếu; việc tắt chỉ loại nhóm khỏi kho chọn mới. Giữ nguyên nội dung, stimuli/questions/options, snapshot, answers/attempts, revision và kết quả cũ. Không phát ROOM_UPDATED/ROOM_LIST_UPDATED vì không đổi RoomSummary của phòng hiện có; phòng chờ vẫn được Quân kiểm tra/ghép lại ở START_ROOM.
- Không gọi repo_bank_get_question_tx hay validator nhập nội dung. Khi bật, helper repo_bank_group_public_fits_tx mượn snapshot từ bank_group_payloads trong cùng transaction và gọi lại exam_plan_group_fits của Quân, dự phòng group_position/các số metadata phần thi bằng MaxSafeInt cùng SECTION_KNOWLEDGE_READING (tên phần dài nhất V1). Chỉ đo phép chiếu GET_EXAM_SECTION, không dùng độ dài snapshot/admin detail: transcript lớn và stimuli.position hổng của dữ liệu v6 vẫn bật được khi view và frame công khai hợp lệ. Không áp thêm điều kiện biên tập T09.2.4. Snapshot do DB dựng mà không parse được được phân loại INTERNAL_ERROR; statement được dọn cả khi phép đo lỗi.
- `bank_status_test.c` có 12 nhóm test và 21 ca readiness: bật/tắt/lặp, custom/JLPT ba/bốn lựa chọn, nhóm difficulty NULL, câu bị tắt, nhóm rỗng, vị trí câu/options, cấp/dạng, target trùng/sai, nodes, media/loại media, ngữ liệu đọc/nghe và ★. Test quyền/phiên/role/key, DB bận ở BEGIN và COMMIT, COMMIT veto, lỗi SQL, transaction lồng, output rỗng, nhóm v6 lớn và bảo toàn snapshot/kết quả. Regression frame: instructions/stimuli/prompt/options quá lớn bị từ chối bật và rollback, nhóm khác cùng quota vẫn ghép được; nhóm quá cỡ đã bật vẫn tắt được, gọi bật lặp lỗi giữ cờ cũ. Kiểm tra biên frame vừa đủ và thêm một byte, transcript riêng tư lớn vẫn hợp lệ dù raw snapshot vượt trần, lỗi đọc view payload rollback. Fixture schema/demo v6 trong RAM, ca BUSY dùng file /tmp tự dọn; ca đáp án thiếu cố ý nhập dữ liệu FK sai chỉ trong DB test. Test/sanitize chung đã bao gồm bộ trạng thái, có lệnh riêng test-bank-status/sanitize-bank-status.

**Tích hợp T09.2.7 tiếp theo:** Việt viết handle_bank_set_question_active, đọc đúng group_id/is_active, gọi service và trả `{group: BankGroupSummary}` theo serializer admin. Quân đăng ký route khi handler thật đã có. Lượt này chưa thêm handler/route, API Main/Preload hoặc UI trạng thái; không đánh dấu action đã chạy qua TCP. Không sửa schema v6, router/net, bộ ghép hoặc exam/assets của Quân. Cách chạy test tại [development.md](development.md#bậttắt-nhóm-ngân-hàng-admin-t0925).

### T09.2.6 — Media: tạo phiên bản mới, upload và xem trước admin

| Hàm cần viết | Thao tác cụ thể |
| --- | --- |
| `repo_bank_list_assets_tx(db, page, out, error)` / `service_bank_list_assets` | SELECT assets để chọn phiên bản đã có, phân trang; dịch vụ kiểm tra admin |
| `repo_bank_find_asset_tx(db, asset_id, out_access, error)` | Lấy metadata và storage_key cho server; có thể dùng AssetAccess của Quân, không trả đường dẫn cho UI |
| `repo_bank_insert_asset_tx(db, asset_version, out_metadata, error)` | Chỉ INSERT assets với id/storage_key mới; không có UPSERT/UPDATE/DELETE |
| `service_bank_upload_begin`, `service_bank_upload_chunk`, `service_bank_upload_finish`, `service_bank_upload_abort` | Upload vào tệp tạm, quản lý tiến độ trong RAM, giới hạn từng chunk/tổng tệp; finish tính metadata thực tế và đăng ký phiên bản mới |
| `service_bank_get_asset_chunk(context, request_context, input, now, out, error)` | Xem trước admin: xác thực role, đọc metadata rồi gọi helper đọc tệp thuần của Quân; ánh xạ kết quả sang BankAssetChunk không có exam_id |

- [x] Chốt mặc định ở T01/T09.2.1: NQ_BANK_UPLOAD_DEFAULT_LIMITS cho maximum_file_bytes=104857600 (100 MiB/file), idle_timeout_seconds=120, maximum_uploads=2 toàn server; client có DEFAULT_BANK_MAX_FILE_BYTES tương ứng. Chưa cần thêm tùy chọn CLI hoặc bảng DB.
- [x] Triển khai create/destroy/expire và workflow registry từ mặc định trên: id upload do server tạo, gắn với tài khoản/phiên; kiểm tra quyền mỗi request, dung lượng, offset/chunk và cách hủy. Chunk tối đa 49152 byte trước base64, frame tối đa 1 MiB. Thời gian chờ tính từ BEGIN/chunk hợp lệ gần nhất, không phải tổng thời gian upload. Không có bảng upload hoặc khôi phục tiến độ sau restart. Đã nối vòng đời registry vào app/loop khi tích hợp, có test khởi tạo, timer, shutdown và rollback khi khởi tạo lỗi.
- [ ] Client kiểm tra File.size trước khi đọc file; Main kiểm tra lại bytes.byteLength khi nhận IPC, gửi tuần tự từng chunk và chờ xác nhận; server kiểm tra giới hạn thực tế và ghi trực tiếp vào tệp tạm. Hủy/hết hạn giải phóng lượt upload; mất kết nối không xác định được tiến độ thì bắt đầu mới, upload cũ không hủy được sẽ được expire dọn. Khôi phục phiên đăng nhập không đồng nghĩa khôi phục upload.
- [x] Server sinh storage_key nằm trong thư mục media đã cấu hình, không dùng đường dẫn client gửi. Finish tính SHA-256 và byte_size từ tệp thực, kiểm tra kind/MIME bằng chữ ký/header định dạng hỗ trợ, không tin metadata client tự khai. Quân đã cung cấp cấu hình gốc media/helper đọc dùng chung; Việt triển khai workflow quản trị/upload.
- [x] Hoàn tất tệp mới trước khi INSERT metadata trong transaction; nếu DB lỗi, dọn đúng tệp mới do thao tác sở hữu. Dọn tệp tạm khi hủy/hết hạn; không sửa hoặc xóa file phiên bản đã đăng ký. File và DB không có transaction chung: test crash sau BEGIN và sau tạo hard link file mới, chấp nhận tệp mới mồ côi cần đối soát thay vì ghi đè file cũ. Cleanup gặp lỗi I/O không được xóa nhầm file khác.
- [x] API upload luôn tạo phiên bản mới, giữ nguyên asset cũ. Việc đổi asset_version_id trong document dùng lại service sửa nhóm T09.2.4, áp dụng tạo nhóm mới nếu đã có snapshot; thao tác picker/biên tập trên UI thuộc T09.2.7. Không thêm API sửa/xóa asset tại chỗ.
- [x] Không dùng bank_save_asset hoặc thao tác lưu ghi đè: trigger assets_immutable_update/assets_immutable_delete tiếp tục chặn. Preview admin xác minh quyền riêng rồi gọi asset_read_chunk có sẵn, không thay GET_ASSET phục vụ bài thi hoặc viết lại bộ đọc byte của Quân.
- [x] Header chốt `ServerConfig.media_root` và `asset_read_chunk(media_root, access, offset, length, out, error)` trả AssetChunkData không phụ thuộc đề; BankAssetChunk dùng lại kiểu đó. API thi thêm exam_id khi dựng response. Không truyền exam_id giả hoặc bỏ kiểm tra quyền admin. Phần đọc tệp/config thực tế triển khai ở T02/T10.

#### Bàn giao T09.2.6 — media/upload phía server

- Việt triển khai `bank_media_repository.c`, `bank_media_service.c`, `bank_upload.c`, header riêng `bank_media_internal.h`; API public giữ nguyên chữ ký trong question_bank.h, có Doxygen. Repository dùng transaction caller. Service tự mở/commit/rollback, xác minh DB/session/role hiện hành mỗi thao tác; chủ upload được so bằng user_id/session_id thực từ repo_check_bound_session_tx, không dùng identity payload hoặc snapshot context.
- `repo_bank_list_assets_tx`/`service_bank_list_assets`: metadata xếp id ASC, limit+1, có thể rút ngắn trang theo frame thực với request_id/server_time tối đa V1. Client tăng offset theo items.length khi has_more. `repo_bank_find_asset_tx` giữ storage_key nội bộ; `repo_bank_insert_asset_tx` chỉ INSERT ID/key mới, từ chối metadata sai/trùng và đảm bảo response FINISH/trang limit=1 vừa frame. Lỗi SQL ngoài ràng buộc dữ liệu vẫn INTERNAL_ERROR; không lộ SQL/path. `service_bank_get_asset_chunk` xác minh admin trong snapshot đọc, gọi helper asset_read_chunk của Quân và kiểm tra frame preview; không có exam_id, không tự cấp quyền bài thi.
- Registry một luồng, mặc định 100 MiB/file, 2 slot toàn server, 120 giây idle. Giữ ID ngẫu nhiên hex 64 ký tự, user_id/session_id, tiến độ, deadline và descriptor, không giữ token/password hoặc cả file trong RAM. BEGIN/CHUNK/ABORT dùng transaction đọc ngắn; FINISH dùng BEGIN IMMEDIATE. Chunk là byte đã giải mã dài 1..49152, offset phải bằng next_offset, không vượt khai báo; chỉ gia hạn sau ghi đủ. Ghi lỗi hủy slot vì có thể đã ghi một phần. FINISH thiếu byte giữ upload; BEGIN DB bận giữ nguyên upload. Lỗi sau kiểm đủ byte (MIME/hash/file/INSERT/COMMIT) hủy upload và dọn file mới, trả lỗi để client bắt đầu mới. FINISH/ABORT lặp sau hoàn tất trả INVALID_STATE.
- media_root phải tồn tại; module tự tạo `.bank-upload` và `bank-assets` nếu thiếu, từ chối symlink ở hai thư mục này. Mở tệp tạm O_EXCL/O_NOFOLLOW, ghi từng chunk với pwrite/EINTR; FINISH đối chiếu kích thước file, nhận diện PNG/JPEG/GIF/WebP, WAV/MP3/Ogg audio/FLAC và hash SHA-256 streaming bằng libsodium đã có. Alias MIME và giới hạn nhận diện header ghi tại protocol mục 7.4.4; không giải mã toàn bộ file. Công bố bằng hard link tên ngẫu nhiên mới và fsync trước INSERT; cleanup chỉ unlink đường dẫn còn trỏ đúng dev/inode của upload. Không ghi đè/xóa file đã COMMIT. Giữ mặc định media_root=sql để media demo tiếp tục đọc được; thư mục runtime mới dưới server/sql được gitignore. Không đổi config/schema hoặc thêm phụ thuộc thư viện.
- Expire/destroy chỉ dọn tệp tạm còn thuộc registry đang sống, không quét folder hoặc xóa asset đăng ký. ABORT không xóa được file trả INTERNAL_ERROR và giữ slot; expire sẽ thử dọn lại, upload hết hạn vẫn không được ghi tiếp. Destroy dọn best effort và đóng descriptor; crash/lỗi I/O có thể để file mồ côi cần đối soát thủ công giữa filesystem và bảng assets. Registry không sống qua restart; không hứa resume tiến độ upload. Không có transaction chung file/DB; tránh tự xóa file ngoài registry khi startup.
- `bank_media_test.c` có 14 nhóm test trên schema/demo v6 trong RAM và thư mục /tmp riêng: upload ảnh/audio thật, hash và ghép preview, phiên bản không trùng/không ghi đè, phân trang/giới hạn frame, quyền/role/expiry/revocation/chủ phiên, dung lượng/slot/offset/idle, nhiều chunk và EOF, MIME/header/alias/Ogg video, lỗi size thực, EINTR/ghi một phần/ENOSPC, lỗi fsync/link/SQL/COMMIT, DB bận ở BEGIN/COMMIT, symlink, transaction lồng, hủy/destroy và crash giữa file/DB. Linker wrappers chỉ nằm trong test; production không có hook giả. Test/sanitize chung đã bao gồm bộ mới, có target test-bank-media/sanitize-bank-media riêng.

**Regression phân loại lỗi đọc FINISH:** header_at trả AppErrorCode thay vì bool; detect_mime trả riêng mã lỗi và MIME nhận diện (NULL khi đọc thành công nhưng không khớp định dạng). EIO/EOF bất ngờ ở header đầu, codec Ogg/frame MP3 sau ID3 hoặc lượt đọc băm trả INTERNAL_ERROR; định dạng không hỗ trợ/MIME sai vẫn INVALID_PAYLOAD. Giữ thử lại EINTR và ghép đọc một phần. Test linker wrap pread64 chỉ trong bộ media, xác nhận output rỗng, rollback, không thêm metadata, dọn file/slot và FINISH lại trả INVALID_STATE sau lỗi; PNG hợp lệ vẫn hoàn tất với hash đúng khi đọc bị chia/EINTR. Không sửa helper đọc file hoặc phần app/net của Quân.

**Sửa P2 đồng bộ media_root:** BEGIN gọi fsync descriptor media_root sau khi mở thành công cả hai thư mục con và trước khi đóng root/tạo tệp tạm. Nếu fsync lỗi, trả INTERNAL_ERROR, giải phóng descriptor đã mở và không công bố upload/metadata. Luôn đồng bộ lại khi thư mục đã tồn tại vì có thể là kết quả của lần BEGIN lỗi trước. FINISH giữ nguyên fsync file và bank-assets trước INSERT/COMMIT; không sửa schema hoặc luồng app/router/net của Quân. Regression dùng wrapper test nhận diện riêng dev/inode của media_root: lỗi ở lần tạo thư mục đầu và hai lần thử lại đều bị chặn, output/file/metadata rỗng; tắt lỗi thì upload/FINISH thành công, không mất slot. Test không mô phỏng sự cố mất điện phần cứng.

**Đồng bộ nhánh với main:** đã giải conflict docs/development.md, server/Makefile và server/tests/Makefile, giữ đủ tài liệu cùng nguồn/target test/sanitize của media, answer-reader và history. Các thay đổi UI lịch sử và phần của Quân từ main được giữ nguyên. Bản sửa nghiệp vụ chỉ nằm ở bank_upload.c và regression bank_media_test.c. Đã kiểm tra build server và toàn bộ test C bằng make -C server -j2 all test; 14 nhóm media và sanitize-bank-media (ASan/UBSan/leak) đều đạt sau khi gộp.

**Tích hợp tiếp:** Việt viết handler media ở T09.2.7: BEGIN/FINISH trả asset/upload theo DTO, CHUNK giải mã base64 chuẩn có padding rồi gọi service_bank_upload_chunk, không truyền chuỗi base64 vào bytes; áp mặc định length=49152 cho preview khi omit. Handler nhận registry từ services->bank_uploads. Vòng đời đã tích hợp: app init gọi bank_upload_registry_create(&NQ_BANK_UPLOAD_DEFAULT_LIMITS, &services->bank_uploads, error); timer của vòng net gọi bank_upload_expire(services->bank_uploads, now) mỗi giây với Unix giây; app shutdown gọi bank_upload_registry_destroy(&services->bank_uploads) trước hủy session/DB/config. Khởi tạo registry lỗi hoặc TLS khởi tạo lỗi đều đi qua cleanup. Đăng ký route khi handler thật sẵn sàng; chưa nghiệm thu upload qua TCP. Client kiểm File.size/bytes.byteLength, điều phối upload/preview và cleanup ở T09.2.7; checkbox client phía trên còn mở có chủ ý. Cách chạy test tại [development.md](development.md#media-và-upload-ngân-hàng-admin-t0926).

### T09.2.7 — Handler, IPC và page quản lý ngân hàng

- [x] Việt viết handler quản trị tương ứng các dịch vụ trên; mỗi handler chỉ đọc/kiểm tra payload và tạo response. Quân tích hợp đăng ký route ở router khi có handler thực tế; không chuyển nghiệp vụ admin sang Quân. Dùng danh sách 42 action/kiểu request-response chung đã có từ T01.
- [x] Bổ sung API Main/Preload cụ thể: `listBankQuestions`, `getBankQuestion`, `createBankQuestion`, `updateBankQuestion`, `setBankQuestionActive`, `listBankTopics`, `getBankTypeCatalog`, `listBankAssets`, `uploadBankAsset`, `previewBankAsset` và các listener/cleanup cần thiết. Không expose thao tác SQL hoặc đường dẫn server.
- [x] Page danh sách ngân hàng: lọc/phân trang, bật/tắt nhóm, phân biệt inactive/eligible_now/JLPT-compatible; không chỉ hiển thị các nhóm sẵn sàng như danh mục chọn đề của Quân.
- [x] Page biên tập nhóm: instructions/transcript, tư liệu, câu hỏi, chủ đề/độ khó, cấp/dạng, lựa chọn và đáp án đúng; thêm/bớt/sắp thứ tự trong cùng aggregate, render document bằng component nội dung của client.
- [x] Page/media picker và xem trước dùng API admin riêng; sau tạo phiên bản nhóm mới chuyển UI sang group_id trả về. Không coi ẩn nút ở UI là kiểm tra quyền server.

### T09.2.8 — Kiểm thử và nghiệm thu mục 15 trên DB v6

- [x] `test_bank_admin_permissions`: chưa đăng nhập/user thường bị từ chối; role đổi trong DB có hiệu lực ở request sau; admin không được vượt quyền bài/phòng cá nhân.
- [x] `test_bank_group_transaction`: tạo nhóm/câu/options cùng transaction, đáp án trỏ option không tồn tại gây lỗi commit và rollback không để lại dữ liệu dở.
- [x] `test_bank_inactive_and_readiness`: đọc được nhóm tắt/chưa đủ điều kiện; bật nhóm sai bị rollback; tắt một nhóm làm mất khỏi kho chọn mới nhưng không đổi snapshot.
- [x] `test_bank_content_rules`: chủ đề/cấp/dạng/độ khó, number_only/content, target, ID trùng, node, asset kind, ★, ngữ liệu đọc/nghe và ba/bốn lựa chọn theo catalog; đối chiếu bank_ready_groups/jlpt_options_valid.
- [x] `test_bank_edit_referenced_group`: sửa nhóm được exam_groups tham chiếu tạo id mới; payload, đáp án chấm, thời điểm và kết quả đề đã bắt đầu giữ nguyên. Phòng chờ phải ghép lại qua API Quân khi bắt đầu.
- [x] `test_bank_topic_constraints`: thêm/đổi tên, trùng UNIQUE, tên rỗng; không vô tình xóa chủ đề còn tham chiếu.
- [x] `test_bank_asset_versions`: UPDATE/DELETE asset cũ bị DB chặn; upload mới kiểm hash/size/MIME/path/chunk, quyền admin, hủy/restart và lỗi giữa file/DB; đề cũ vẫn tải được file cũ.
- [x] `test_bank_client_flow`: API/IPC, phân trang, lỗi, preview, ID nhóm mới sau sửa, mất response và cleanup. Chạy cùng bộ test schema hiện có và build C/client trước nghiệm thu.
- [x] Danh sách hiển thị độ khó câu đơn từ extension question_difficulty của summary; nhóm vẫn dùng difficulty nhóm theo catalog. Không đọc detail để lấy độ khó; không đổi schema. Server mới gửi field trên list/set-active; client chấp nhận omit từ server cũ và không lấy nhầm độ khó nhóm. Test C/codec/protocol/Electron dùng trường hợp hai độ khó khác nhau; cần restart server khi nhận bàn giao.
- [x] Form admin theo catalog: phân loại/nội dung/đáp án ở trước, ngữ liệu theo reading/listening/text_grammar, công cụ bốn vị trí ★, chèn blank/marked/ruby và target theo nguồn; số lựa chọn 3/4 từ catalog, dữ liệu cũ được giữ khi đổi dạng. Nhóm có bộ chọn câu và sắp xếp, single không có độ khó nhóm. Form toàn chiều rộng; tiêu đề cuộn theo trang, preview chỉ mở Dialog theo yêu cầu UI. Lỗi gần trường + focus; save/phiên bản/toast cũ giữ nguyên. 29 test client và suite Electron riêng cho 21 dạng, save/F5, media, target và không mất draft; không đổi DB/protocol/phần Quân. Hướng dẫn chi tiết tại development.md, mục Form biên soạn theo dạng bài.
- [x] Tách tiếp thành sáu editor theo AuthoringPolicy đủ 21 mã (7/1/1/6/3/3); dùng chung metadata/choices/media. Nút ảnh/audio trực tiếp theo đích shared/prompt/option; xem/thay/bỏ giữ nguyên asset cũ. Reading information có ảnh+bảng nhập từng ô; outline 4 số, quick/utterance 3 số, integrated cho content/number_only từng câu. Không suy policy từ số lựa chọn hay label; giữ model/DB/protocol và phần Quân. 25 regression model và suite Electron Main/C TLS kiểm các đích media, roundtrip, correct-answer reorder, lựa chọn hỗn hợp, bảng, F5 và snapshot. Bàn giao tại [bank-authoring-design.md](bank-authoring-design.md) và development.md mục Sáu bộ soạn.

**Bàn giao T09.2.7/T09.2.8 — admin end-to-end:**

- Chín handler còn lại chuyển DTO JSON sang input dịch vụ hiện có, giữ vòng đời borrowed strings/document và giải phóng dữ liệu tạm; trả response qua encoder thật. Đã nối route tương ứng, tạo/hủy upload registry ở app và gọi expire trong tick hiện có. Đây là phần tích hợp tối thiểu để chạy end-to-end; không sửa thuật toán ghép/chấm, timer bài thi, transport hoặc schema của Quân.
- Main kiểm phiên/quyền/generation, kiểm payload, tuần tự hóa thao tác ghi và không tự phát lại thao tác có kết quả chưa rõ. Preload chỉ expose API cố định; token, upload_id, đường dẫn tệp và action tùy ý không tới Renderer. Upload kiểm kích thước trước đọc/copy, gửi chunk tối đa 49.152 byte, kiểm offset/hash; hủy best-effort trên đúng phiên/kết nối. Preview kiểm kích thước, offset/EOF/hash trước tạo Blob URL; UI thu hồi URL khi đóng/chuyển trang.
- UI có nhóm/chủ đề/media, bộ lọc/phân trang theo số phần tử thực trả về, sửa nội dung V1 bằng component, picker ảnh/âm thanh, đáp án và thứ tự aggregate. Tách is_active/eligible_now/jlpt_options_valid; sửa nhóm tham chiếu chuyển sang group_id mới. Nhóm v6 được sao chép và chuẩn hóa riêng position ngữ liệu khi chuyển sang input chỉnh sửa. Hạ quyền được xác minh lại từ DB; response cũ hoặc save hoàn tất sau khi trang đã đóng không điều hướng trang mới.
- Bằng chứng nghiệm thu: các suite C catalog/groups/write/status/media và schema hiện có; `bank_admin_network_test.py` có 6 ca TLS tổng hợp cho đủ 13 action/quyền hiện tại, rollback, phiên bản/snapshot/chấm điểm, phòng chờ ghép lại, upload PNG/WAV/preview/hủy và chủ sở hữu phiên; thêm kho tạm 9.960 nhóm kiểm trang đầu/sau/cuối và chi tiết. Danh sách/summary/readiness chỉ tính cho ID trong trang; regression C 1.000 nhóm đặt ngân sách SQLite VM để ngăn materialize readiness toàn kho trước LIMIT. Readiness/summary chỉ đánh giá view một lần mỗi ID; thêm câu dấu sao sentence_composition trong kho lớn và so VM với một lần đọc view, giữ đúng nhóm ready với jlpt_options_valid=false, nhóm không ready và ID thiếu. `bank.test.cjs` có 29 regression Main/hook/editor/classification/filter/authoring; Electron chạy UI thật với Preload/Main/C TLS, upload và giải mã ảnh/âm thanh thật, picker, phân trang/lọc/F5, URL cleanup, sender lạ và hạ quyền. Lưu/tạo phiên bản dùng success toast, không giữ bankNotice hay phát lại sau F5. Đổi truy vấn ẩn dữ liệu cũ ngay, dùng skeleton; chỉ refresh cùng truy vấn giữ card hiện tại. Trang entry_kind single/group không đọc detail để phân loại lại, catalog giữ trong vòng đời trang. Regression trì hoãn response tại Main kiểm skeleton, không hiện card/số trang cũ, đổi loại liên tiếp và bỏ response muộn. Ca mất response dùng seam transport có kiểm soát, không được mô tả là thử mất điện vật lý.
- Chính sách tài nguyên client: upload và preview tối đa 100 MiB mỗi tệp; preview chỉ một lượt tại một thời điểm. `cancelBankUpload`/`onBankUploadProgress` là IPC cục bộ, không thêm action/event wire. Không có xóa/ghi đè asset, không tự cấp admin và không seed hoặc đổi DB thật. Chạy server với đúng media_root của dữ liệu hiện hữu; hướng dẫn ở [development.md](development.md#admin-ngân-hàng-end-to-end-t0927t0928).

**Bổ sung UI câu đơn/nhóm:** tab Câu hỏi và hai lối thêm riêng. Danh sách/form dùng chung classifier theo selection_unit trong catalog: một câu thuộc dạng chọn group vẫn là nhóm; chỉ dạng chọn question một câu hoặc custom một câu không có stimuli chung mới là câu đơn. Nhóm rỗng/nhiều câu vẫn là nhóm. Summary thiếu dạng nên chỉ bổ sung chi tiết cho item một câu trong trang, tối đa ba lượt đồng thời, giữ nguyên phân trang; thiếu thông tin thì ghi Nội dung/chưa xác định, không đoán loại. Form câu đơn dùng textarea gọn khi document chỉ có một node text; nội dung phong phú giữ editor đầy đủ. Hướng dẫn/ngữ liệu/transcript/độ khó nhóm ở phần nâng cao, tự mở khi dữ liệu đã có; chuyển chế độ giữ nguyên draft và không tự xóa câu; không cho đổi nhóm một câu thuộc selection_unit=group sang form câu đơn. Huỷ hàng chờ phân loại khi rời trang, không cache qua tài khoản/kết nối. API vẫn tạo/sửa aggregate nhóm, không đổi DB/protocol hay phần Quân. Unit regression và Electron TLS kiểm tạo một câu, nhóm hai câu/ngữ liệu, nhãn, chuyển chế độ và bảo toàn nội dung/media; hướng dẫn chi tiết ở development.md.

**Bổ sung seed đúng category:** bốn chủ đề mẫu Từ vựng/Ngữ pháp/Đọc hiểu/Nghe hiểu ánh xạ đúng jlpt_question_types.category; 24 mẫu mỗi cấp/dạng/độ khó giữ kho 9.960 nhóm/13.140 câu. Có chế độ chuẩn hoá mock cũ với SQLite backup, giữ ID nhóm/câu và ID topic đang được bài đã bắt đầu tham chiếu, bảo toàn nội dung/đáp án/media và toàn bộ hàng bài/snapshot/kết quả/tài khoản. Tên topic lịch sử có thể đổi theo tên chuẩn. Từ chối đoán nội dung riêng hoặc thay bộ lọc của bài chờ. Sáu test seed và nghiệm thu TLS kiểm dữ liệu mẫu, không đổi schema/protocol hay phần Quân.

**Bổ sung bộ lọc entry_kind:** request BANK_LIST_QUESTIONS nhận tuỳ chọn single/group; omit là tất cả, null/all/sai kiểu bị từ chối ở codec/validator/handler. Server phân loại toàn aggregate theo catalog/custom stimuli trước LIMIT/OFFSET và kết hợp AND với bộ lọc cũ. UI thêm Loại nội dung và reset trang khi đổi, không lọc cục bộ sau phân trang. Đã bổ sung regression C, Main/codec/typecheck, sáu ca admin TLS (gồm dữ liệu xen kẽ và kho 9.960 nhóm) và Electron cho đổi loại/phân trang/kết hợp trạng thái. Mở rộng protocol request theo phê duyệt; schema DB, response và phần planner/chấm của Quân giữ nguyên. Nâng và restart server trước khi dùng client mới; client cũ omit trường vẫn hoạt động. Toàn bộ dropdown thanh lọc đã đổi sang shadcn Select; chọn Câu đơn chỉ hiện độ khó câu, chọn Nhóm chỉ hiện độ khó nhóm, Tất cả hiện cả hai. Xoá giá trị độ khó bị ẩn trong state và trước request, không phục hồi ngầm; regression dùng input chuột/bàn phím Chromium thật để mở/chọn ba item, Escape/focus, rồi xác minh kết quả lọc/phân trang. Không chỉ đặt value/phát change trong DOM như test cũ.

**Thứ tự triển khai:** T09.2.1 → T09.2.2 → T09.2.3 → T09.2.4 → T09.2.5; T09.2.6 làm khi DTO/upload đã chốt, trước hoàn tất picker ở T09.2.7; T09.2.8 bổ sung trong từng bước và chạy tích hợp cuối. Tích hợp theo thứ tự dịch vụ → handler/validator → đăng ký router → Main/Preload → UI → kiểm thử tích hợp. Dịch vụ nhận ServiceContext/RequestContext/now và trả output/AppError theo quy ước chung; repository nhận sqlite3* và dùng transaction caller. Các chữ ký/DTO chính thức đã có ở header T09.2.1, chưa có stub nghiệp vụ trong T01.

**Đã đối chiếu SQL khi lập kế hoạch:** trên DB v6 trong bộ nhớ, kiểm tra khóa ngoại đáp án hoãn đến COMMIT và rollback khi thiếu option; lưu nhóm tắt rồi bật/kiểm tra view; thay toàn bộ nội dung nhóm chưa được tham chiếu; sao chép nhóm có tham chiếu và tắt nhóm cũ trong khi snapshot/lịch sử giữ nguyên. Các kiểm tra này xác nhận luồng dữ liệu khả thi, chưa thay thế test API admin ở trên.

## T10 — Nghiệp vụ làm bài dùng chung

**Phụ trách:** Quân sở hữu nghiệp vụ làm/nộp/chấm, phát phần thi và API cấp media phía server. Việt sở hữu truy vấn lựa chọn cá nhân phục vụ phục hồi/lịch sử; phần tải/hiển thị media của Việt nằm phía client ở T14. **File:** nhóm `exam_*`, `answer_reader_*` và `asset_*` được tách theo người sở hữu bên dưới.

Phân file từ đầu: Quân giữ `exam_handler.c`, `exam_service.c`, `exam_repository.c`, `exam_timer.c`, `asset_handler.c`, `asset_service.c`, `asset_repository.c` và header `assets.h`. Việt viết `answer_reader_handler.c`, `answer_reader_service.c`, `answer_reader_repository.c` và header `answer_reader.h`. Router gọi handler qua header tương ứng. Đọc lựa chọn cá nhân thuộc mục 16; cấp media bài thi phía server thuộc mục 10; tải/kiểm tra/hiển thị media phía client thuộc mục 17. Quản trị nội dung/media trong ngân hàng vẫn thuộc phần admin T09.2 của Việt.

| Lớp | Hàm | Việc cần làm |
| --- | --- | --- |
| Repository | `repo_exam_find_tx(exam_id, out)` | Lấy trạng thái/cấu hình đề |
| Repository | `repo_attempt_find_tx(exam_id, user_id, out)` | Metadata bài, số đáp án, revision |
| Repository | `repo_exam_sections_load_tx(exam_id, out)` | Sections và offset |
| Repository | `exam_groups_page_tx(exam_id, section, cursor, limit, out)` | Đọc nguyên nhóm, lọc phần trước khi serialize |
| Repository | `repo_get_exam_answers_tx(exam_id, user_id, revision, cursor, limit, out)` | Kiểm tra revision và đọc trang cùng snapshot |
| Repository | `repo_answer_upsert_tx(exam_id, user_id, position, option)` | UPSERT lựa chọn; trigger DB tăng revision |
| Repository | `repo_answer_delete_tx(exam_id, user_id, position)` | Xóa; chưa có thì không đổi revision |
| Repository | `repo_attempt_submit_tx(exam_id, user_id, reason, timestamp)` | Ghi nộp một lần theo vòng đời DB |
| Repository | `repo_attempt_result_load_tx(exam_id, user_id, out)` | Chấm/đọc điểm từ snapshot, không ngân hàng hiện tại |
| Repository | `repo_exam_close_tx(exam_id, closed_at)` | Đóng đề, trigger hoàn tất bài chưa nộp |
| Service | `exam_current_section(exam, sections, now, out)` | Khoảng thời gian [start,end), không tin đồng hồ client |
| Service | `service_exam_get_state(context, exam_id, out)` | Quyền sở hữu, quá hạn, metadata và result; không nhúng answers |
| Service | `service_get_exam_answers(context, input, out)` | Trang lựa chọn cá nhân, đọc được sau kết thúc |
| Service | `service_exam_get_section(context, input, out)` | Chỉ phần hiện tại của bài chưa nộp; whitelist trường công khai |
| Service | `service_exam_update_answer(context, input, out)` | Kiểm tra bài/phần/câu/lựa chọn rồi lưu và trả revision |
| Service | `service_exam_clear_answer(context, input, out)` | Điều kiện như update; xóa idempotent khi chưa có |
| Service | `service_exam_submit(context, exam_id, out_result)` | Nộp lặp trả kết quả cũ; practice đóng đề cùng transaction |
| Helper | `service_exam_start_tx(exam_id, now, out)` | Ghi started_at sau khi plan/snapshot hợp lệ; caller sở hữu transaction |
| Helper | `service_exam_finalize_due_tx(exam_id, now, out_events)` | Hoàn tất đề quá hạn trước xử lý nghiệp vụ |
| Timer | `service_exam_timer_tick(now, out_events)` | Quét hết hạn và chuyển phần; chạy khi startup và trong loop |
| Asset | `service_asset_find_authorized_tx(context, exam_id, asset_id, out)` | Asset thuộc snapshot của phần đang mở |
| Asset | `asset_read_chunk(media_root, asset, offset, length, out)` | Trả AssetChunkData độc lập với exam_id; base64/EOF, không nhận đường dẫn từ client |
| Service | `service_exam_get_asset(context, input, out)` | Kiểm tra quyền/thời gian mỗi chunk rồi đọc |

**Handler:** `handle_get_exam`, `handle_get_exam_answers`, `handle_get_exam_section`, `handle_get_asset`, `handle_update_answer`, `handle_clear_answer`, `handle_submit_exam`.

Ranh giới từng nhóm hàm:

- **Quân:** `repo_exam_find_tx`, `repo_attempt_find_tx`, `repo_exam_sections_load_tx`, `exam_groups_page_tx`, `repo_answer_upsert_tx`, `repo_answer_delete_tx`, `repo_attempt_submit_tx`, `repo_attempt_result_load_tx`, `repo_exam_close_tx`, `exam_current_section`, `service_exam_get_state`, `service_exam_get_section`, `service_exam_update_answer`, `service_exam_clear_answer`, `service_exam_submit`, `service_exam_start_tx`, `service_exam_finalize_due_tx`, `service_exam_timer_tick`. Handler GET_EXAM, GET_EXAM_SECTION, UPDATE_ANSWER, CLEAR_ANSWER, SUBMIT_EXAM tương ứng do Quân viết.
- **Quân — media server:** `service_asset_find_authorized_tx`, `asset_read_chunk`, `service_exam_get_asset`, `asset_access_free`, `asset_chunk_data_free`, `asset_chunk_free`; handler GET_ASSET. Kiểm tra phiên/quyền/phần thi ở mỗi chunk bằng logic exam dùng chung và hàm quyền của Việt ở T07.
- **Việt:** `repo_get_exam_answers_tx`, `service_get_exam_answers`; handler GET_EXAM_ANSWERS. Client gọi GET_ASSET của Quân qua `downloadAsset` ở T14; không triển khai repository/service đọc file media phía server.
- **Cùng thống nhất:** DTO/state và header; Việt gọi các hàm của Quân từ luyện tập/UI. Không viết lại các hàm lưu/nộp/chấm trong module practice hoặc history.

Các dịch vụ đọc có thể hoàn tất bài quá hạn (`service_get_exam_answers`, `service_exam_get_asset`, `service_list_my_exams`, `service_get_history`) nhận thêm EventBatch đầu ra trong header để không mất sự kiện sau commit. Handler chuyển batch cho router/net như các thao tác ghi; dùng transaction ghi khi gọi `service_exam_finalize_due_tx`. Không phát sự kiện của transaction thất bại.

- [x] GET_EXAM_ANSWERS có repository/service/handler của Việt: kiểm tra revision/count/page trong một read transaction; không giữ transaction giữa hai trang. Quân đã đăng ký route qua TLS trong PR #33.
- [x] Các action T10 của Quân xử lý quá hạn trước; timer chạy từ vòng I/O. API đọc đáp án/lịch sử gọi lại helper khi Việt tích hợp.
- [x] Chuyển phần chỉ phát metadata. GET_EXAM_SECTION trả nhóm công khai và cursor trong giới hạn 1 MiB.
- [x] Event: ATTEMPT_UPDATED, ATTEMPT_SUBMITTED, SECTION_CHANGED, EXAM_CLOSED; ROOM_LIST_UPDATED khi đóng phòng.

### Bàn giao T10 phần server

- T11/T12 lưu đề bằng T09.1, gọi `service_exam_start_tx` và đọc trạng thái bằng `service_exam_get_state_tx` trong transaction ghi. Chỉ phát batch sau commit. Nếu bất kỳ bước nào lỗi, rollback và giải phóng batch. T11 tiếp tục điều phối tạo lượt luyện tập; T12 điều phối chủ phòng và thành viên.
- Trước khi đọc lựa chọn hoặc lịch sử có thể thay đổi do hết hạn, service xác minh quyền rồi gọi `service_exam_finalize_due_tx` trong transaction ghi. Đưa batch đã commit về handler để router/net phát sự kiện.
- Sáu route T10 của Quân đã đăng ký qua TLS. `GET_EXAM_ANSWERS` thuộc Việt; nội dung nhóm câu, quyền media và khôi phục bài ở client theo hợp đồng protocol.
- `make -C server test-exam-runtime` kiểm thử schema v6, media mẫu, ghép trang theo frame, đáp án, mốc chuyển phần và timeout. `make -C server test-network` kiểm tra route và phạm vi nhận event qua TLS.

**Xong khi:** repository/service kiểm thử được không cần socket; hai chế độ dùng cùng hàm lưu/nộp/chấm, không tăng revision thủ công ngoài trigger.

### Bàn giao T10 — answer-reader của Việt

- Đã triển khai `server/src/exam/answer_reader_repository.c`, `answer_reader_service.c`, `answer_reader_handler.c` và header riêng `answer_reader_internal.h`. API public/ownership tại `answer_reader.h`; handler đã có chữ ký chung trong protocol.h. Không đổi DTO/action/codec hoặc các file exam_* hiện có của Quân, không thêm schema/migration. Các hàm mới có Doxygen, hàm xử lý dài có chú thích từng bước.
- `repo_get_exam_answers_tx(db, trusted_user_id, input, out, error)` yêu cầu transaction caller. Kiểm miền exam_id/user/revision/cursor/limit, phân biệt đề thiếu EXAM_NOT_FOUND với không có attempt FORBIDDEN. Đọc revision trước; stale trả ANSWERS_CHANGED, AppError.has_answers_revision=true và answers_revision hiện tại, output rỗng. Không gọi app_error_set sau đó làm mất details. COUNT và SELECT trang chỉ truy cập đúng cặp exam/user bằng khóa chính answers, không đọc snapshot/đáp án đúng để phân trang.
- Cursor theo position ASC, chỉ các lựa chọn có trong answers; limit+1 quyết định next_after_position là vị trí cuối đã trả khi còn mục. Hết dữ liệu/cursor qua cuối trả items rỗng và cursor null. answer_count là tổng lựa chọn trong cùng snapshot, không phải số câu của đề. Một trang tối đa 100 cặp số nguyên an toàn V1 nên luôn vừa frame, không thêm trần số lựa chọn của cả bài. AnswerPage sở hữu mảng, dọn bằng answer_page_free; statement được finalize trước khi trả và repository không tự commit/rollback.
- `service_get_exam_answers` xác minh phiên hiện hành bằng require_authenticated_tx, kiểm attempt bằng require_attempt_owner_tx; không dùng user_id/session_id payload hoặc context để cấp quyền, không có admin bypass. Trường hợp bình thường chỉ giữ transaction đọc, vẫn đọc được khi kết nối khác đang giữ RESERVED write lock. Đọc được khi chưa có lựa chọn, đã nộp, đề đóng và các phần đã qua; không gọi require_active_section và không cấp lại quyền sửa bài cũ.
- Nếu snapshot đầu xác định đề quá hạn, service kết thúc read transaction, mở BEGIN IMMEDIATE rồi xác minh lại quyền và gọi API public service_exam_finalize_due_tx của Quân. Chỉ sau COMMIT mới chuyển EventBatch cho caller; lỗi ghi/COMMIT rollback và hủy batch tạm. Sau đó mở snapshot đọc mới, xác minh lại quyền rồi lấy trang. Lỗi đọc hoặc ANSWERS_CHANGED sau đó không thu hồi sự kiện timeout đã COMMIT. Không viết lại nộp/chấm/đóng đề và không dùng header exam_internal.h của Quân. BEGIN lồng không rollback transaction caller; mọi snapshot của service đều kết thúc trong một request.
- `handle_get_exam_answers` kiểm action/payload bằng validator T03 hiện có, chỉ áp mặc định after_position=0/limit=100 khi omit; null/sai kiểu/ngoài miền bị từ chối. Response có exam_id/answers_revision/answer_count/items/next_after_position, mỗi item chỉ có position/selected_option_position. Không có đáp án đúng, transcript, nội dung câu hoặc tài khoản người khác. Lỗi nghiệp vụ trả AppError để tầng net dựng error response; ANSWERS_CHANGED giữ details.answers_revision hiện tại. Handler tạo response thành công độc lập rồi free page, giữ EventBatch đã commit cả khi dựng JSON/encode thất bại.
- `answer_reader_test.c` có 15 nhóm test: repository/miền số/transaction caller, trang thưa/qua cuối/chính xác limit, room/practice trước và sau nộp/đóng, revision đổi do đổi/xóa lựa chọn, helper ghi/xóa của Quân không đổi revision khi không đổi dữ liệu, quyền/phiên/role/giả identity, validator/default/extension V1, error details và frame, timeout commit/rollback/events cả khi đọc/JSON lỗi, nested transaction, quét lỗi cấp phát JSON và calloc trang, WAL snapshot khi kết nối khác ghi, đọc khi có writer và BUSY ở bước hoàn tất, lựa chọn phần đã qua và phục hồi 25.000 lựa chọn qua 250 trang. Fixture schema/demo v6 trong RAM; ca cạnh tranh dùng file /tmp riêng tự dọn. Fixture lịch sử phần cũ và batch 25.000 chỉ tạm bỏ answers_insert_open trong DB test khi seed rồi khôi phục; vẫn giữ trigger revision, snapshot lớn gồm 25 nhóm x 1000 câu được start qua helper thật và mỗi nhóm vừa frame. Không thêm hook lỗi vào production.

**Quân đã tích hợp:** router đăng ký ACTION_GET_EXAM_ANSWERS tới handle_get_exam_answers. Giữ guard HELLO/session và validator T03 như các route hiện tại; dựng lỗi bằng AppError để giữ details revision, thử xếp response trước rồi publish/free EventBatch kể cả khi handler trả lỗi, vì timeout có thể đã COMMIT riêng. Không gọi service đọc lần nữa để retry thao tác đã hoàn tất. Test TCP/TLS kiểm tra xác thực, quyền đọc, trang rỗng, phân trang, lỗi revision cũ và đọc lại sau nộp. Client/IPC/khôi phục bộ đệm theo revision thuộc T14; START_PRACTICE và history vẫn thuộc T11/T15, không được đánh dấu xong theo phần này. Cách chạy test tại [development.md](development.md#đọc-lựa-chọn-cá-nhân-theo-revision-t10).

**Regression PR #31 — phạm vi parser:** `test_json_envelope_pipeline` đưa bốn JSON envelope nguyên bản qua protocol_parse_request rồi dùng chính ProtocolRequest đầu ra gọi handle_get_exam_answers. Kiểm tra trang đầu, omit cursor/limit, extension V1/Unicode, trang cuối và revision cũ. Response được encode sau khi đã free request và được parse lại để đối chiếu ID/action, metadata, items/cursor hoặc error.details.answers_revision; nhánh stale dùng protocol_build_error như tầng net. Bộ answer-reader hiện có 15 nhóm test. Các ca khác dựng ProtocolRequest trực tiếp có chủ ý để kiểm riêng handler/validator và lỗi cấp phát; chưa thay thế kiểm thử router/TLS.

**Nghiệm thu TLS của GET_EXAM_ANSWERS:**

- [x] Đúng revision: sau HELLO/LOGIN và khi có attempt hợp lệ, gửi GET_EXAM_ANSWERS qua TLS; đối chiếu response thành công đúng request_id/action, answer_count, thứ tự lựa chọn, cursor trang tiếp và null khi hết trang. Kiểm tra dữ liệu thuộc đúng người gọi.
- [x] Revision cũ: lưu revision, thay đổi lựa chọn qua API ghi để tăng revision rồi gửi GET_EXAM_ANSWERS với bản cũ; phải nhận ANSWERS_CHANGED, error.details.answers_revision là số nguyên phiên bản mới và không có payload thành công. Ghép response theo request_id và xử lý các event ATTEMPT_UPDATED xen giữa, không nhầm event với response đọc.
- [x] Timeout đã COMMIT nhưng request trả lỗi: điều khiển fixture/thời gian ở test để chính request GET_EXAM_ANSWERS hoàn tất đề quá hạn rồi trả ANSWERS_CHANGED (hoặc lỗi bước đọc sau COMMIT). Xác nhận caller nhận error response trước event của request đó; các kết nối còn hợp lệ nhận ATTEMPT_SUBMITTED/EXAM_CLOSED/ROOM_LIST_UPDATED đúng audience. Đối chiếu DB đã chốt bài một lần, request đọc tiếp không phát lặp sự kiện. Không coi ca timer đóng đề trước khi request vào handler là đã bao phủ nhánh này, và không thêm hook giả vào production để trả thành công.

PR #31 bàn giao handler và test codec. PR #33 nối route và bổ sung hai ca đầu vào `test_get_exam_answers_paginates_and_reports_stale_revision`. Ca timeout do chính request đọc kích hoạt đã có trong test_get_exam_answers_timeout_error_keeps_committed_events: fixture Linux/WSL giữ process tại select, seed bài và đáp án bằng schema thật, chờ quá hạn rồi xếp request TLS trước khi chạy tiếp. Kiểm tra error response trước event, đúng audience cho chủ phòng/thành viên/người ngoài/chưa đăng nhập, audit SQLite một lần đóng và hai lần nộp, đọc lại và timer không phát lặp. Không thay đổi code production hoặc tắt trigger nghiệp vụ.

## T11 — Luyện tập end-to-end đầu tiên

**Phụ trách chính:** Việt, đúng mục 6 phân công; Việt viết mọi hàm điều phối trong task này. Quân cung cấp API bộ ghép T09.1 và lõi T10, không nhận thay START_PRACTICE. **Header:** `practice.h`. **File:** `src/practice/practice_handler.c`, `practice_service.c`, `practice_repository.c`; UI tối thiểu trong `features/practice`, `exam`.

| Hàm | Việc cần làm |
| --- | --- |
| `service_start_practice(context, config, out_state)` | Một transaction: tạo exam practice, DB tự thêm owner attempt; gọi API kiểm tra/ghép/lưu plan và bắt đầu/đọc state của Quân |
| `repo_insert_practice_exam_tx(user_id, config, out_id)` | INSERT exams practice; không chèn owner attempt lần hai vì DB đã có trigger |
| `handle_start_practice(context, request)` | Adapter action START_PRACTICE |
| `startPractice(config)` | Main/Preload/feature API tới server |
| Page thiết lập luyện tập | Chọn cấu hình, báo thiếu kho và bắt đầu |

**Xong khi:** client Main/công cụ gửi request tạo lượt, tải câu, chọn/đổi/xóa đáp án, nộp và nhận điểm thật từ DB. Có thể thêm UI tối thiểu ngay lúc này; UI đầy đủ ở T14 không phải điều kiện chặn T11. Test rollback không để lại practice dở khi ghép đề thất bại.

### Bàn giao server T11 — START_PRACTICE

Đã triển khai repository/service/handler và router. Transaction gọi lại require_authenticated_tx → service_exam_config_validate_tx → service_exam_plan_build_tx → helper INSERT draft dùng chung (created_at=now của request) → repo_exam_plan_store_tx → service_exam_start_tx → service_exam_get_state_tx → kiểm frame → service_exam_finish. Parser config/SQL draft+quota/phép kiểm frame được trích từ phòng vào exam_creation.c để CREATE_ROOM/START_ROOM và practice dùng cùng một bản. Không viết lại selector, snapshot, lưu đáp án, chấm bài, timeout hoặc media của Quân. DB tự enroll owner một lần; rollback không để đề/attempt/quota/snapshot dở. Xem [practice-server-handover.md](practice-server-handover.md) cho phạm vi, lệnh test và phần client còn thiếu. Không đánh dấu T14/UI end-to-end hoàn tất.

## T12 — Phòng thi server

**Phụ trách:** Quân. **File:** `src/rooms/room_handler.c`, `room_service.c`, `room_repository.c`.

| Lớp | Hàm | Việc cần làm |
| --- | --- | --- |
| Repository | `repo_room_insert_tx(owner, code, config, out_id)` | Tạo exams room, DB tự enroll owner |
| Repository | `repo_room_find_by_code_tx(code, out)` | Tra mã phòng đã chuẩn hóa |
| Repository | `repo_room_summary_load_tx(exam_id, out)` | RoomSummary từ dữ liệu có quyền |
| Repository | `repo_room_list_tx(filter, out_page)` | Danh sách trạng thái/limit/offset, has_more đúng |
| Repository | `repo_room_members_page_tx(exam_id, filter, out)` | Trang thành viên |
| Repository | `repo_room_member_insert_tx(exam_id, user_id)` | JOIN khi chờ, không dùng REPLACE |
| Repository | `repo_room_member_delete_tx(exam_id, user_id)` | LEAVE khi chờ, không xóa owner |
| Repository | `repo_room_results_page_tx(exam_id, filter, out)` | Kết quả phòng đóng, mỗi dòng kèm tên hiển thị |
| Service | `room_code_generate(out)` | Mã ngẫu nhiên, xử lý collision và retry có giới hạn |
| Service | `service_room_create(context, config, out)` | Kiểm tra cấu hình/khả năng ghép rồi tạo phòng |
| Service | `service_room_list(context, filter, out)` | Quét quá hạn trước khi trả trạng thái |
| Service | `service_room_join(context, code, out)` | Waiting, idempotent khi đã là thành viên; thêm mới mới phát event |
| Service | `service_room_get(context, exam_id, out)` | Thành viên đọc room/config |
| Service | `service_room_list_members(context, input, out)` | Kiểm tra membership rồi phân trang |
| Service | `service_room_leave(context, exam_id)` | Không cho owner rời, chỉ lúc chờ |
| Service | `service_room_start(context, exam_id, out)` | Owner/waiting; ghép lại, lưu snapshot, service_exam_start_tx trong một transaction |
| Service | `service_room_close(context, exam_id, out)` | Owner; finalize và sự kiện, lặp trả thời điểm cũ |
| Service | `service_room_get_results(context, input, out)` | Thành viên và phòng đóng |

**Handler:** `handle_create_room`, `handle_list_rooms`, `handle_join_room`, `handle_get_room`, `handle_list_room_members`, `handle_leave_room`, `handle_start_room`, `handle_close_room`, `handle_get_room_results`.

**Kiểm thử T12:** `make -C server test-network` chạy hai client qua TLS trên DB tạm. Bộ test đi qua tạo, liệt kê, vào/rời phòng, đọc thành viên, kiểm quyền chủ phòng, kiểm tra lại kho khi bắt đầu, nộp sớm, đóng phòng và phân trang kết quả. Các sự kiện chi tiết và danh sách được kiểm tra theo người nhận và thứ tự. Test thứ hai kiểm tra cấu hình `by_type` và mã phòng cũ `JP-102`.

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

### Bàn giao T13 — client danh sách và phòng chờ

- Việt đã nối `LIST_TOPICS`, `LIST_QUESTION_TYPES`, `CREATE_ROOM`, `LIST_ROOMS`, `JOIN_ROOM`, `GET_ROOM`, `LIST_ROOM_MEMBERS`, `LEAVE_ROOM`, `START_ROOM`, `CLOSE_ROOM` qua Main → IPC có kiểm tra sender/payload → Preload → Renderer. `RoomsController` chỉ dùng transport và auth hiện có; lỗi phiên trả về cơ chế xác thực hiện có theo đúng generation. Không đổi action/DTO wire hoặc code C server/router/net của Quân. Phần SQL bổ sung để chạy kho lớn được ghi riêng bên dưới.
- Ba trang camelCase trong `client/src/renderer/features/rooms/pages/`: danh sách, tạo phòng riêng và phòng chờ. Card/màu sắc theo prototype; dữ liệu dùng API thật, không có mock thành viên, mã phòng hoặc tổng số trang. Form hỗ trợ `custom/total`, `jlpt/total`, `custom/by_type`; request JLPT bỏ `duration_seconds`, danh mục dạng/đơn vị câu hoặc nhóm lấy từ server. Danh mục đọc tiếp theo `has_more`, không cắt ngầm ở trang đầu. Form xem trước thời lượng JLPT theo cấp từ dữ liệu chuẩn schema v6 (N5 90, N4 115, N3 140, N2 155, N1 165 phút), ô chỉ đọc đổi ngay khi chọn cấp. Giá trị xem trước không được đưa vào request; cấu hình thực tế và số câu đã chốt vẫn lấy từ response server sau tạo/bắt đầu. Regression Electron chọn đủ năm cấp và đối chiếu số phút hiển thị với tổng jlpt_test_sections trong DB fixture.
- `RoomsStore` và `LiveQuery` giữ filter, phân trang, cache và phạm vi phiên/màn hình. Danh sách dùng 6 phòng/trang, chỉ hiển thị trang đã biết và trang kế nếu `has_more`; không bịa tổng trang/trang cuối. `ROOM_LIST_UPDATED` gộp 300 ms từ sự kiện đầu, giữ dirty/deadline trong lúc chờ; chỉ một `LIST_ROOMS` đang chạy, kể cả đổi bộ lọc/phân trang. Sự kiện giữ filter, bỏ trang cũ và tải offset 0. Ngoài màn hình chỉ đánh dấu dirty; không polling. Lỗi giữ stale, cho tải lại; trả về màn hình hoặc xác thực lại đều đọc lại từ offset 0. Phản hồi cũ không ghi đè màn hình/phiên mới.
- Phòng chờ chỉ đọc chi tiết/thành viên khi được server cho phép; phân trang thành viên 20 mục, giữ nguyên `user_id` số. `ROOM_UPDATED`, `EXAM_STARTED`, `EXAM_CLOSED` chỉ tải lại đúng phòng hiện tại và bỏ subscription khi rời màn hình. Chủ phòng có nút bắt đầu lúc waiting/kết thúc lúc running; thành viên khác chỉ rời khi waiting. Không có sửa cấu hình/hủy phòng chờ trong V1. Vào từ card waiting dùng JOIN idempotent; mã nhập thủ công được trim/uppercase, vẫn cho gửi mã cũ như `JP-102` để server kiểm tra.
- Thao tác ghi có khóa chống bấm lặp và xác nhận trước bắt đầu/kết thúc/rời. Timeout/mất kết nối sau gửi trả cảnh báo chưa rõ kết quả; không tự tạo/vào/bắt đầu/kết thúc lại sau resume. Cảnh báo giữ qua restoring cùng tài khoản để người dùng đối chiếu phòng/danh sách, xóa khi đổi tài khoản/đăng xuất. Promise hoàn tất sau khi rời màn hình không điều hướng ngược về trang cũ. Đóng/mở app vẫn theo luồng kết nối thủ công của T08; T13 không tự kết nối lúc khởi động.
- Kiểm thử: `npm run test:rooms`, `npm run build`; `npm run test:rooms:electron` dùng Electron thật, một client UI và một peer TCP/TLS thật trên server C/DB tạm. Bao phủ tạo total/by_type với danh mục thật, join card/mã viết thường có khoảng trắng, rời/phân quyền, chủ phòng bắt đầu/kết thúc, sự kiện đến người chưa tham gia và phòng đang mở, phân trang phòng/thành viên, reset trang giữ filter, F5/resume không replay thao tác ghi và chiều rộng 900 px. Nhánh JLPT kiểm contract request bỏ thời lượng trong regression; việc kho thật đủ đề hay không do server quyết định. Cách chạy tại [development.md](development.md#client-phòng-thi-t13).
- Bàn giao tiếp T14: giữ `exam_id` của route phòng khi `EXAM_STARTED` hoặc mở lại phòng running; nối `GET_EXAM`, câu hỏi/media và phục hồi bài trong task đó rồi mới thêm điều hướng vào màn hình làm bài. Bản T13 hiển thị trạng thái đang thi/kết thúc, chưa có player/kết quả chi tiết. `GET_ROOM_RESULTS` và các API làm bài/history vẫn ở `PlannedDesktopAPI`, chưa công bố runtime. Không đánh dấu T14/T15 đã hoàn thành theo T13; không yêu cầu Quân viết lại nghiệp vụ phòng.
- Chuyển tab không xóa ngay giao diện cũ hoặc chèn loading vào luồng bố cục: tạm giữ phần hiển thị cũ dưới `inert`, khóa phân trang và chỉ hiện lớp phủ nếu chờ quá 150 ms. Đây là placeholder trình bày, không dùng làm cache kết quả mới/nguồn thao tác cho bộ lọc khác. Vùng rỗng/loading có cùng chiều cao tối thiểu; regression Electron đo geometry khung/phân trang với response bị giữ lại khi chuyển tab và khi tải lại danh sách rỗng.
- Trang tạo phòng dùng ô loading kích thước cố định ở tiêu đề, không chèn/xóa thông báo tải ở đáy form; thông báo danh mục dạng rỗng có vùng chừa sẵn. Khi gửi lại sau lỗi, giữ lỗi trong lúc chờ thay vì xóa rồi chèn lại; sửa input vẫn xóa lỗi. Regression giữ response danh mục khi mở trang từ liên kết Tạo phòng, đo form trước/sau tải; giữ response CREATE_ROOM thiếu kho khi gửi lại để xác nhận cạnh dưới form không co rồi giãn.
- Card tóm tắt tạo phòng khôi phục bố cục `ExamConfigurationSummary` của prototype: Xem lại trước khi tạo, cấp/thời lượng, tổng câu hoặc câu độc lập/nhóm, phân bố độ khó/dạng bài, lỗi và nút submit trong footer. Cập nhật theo draft thật; nhóm không được cộng như một câu. JLPT chỉ xem trước thời lượng từng phần theo schema, chưa suy đoán số câu từng phần từ tổng quota. Sau tạo vẫn dùng config server. Grid và card sticky dùng breakpoint theo chiều rộng khung cấu hình như prototype. Test UI bấm nút submit thực tế cho cả tạo và join bằng mã, đối chiếu tóm tắt/quota và thời lượng từng phần với DB fixture.

- Danh mục tạo phòng chỉ tải topics một lần; `LIST_QUESTION_TYPES` chạy khi custom/by_type, tối đa một request đang chờ và gộp thay đổi bộ lọc. Kho thử rộng được seed cộng thêm vào DB v6 đang dùng bằng `server/sql/seed_mock_bank.py`, không thay dữ liệu người dùng. Theo yêu cầu sửa timeout với kho lớn, tối ưu SQL giới hạn duyệt media/nút ★ theo nhóm; `exams_validate_start` giữ kiểm snapshot hiện hành rồi dùng snapshot đã xác minh cho điều kiện lựa chọn/thứ tự JLPT. Seeder đồng bộ hai view và trigger cho DB cũ trong transaction, giữ schema version 6 và payload lịch sử; không thay thuật toán ghép/chấm, hạn chờ 15 giây hoặc tự gửi lại thao tác ghi. Nghiệm thu kho lớn dùng `NIHONQUIZ_TEST_WIDE_BANK=1 npm run test:rooms:electron` trên DB tạm, gồm N1–N5 50 câu, custom theo chủ đề, by_type nguyên nhóm và ảnh/audio qua TLS. Lệnh WSL/PowerShell tại [development.md](development.md).

- Card danh sách kiểm tra quyền thành viên bằng `GET_ROOM` hiện có, chỉ cho các card đang hiển thị và tối đa một request đang chờ. Chủ phòng hiện `Mở phòng` khi đang chờ, `Vào phòng` khi đang thi; phòng đã kết thúc hiện `Xem phòng` cho cả chủ phòng và thành viên; người ngoài chỉ được `Tham gia` khi phòng chờ, khóa nút nếu đã bắt đầu/kết thúc. Lỗi kết nối không được coi là chưa tham gia. Đổi trang/phiên/tài khoản bỏ response cũ; F5/quay lại danh sách/resume đọc lại từ server, không dùng JOIN_ROOM để dò hoặc khôi phục. Có regression đơn vị và Electron/TLS hai tài khoản cho tham gia/rời/F5, không gửi lại JOIN khi vào phòng đã tham gia và khóa người ngoài. Không thêm trường wire hoặc sửa server/router của Quân.

- Bổ sung xử lý lỗi đọc phiên ban đầu trong `RoomsStore`: hiện lỗi có thể thử lại; `Thử lại`/`Tải lại` đọc lại phiên với tối đa một lượt đang chờ rồi tiếp tục tải màn hình đang mở khi thành công, kể cả không có AuthState mới. Không polling, không login hoặc replay thao tác ghi; event phiên mới và vòng đời provider hiện hành quyết định response nào được áp dụng. Đã có regression lỗi IPC ban đầu, retry danh sách/phòng chờ, retry đồng thời, logout/đổi tài khoản và cleanup/remount.
- Main giữ `ROOM_NOT_WAITING`/`ROOM_NOT_STARTED` và thông báo an toàn thay vì đổi thành `INTERNAL_ERROR`. Store làm mới dữ liệu đọc sau lỗi trạng thái nhưng không gửi lại thao tác ghi. Regression cho JOIN/LEAVE/START/CLOSE; Electron/TLS hai client tái hiện chủ phòng bắt đầu trước khi JOIN tới server, UI báo đúng và JOIN không bị gửi lại. Typecheck/build và 127 test client liên quan đều qua; phần C/server/router/net của Quân giữ nguyên trong lượt sửa này. T14 vẫn triển khai riêng.

## T14 — UI làm bài, media và phục hồi

**Phụ trách:** Việt. **File:** `features/exam/`, `main/network/asset-client.ts`; dùng chung cho room/practice.

Quân cung cấp GET_ASSET ở T10. Việt thực hiện tải chunk, ghép byte, kiểm tra SHA-256, cache, hiển thị ảnh/audio và giải phóng tài nguyên trên client; không viết lại kiểm tra quyền hoặc đọc file phía server.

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

**T15.1 — API đọc cá nhân:** Việt viết `repo_list_my_exams_tx`, `repo_get_history_tx`, `service_list_my_exams`, `service_get_history`, hai handler và API Main/Preload `listMyExams`/`getHistory`. Phụ thuộc T07 và các helper metadata/deadline của Quân ở T10; không phụ thuộc T12 hoặc UI T14. Phần này làm sớm để T14 phục hồi bài mà không gọi API chưa tồn tại.

**T15.2 — giao diện kết quả/lịch sử/biểu đồ:** Việt viết page kết quả cá nhân, kết quả phòng và lịch sử có biểu đồ; cùng `getRoomResults` phía client và `buildHistorySeries` sau khi T12/T14 sẵn sàng. Repository/service/handler kết quả phòng phía C vẫn do Quân ở T12, không nằm trong phần Việt viết lại.

| Hàm | Việc cần làm |
| --- | --- |
| `repo_list_my_exams_tx(user_id, filter, out)` | Các attempts của người dùng, gồm chờ/đang chạy/kết thúc |
| `repo_get_history_tx(user_id, filter, out)` | Bài đã nộp từ attempt_history, sắp thứ tự theo protocol |
| `service_list_my_exams(context, input, out)` | Việt kiểm tra auth, gọi logic quá hạn của Quân rồi đọc danh sách lượt |
| `service_get_history(context, input, out)` | Service lịch sử cá nhân |
| `handle_list_my_exams(context, request)` | Action LIST_MY_EXAMS |
| `handle_get_history(context, request)` | Action GET_HISTORY |
| `listMyExams(filter)` / `getHistory(filter)` | Client API có phân trang |
| `getRoomResults(input)` | Client API kết quả phòng |
| `buildHistorySeries(results)` | Chuẩn bị dữ liệu biểu đồ từ số câu đúng/tổng câu và thời gian |
| Page kết quả cá nhân, kết quả phòng và lịch sử | Hiển thị kết quả, lịch sử và biểu đồ |

Không tính lại điểm từ câu ngân hàng mới. Không thêm endpoint thống kê chỉ để vẽ biểu đồ nếu GET_HISTORY đã đủ; nếu cần nhiều trang phải tải rõ ràng, không lấy trang đầu rồi gọi đó là toàn bộ lịch sử. Việt dùng Chart.js theo README và mục 17 của bảng phân công. Phần đọc lựa chọn/lịch sử gọi logic thời gian của Quân khi cần, không viết timer/deadline riêng.

**Xong khi:** cá nhân chỉ thấy bài của mình, thành viên xem kết quả phòng sau đóng, biểu đồ dùng đúng dữ liệu và trạng thái rỗng/lỗi.

### Bàn giao T15.1 — API đọc cá nhân

- Việt đã triển khai `history_repository.c`, `history_service.c`, `history_handler.c`, header nội bộ riêng và Doxygen/ownership trong `history.h`. Hai hàm free có sẵn trong `models.c` được dùng lại. Build server/tests đã bổ sung nguồn history; không đổi schema, app/net hoặc module ghép/chấm/timer của Quân. Hai route lịch sử được đăng ký riêng theo yêu cầu tích hợp bên dưới.
- `LIST_MY_EXAMS` chỉ lấy attempts của user từ phiên; status là trạng thái toàn đề, xếp `exam_id DESC`. `GET_HISTORY` lấy `attempt_history` của user, lọc mode và xếp `submitted_at DESC, exam_id DESC`. Nộp sớm vẫn xuất hiện trong lịch sử dù phòng running. Room_code practice giữ null; điểm lấy từ snapshot/view cũ, không đọc đáp án ngân hàng đang biên tập. Phân trang limit 1..100, mặc định 20; offset không âm, mặc định 0; chỉ omit dùng mặc định; limit+1 xác định has_more, không cộng offset gây tràn.
- Service đọc thường dùng transaction đọc. Nếu có đề tới hạn thuộc lượt của user, bỏ snapshot đọc, mở transaction ghi và xác minh phiên lại rồi gọi `service_exam_finalize_due_tx` public của Quân cho các đề đó. Không chỉ xử lý ID trong trang/filter vì sẽ làm sai danh sách/kết quả. Không tự đóng/chấm bằng SQL riêng. Batch timeout chỉ được bàn giao sau COMMIT; lỗi ở lần đọc/encode sau đó không hủy batch đã commit. Rollback/DB busy trước commit không phát event. Không giữ transaction xuyên các trang hoặc rollback transaction caller khi BEGIN lồng bị từ chối.
- Handler nhận JSON envelope đã parse, dùng validator T03, dựng DTO đúng trường và kiểm kích thước toàn bộ envelope qua encoder thật. Trang không vừa trần 1 MiB trả PAYLOAD_TOO_LARGE, không gửi frame quá cỡ hoặc cắt trang âm thầm; out không giữ trang dở. Lỗi cấp phát JSON/encode trên dữ liệu hợp lệ trả INTERNAL_ERROR. Caller luôn free response/batch kể cả lỗi.
- Main `HistoryController` nối `listMyExams`/`getHistory` vào `DesktopAPI`, whitelist `HISTORY_METHODS`, trusted IPC và Preload. Auth/generation/epoch hiện hành quyết định response nào được nhận; lỗi DB/đường dẫn/token không đi qua IPC. Không tự retry đọc hoặc làm thay việc phục hồi UI T14; không thêm UI lịch sử/biểu đồ/getRoomResults của T15.2.
- Test của Việt: `make -C server test-history`, `sanitize-history` gồm 14 nhóm C trên DB tạm, parser → handler → encoder, quyền cá nhân/admin/phiên hết hạn/thu hồi, null/filter/phân trang/thứ tự, nộp sớm, snapshot sau sửa kho, timeout theo user ngoài trang/filter, event sau commit/lỗi đọc/encode, rollback commit, lỗi cấp phát từng điểm, DB busy/reader cùng writer và frame sát/vượt trần. Client có 7 test history, typecheck/contracts/build và smoke Electron qua Preload/IPC thật với transport kiểm thử. Hướng dẫn tại [development.md](development.md#api-đọc-lượt-và-lịch-sử-cá-nhân-t151).

**Router — đã tích hợp hai action lịch sử theo yêu cầu của người dùng:**

| Action | Handler thật đã có |
| --- | --- |
| `ACTION_LIST_MY_EXAMS` | `handle_list_my_exams` |
| `ACTION_GET_HISTORY` | `handle_get_history` |

Giữ guard HELLO/phiên, validator T03 và cơ chế log/response/event hiện có. Xếp response thành công hoặc lỗi trước rồi xử lý/free EventBatch, kể cả handler lỗi sau khi timeout đã commit. Không gọi lại service để retry một lần hoàn tất. Không tạo handler giả hoặc dùng test gọi handler để coi route TCP/TLS đã nghiệm thu.

**TLS đã kiểm:** `test-history-network` có 4 ca với server/parser/router/encoder thật trên DB tạm: guard HELLO/phiên, payload/defaults, quyền cá nhân kể cả admin và extension user_id, lọc/phân trang/has_more/thứ tự/null practice, nộp sớm trong phòng running, snapshot sau sửa kho, timeout/event một lần, frame quá lớn và kết nối còn dùng được. Test timeout chấp nhận cả timer lẫn request đọc hoàn tất; nhánh service giữ event đã commit khi đọc/encode lỗi được fault injection trong test C, chưa fault injection qua TLS. `test-network` tiếp tục kiểm toàn bộ luồng mạng hiện có. Tích hợp này chỉ thêm hai entry router, không đổi net/app hoặc logic chấm/timer của Quân.

### Bàn giao UI lịch sử & thống kê — phần T15.2

- Việt đã đưa UI lịch sử từ FE Prototype vào `features/history`, dùng component shadcn hiện có và Chart.js đúng README; chỉ đọc source prototype. Route `/app/history` thay màn chờ bằng page lazy load có bộ lọc chế độ/thời gian, thống kê, biểu đồ ngày, bảng 8 bài/trang và dialog chi tiết tóm tắt kết quả.
- Dùng getHistory thật qua Main/Preload đã có, tải toàn bộ trang limit=100 trước khi tính tổng. Có tiến độ tải; lỗi trang sau không công bố tổng một phần. Kiểm trang/ID trùng và đọc lại trang đầu khi có nhiều trang để phát hiện offset dịch chuyển, yêu cầu người dùng tải lại khi dữ liệu thay đổi. Không thêm endpoint thống kê hoặc tính điểm từ ngân hàng.
- HistoryStore bỏ response cũ khi đổi phiên/kết nối/unmount, xóa dữ liệu cũ ngay; xử lý retry và đọc lại khi reconnect/EXAM_CLOSED. Thống kê tỷ lệ có trọng số theo tổng câu, ngày theo múi giờ người xem, thời gian tính từ bắt đầu đến nộp. Không cache lịch sử vào localStorage và không đưa lỗi nội bộ lên UI.
- Hai action LIST_MY_EXAMS/GET_HISTORY đã nối router theo yêu cầu trực tiếp. Không sửa schema, net/app, bộ ghép, chấm, timer hoặc handler GET_ROOM_RESULTS của Quân. Test chỉ dùng DB tạm, giữ nguyên DB runtime/tài khoản/bài thi của người dùng.
- Kiểm thử: 10 regression store/thống kê/miền timestamp; bộ history/rooms/IPC/UI có 58 test đạt; typecheck/contracts/build đạt. Electron chạy UI → Preload → IPC → Main → C TLS thật với 105 kết quả, kiểm chart/filter/pagination/dialog/F5/viewport hẹp/lỗi/retry/tài khoản rỗng. Bốn ca TLS history và 14 nhóm C history đạt. Lệnh chạy và giới hạn kiểm thử ở [development.md](development.md#giao-diện-lịch-sử-và-thống-kê-cá-nhân-phần-t152).
- Đã sửa hai lỗi P3 sau rà soát: timestamp hợp lệ của protocol nhưng vượt miền Date không còn gây RangeError; bảng/dialog hiện “Không hiển thị được thời điểm”. Biểu đồ bỏ riêng các điểm không biểu diễn được ngày và ghi rõ số bài bị bỏ; các bài vẫn được giữ nguyên trong dữ liệu, bảng, bộ lọc và tổng thống kê. Không thu hẹp miền timestamp của protocol/validator hoặc sửa dữ liệu server.
- Đóng dialog bằng Escape/nút X trả focus về đúng button mở kết quả, kể cả ở trang bảng tiếp theo; chỉ focus nếu button còn trong DOM và không bị disabled. Giữ cách tháo dialog hiện có để không xuất hiện khung nội dung trống lúc đóng.
- Regression bổ sung: xác nhận response timestamp 0, biên Date, biên+1 và MAX_SAFE_INTEGER qua validator hiện có; kiểm formatter/series, không đổi dữ liệu và tổng. Electron giữ baseline C TLS thật, tiêm timestamp cực trị ở seam transport để kiểm bảng/dialog/Chart.js với một hoặc toàn bộ ngày không biểu diễn được; kiểm focus thực tế sau Escape và nút đóng. Typecheck/build, 58 test client và Electron đều đạt. Bản sửa hai lỗi chỉ đổi feature lịch sử/test/tài liệu, không sửa thêm file server hoặc phần của Quân.
- Phạm vi UI hoàn tất ở màn lịch sử/thống kê và dialog cá nhân. Page kết quả phòng, getRoomResults client và nối kết quả từ player chưa triển khai; T14 và toàn bộ T15.2 chưa được đánh dấu hoàn tất.

## Bảng nối 42 action → handler → API client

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
| LIST_TOPICS | handle_list_topics | Quân | listTopics |
| LIST_QUESTION_TYPES | handle_list_question_types | Quân | listQuestionTypes |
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
| GET_ASSET | handle_get_asset | Quân | downloadAsset — Main tải/kiểm tra, UI nhận dữ liệu hiển thị |
| UPDATE_ANSWER | handle_update_answer | Quân | updateAnswer |
| CLEAR_ANSWER | handle_clear_answer | Quân | clearAnswer |
| SUBMIT_EXAM | handle_submit_exam | Quân | submitExam |
| GET_HISTORY | handle_get_history | Việt | getHistory |
| BANK_LIST_TOPICS | handle_bank_list_topics | Việt | listBankTopics |
| BANK_GET_TYPE_CATALOG | handle_bank_get_type_catalog | Việt | getBankTypeCatalog |
| BANK_LIST_QUESTIONS | handle_bank_list_questions | Việt | listBankQuestions |
| BANK_GET_QUESTION | handle_bank_get_question | Việt | getBankQuestion |
| BANK_CREATE_QUESTION | handle_bank_create_question | Việt | createBankQuestion |
| BANK_UPDATE_QUESTION | handle_bank_update_question | Việt | updateBankQuestion |
| BANK_SET_QUESTION_ACTIVE | handle_bank_set_question_active | Việt | setBankQuestionActive |
| BANK_LIST_ASSETS | handle_bank_list_assets | Việt | listBankAssets |
| BANK_GET_ASSET_CHUNK | handle_bank_get_asset_chunk | Việt | Main tải chunk cho previewBankAsset |
| BANK_UPLOAD_BEGIN | handle_bank_upload_begin | Việt | Main điều phối trong uploadBankAsset |
| BANK_UPLOAD_CHUNK | handle_bank_upload_chunk | Việt | Main điều phối trong uploadBankAsset |
| BANK_UPLOAD_FINISH | handle_bank_upload_finish | Việt | Main điều phối trong uploadBankAsset |
| BANK_UPLOAD_ABORT | handle_bank_upload_abort | Việt | Main hủy upload |

## T16 — Kiểm thử tích hợp và chốt V1

**Phụ trách:** cả hai; Quân chuẩn bị công cụ tải/socket, Việt kiểm tra codec/client/khôi phục.

| Nhóm | Người phụ trách | Hàm/công cụ test đề xuất | Điều kiện đạt |
| --- | --- | --- | --- |
| Codec | Việt | `test_frame_fragmentation`, `test_coalesced_frames`, `test_utf8_and_limits` | Không mất/trộn frame, từ chối input lỗi |
| Socket | Quân | `test_partial_writes`, `test_disconnect_mid_frame`, `test_slow_reader` | Buffer/queue có giới hạn, cleanup đúng |
| TLS | Quân: server; Việt: client | `test_valid_ca`, `test_wrong_certificate` | Credential chỉ đi qua kênh đã xác minh |
| Auth | Việt | `test_register_login_logout`, `test_session_resume_and_expiry` | Phiên đúng vòng đời, không cấp quyền từ client |
| Quyền | Việt: helper; Quân: tích hợp exam/rooms/assets | `test_cross_user_attempt_access`, `test_non_owner_room_actions` | Không truy cập tài nguyên trái quyền |
| Chọn đề | Quân | `test_total_and_type_selection`, `test_plan_rollback` | Quota đúng, nhóm nguyên, không snapshot dở |
| Làm bài | Quân | `test_answer_revision`, `test_submit_once`, `test_deadline_boundary` | Lưu/nộp đúng một lần, đúng thời gian |
| Phân trang lựa chọn/lịch sử | Việt | `test_answers_changed_during_paging`, `test_large_answer_history` | Không trộn revision, mỗi frame trong trần |
| Media | Quân: GET_ASSET server; Việt: tải/hiển thị client | `test_asset_chunk_access`, `test_asset_hash_and_display` | Đúng quyền mỗi chunk; ghép, kiểm hash và hiển thị đúng |
| Reconnect | Việt: phiên/client; Quân: socket | `test_lost_response_after_commit`, `test_resume_replaces_old_socket` | Không tự tạo trùng bài, socket cũ mất quyền |
| Restart | Quân: bảo trì đề; Việt: khôi phục phiên/lịch sử | `test_restart_with_overdue_exams` | Quét quá hạn và trả đúng kết quả lịch sử |
| Event/UI | Quân: phát sự kiện; Việt: xử lý client/UI | `test_room_list_refresh_during_request`, `test_section_change_recovery` | Không mất dirty flag hoặc áp response cũ |
| Tải | Quân: công cụ/server; Việt: client và phối hợp đo | `run_multi_client_scenario(50)` | 50 client cùng kết nối/lưu bài; timer, heartbeat và phản hồi được đo |

Các hàm test là tên ca đề xuất, chọn framework phù hợp từng phần. Không thay test TCP/TLS bằng test trực tiếp SQL rồi coi luồng mạng đã chạy.

- [x] Đối chiếu các ca mục 12 protocol cho nghiệm thu cùng máy bằng test C/SQL, TLS, Main/IPC và hai Electron. Xem [kết quả, môi trường và giới hạn](t16-local-acceptance.md).
- [x] Phần Quân: đối chiếu các nhóm server mục 12 bằng test C/schema/TLS, bổ sung kiểm log/rollback/payload công khai và fairness. Ma trận bằng chứng tại [server-v1-acceptance.md](server-v1-acceptance.md). Bằng chứng IPC/Renderer và khôi phục cùng máy đã bổ sung ở [nghiệm thu T16](t16-local-acceptance.md).
- [x] Đo TCP/TLS, LOGIN và PING với 50 client cục bộ, gồm PING trong đợt LOGIN. Lệnh chạy ở [development.md](development.md#12-đo-tải-tcptls-với-50-client-t16).
- [x] Đo tải một phòng thi với 50 client qua TLS, gồm vào phòng, đọc đề, lưu đáp án, nộp theo đợt và kiểm tra tự chốt. Lệnh chạy ở [development.md](development.md#13-đo-tải-phòng-thi-với-50-client-t16).
- [x] Kiểm thử restart với phòng quá hạn. Đối chiếu SQLite trước khi client kết nối và đọc lại kết quả qua TLS. Xem [development.md](development.md#14-kiểm-thử-khởi-động-lại-với-phòng-quá-hạn-t16).
- [x] Đo PING ở 1, 10, 25 và 49 lượt đăng nhập đồng thời, 5 đợt mỗi mức. Xem [development.md](development.md#16-đo-ping-theo-mức-đăng-nhập-đồng-thời-t16).
- [x] Đo 50 kết nối TLS với 49 phòng bắt đầu/nộp đồng thời và đợt hỗn hợp 12 bắt đầu + 12 nộp + 25 LOGIN, có PING và phòng quá hạn độc lập. Công cụ business_load_test.py kiểm snapshot/điểm/revision/deadline, báo p50/p95/max, có FIFO nghiệp vụ và lượt I/O công bằng. Xem [nghiệm thu server](server-v1-acceptance.md).
- [x] Kiểm thử TLS với client đọc chậm và 32 lượt mở/đóng socket; chạy bộ test mạng với server build bật cảnh báo compiler, ASan, UBSan và kiểm tra rò bộ nhớ. Xem [development.md](development.md#15-kiểm-thử-socket-và-tài-nguyên-server-t16).
- [x] Client cài, typecheck và build từ checkout sạch. Các ca client và Electron kiểm việc dọn listener, đồng hồ và ObjectURL, ghi tại [nghiệm thu T16](t16-local-acceptance.md).
- [x] README dẫn đến cách tạo DB, dựng TLS, cài client, chạy hai tiến trình và kiểm thử. Đã xác minh checkout mới trong phạm vi cùng máy.
- [ ] Nghiệm thu trên hai máy LAN bằng địa chỉ IP thực, CA/SAN và firewall hoặc chuyển tiếp WSL.
- [x] Phần server: có [hướng dẫn checkout mới và triển khai TLS/LAN](server-deployment.md), kiểm build/DB/TLS/test bằng checkout sạch. Hướng dẫn hai máy đã viết; chưa có máy LAN thứ hai để nghiệm thu thực tế, không đánh dấu phần đó hoàn tất.

## Các mốc để merge theo từng phần

1. **Nền mạng:** T00–T06 — Electron HELLO/PING server C qua TLS.
2. **Tài khoản:** T07–T08 — login/logout/resume và profile thật.
3. **Một người làm bài:** T09.1, T10–T11, T15.1 và UI tối thiểu T14 — luyện tập dùng lại bộ ghép/lõi của Quân, đọc lại được bài sau reconnect.
4. **Nhiều người:** T12–T14 — phòng thi hoàn chỉnh, event và reconnect.
5. **Lịch sử và hoàn thiện:** T15.2–T16 — UI kết quả/biểu đồ, kiểm thử tải và hướng dẫn chạy.

**Admin quản lý kho:** T09.2.1–T09.2.8 đã có kế hoạch chi tiết theo DB v6, triển khai sau đặc tả protocol/DTO quản trị. Các mốc V1 phía trên không được dùng để đánh dấu mục 15 đã hoàn thành.

Không cần hoàn thiện giao diện đẹp ở mốc đầu. Mỗi PR nên có một hành vi thử được, interface cần thiết và kiểm thử tương ứng; tránh một PR chứa toàn bộ server hoặc toàn bộ client.


### Chủ đề chỉ đọc và xác nhận trong giao diện kho

Theo phạm vi cập nhật, kho chỉ dùng bốn chủ đề Từ vựng, Ngữ pháp, Đọc hiểu và Nghe hiểu. Bỏ tab/màn CRUD Chủ đề; URL `/app/bank/topics` chuyển về danh sách câu hỏi. Gỡ BANK_CREATE_TOPIC/BANK_UPDATE_TOPIC khỏi wire, validation, handler đăng ký route, Main/IPC/Preload và DesktopAPI. Tên action cũ trả UNKNOWN_ACTION; giữ hai API đọc BANK_LIST_TOPICS/LIST_TOPICS và ID DB hiện có cho bộ lọc, tạo câu hỏi và tạo đề. Các mô tả CRUD chủ đề ở phần T09.2.2 cũ là lịch sử, không còn là API được hỗ trợ. Không sửa schema, không xoá/chuyển ID dữ liệu đang dùng; init_db.py tạo DB mới có sẵn bốn chủ đề, cả với và không có --demo, không thay file DB có sẵn.

Kho không còn dùng window.confirm. BankConfirmProvider dùng AlertDialog, nút hủy nhận focus, Escape tương đương hủy; “Ở lại” giữ nguyên bản nháp, “Bỏ thay đổi và rời” mới bỏ thay đổi. Xoá câu/ngữ liệu/bảng/tệp và chuyển mẫu đáp án dùng chung dialog này; không xoá dữ liệu âm thầm hoặc dùng toast để xin xác nhận. Không thay transport/net; router chỉ gỡ hai dòng đăng ký handler cũ.

Regression `npm --prefix client run test:bank:topics-ui` kiểm không có tab/API ghi, redirect URL cũ, danh sách bốn chủ đề, focus, cancel/Escape giữ bản nháp và chấp nhận rời trang; chặn native confirm để phát hiện hồi quy. Test authoring dùng nút xác nhận thật cho áp mẫu và bỏ media. Contract còn 42 action (29 gốc + 13 BANK_*); TLS kiểm action cũ bị từ chối, đọc role hiện tại và các luồng kho/phòng/media vẫn hoạt động. Sau cập nhật cần khởi động lại server đang chạy và mở lại client để nạp Main/Preload mới; không khởi tạo lại hoặc seed đè DB người dùng.

Regression nhanh `npm --prefix client run test:bank:choice-confirm` kiểm dropdown nghe tổng hợp mở dialog, chỉ chuyển từ chữ/ảnh sang bốn số sau khi chấp nhận. Helper dropdown đợi quyết định của dialog trước khi so giá trị, không bỏ qua bước xác nhận hoặc gọi native confirm.


Bộ chọn phân loại trong editor theo thứ tự Trình độ → Chủ đề → Dạng câu → Độ khó. Danh sách dạng lấy category/levels từ BANK_GET_TYPE_CATALOG, đối chiếu bốn tên chủ đề, không hardcode ID hoặc tự chọn dạng đầu tiên. 21 tên dạng hiển thị đúng bảng server/sql/README.md. Đổi cấp/chủ đề chỉ giữ dạng cũ nếu còn hợp lệ; nội dung, media, target, lựa chọn và đáp án vẫn giữ. Trình độ chưa chọn dạng được giữ riêng trong state UI và đi theo câu khi chọn/thêm/sắp xếp/xóa; không gửi cặp level/type chưa hoàn chỉnh lên wire. Save chặn lựa chọn còn thiếu hoặc dữ liệu cũ sai chủ đề. DB/protocol và phần net không đổi.

Regression: test:bank có 29 test; test:bank:classification kiểm UI/phím/chuột, lưu/F5, chặn lưu dở/sai chủ đề và giữ draft khi chuyển/sắp xếp/xóa câu. test_catalog_readme.py so đủ 21 tên, bốn nhóm và 83 cặp cấp/dạng giữa README, schema và UI. Đã seed riêng 22 media (11 ảnh, 11 audio tiếng Nhật) vào DB người dùng, tổng 24; không sửa nhóm/câu/tài khoản/đề cũ.


## Bàn giao UI còn lại — luyện tập/player/kết quả

Nhánh `feat/practice-exam-results-ui` chuyển các màn từ prototype của Việt sang client chính, gồm cấu hình luyện tập, player 21 dạng, kết quả cá nhân và phòng; phòng đang thi có nút vào làm bài. UI và tương tác được nghiệm thu với preview Renderer cách ly, có label và chặn ID thi thật khi chưa có liveAdapter. DB/protocol/Main/Preload và nghiệp vụ của Quân giữ nguyên. Nối adapter theo [exam-ui-handover.md](exam-ui-handover.md); chưa đánh dấu T11/T14/T15.2 end-to-end hoàn tất.


### Ranh giới bàn giao nối nghiệp vụ sau UI

Phần dưới ghi lại trạng thái lúc bàn giao UI. Sau đó, PR #44 đã nối luồng thi và luyện tập với server qua Main/IPC/Preload. Kết quả kiểm tra thực tế của luồng đã nối nằm trong [nghiệm thu T16 cùng máy](t16-local-acceptance.md).

Đã xác minh source: luồng tạo/vào/sảnh/bắt đầu/đóng phòng chạy thật; chưa nối từ sảnh sang player và các method làm bài/kết quả vẫn ở PlannedDesktopAPI. START_PRACTICE đã có implementation/route C trên nhánh feat/practice-server; Main/IPC/Preload và liveAdapter vẫn chưa nối. Người nhận làm theo [checklist nối từng tầng](exam-ui-handover.md#checklist-người-nhận-phải-nối-theo-thứ-tự), gồm backend T11, 9 method/3 event Main–IPC–Preload, liveAdapter, điều hướng, recovery/media, submit và kết quả. Không coi UI có nút hoặc contract có type là đã tích hợp.


## Bàn giao Quân sau schema câu đơn

Bộ ghép T09.1 và API thi T10 chuyển sang câu đơn. Snapshot dùng exam_snapshots/room_attempt_snapshots, quota theo số câu. GET_EXAM_SECTION dùng items và after_position cho cả đang thi và xem lại theo xác nhận của Quân. Việt cập nhật client theo contract mới. Chi tiết luồng, phạm vi và điểm tích hợp tại [bàn giao backend câu đơn](quan-single-question-handoff.md).
