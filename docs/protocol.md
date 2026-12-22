# Giao thức TCP NihonQuiz — phiên bản 1

Tài liệu quy định cách client Electron và server C trao đổi dữ liệu qua TCP, gồm phiên có token khôi phục và phân trang đáp án theo phiên bản. Mô hình dữ liệu tham chiếu [database.md](database.md) và [schema.sql](../server/sql/schema.sql).

## 1. Phạm vi và quy ước

- Mỗi client duy trì một kết nối TCP. Electron Main quản lý socket và codec; Renderer gọi API qua Preload/IPC. Server dùng socket không chặn và `select()`.
- Phiên đăng nhập có thể khôi phục bằng token; sau xác thực, server gắn phiên vào kết nối đang dùng. Server lấy người dùng từ phiên, không tin `user_id`, chủ phòng, điểm hoặc thời gian do client gửi.
- Tên lệnh/sự kiện dùng `UPPER_SNAKE_CASE`; tên trường dùng `snake_case`. Tên trường và giá trị enum phân biệt hoa/thường.
- JSON dùng UTF-8, không BOM. Nội dung là object/array JSON thực, không phải chuỗi chứa JSON đã escape.
- ID và số đếm là số nguyên JSON. ID/vị trí dương nằm trong `1..9007199254740991`; số đếm, revision, cursor/offset và timestamp không âm nằm trong `0..9007199254740991` để C và JavaScript trao đổi chính xác. Thời lượng là số nguyên dương trong cùng miền. Kiểm tra tràn cả khi cộng tổng câu, thời lượng và tính deadline. Không dùng chuỗi số, số có phần lẻ hoặc boolean thay cho số nguyên.
- Các trường bắt buộc là số nguyên JSON, kể cả version, phải có token số nguyên trong JSON gốc: `1` hợp lệ, `1.0` và `1e0` không hợp lệ. JavaScript phải đối chiếu token gốc khi kiểm tra kiểu, không chỉ dùng Number.isSafeInteger sau JSON.parse vì `1.0000000000000001` có thể đã bị làm tròn thành `1`, hoặc `1e-400` thành `0`. Quy tắc này áp dụng theo schema của trường đã biết; không áp đặt kiểu số nguyên cho trường mở rộng chưa biết.
- Phía gửi JavaScript kiểm tra các trường đã biết trên object đầu vào trước `JSON.stringify` và kiểm tra lại JSON sau serialize. Không để `NaN`/`Infinity`/`-Infinity` bị chuyển thành `null` rồi được nhận ở trường nullable; `null` tường minh vẫn hợp lệ theo schema. Trường tùy chọn chỉ được bỏ qua khi không có mặt, không dùng `undefined` để che giá trị sai kiểu.
- Thời gian là Unix timestamp UTC theo **giây**; thời lượng là số nguyên giây. `null` biểu thị chưa có giá trị. Client chỉ đổi múi giờ khi hiển thị.
- Vị trí phần thi, nhóm, câu và lựa chọn bắt đầu từ **1**. `position` của câu là số thứ tự toàn đề, không đánh lại từ 1 khi đổi phần.
- Bên nhận bỏ qua trường chưa biết; vẫn kiểm tra trường bắt buộc, kiểu và enum. Không phụ thuộc thứ tự key trong object.
- Frame ứng dụng chạy trên TCP được bảo vệ bằng TLS khi dùng tài khoản/token thật, kể cả trong LAN. Client phải xác minh chứng chỉ server bằng CA đã cấu hình; không tự bỏ qua lỗi chứng chỉ hoặc hạ xuống TCP thuần khi reconnect. TLS không đổi định dạng frame bên dưới. Không ghi mật khẩu, token hoặc toàn bộ request/response xác thực vào log.

### 1.1. Phạm vi hợp đồng V1

V1 gốc bao gồm 29 lệnh tại mục 7.1–7.3: tài khoản, danh mục để chọn đề, phòng thi, luyện tập, lưu/nộp bài, media, kết quả/lịch sử và khôi phục phiên. Server công bố hỗ trợ V1 phải triển khai các lệnh gốc này theo cùng hành vi; không trả `UNKNOWN_ACTION` cho một lệnh gốc còn thiếu trong triển khai.

Phần thi/luyện tập có 29 action tại mục 7.1–7.3. Mục 7.4 định nghĩa 13 action mở rộng BANK_* cho admin quản lý ngân hàng: nhóm/câu hỏi, lựa chọn/đáp án đúng, chủ đề, danh mục và media. Tổng đặc tả là 42 action; server triển khai module admin phải hỗ trợ đủ 13 action đó. Client V1 cũ vẫn dùng được 29 action gốc.

Thay đổi role qua mạng, đổi mật khẩu và xem lại đáp án đúng/transcript dành cho người thi vẫn ngoài phạm vi này. Role admin được cấp tại server, không do client tự chọn. T01 thống nhất đủ 42 action trong ProtocolAction/NQ_ACTIONS của C và Action/RequestPayloads/ResponsePayloads của TypeScript; helper đổi tên/nhận diện action cũng bao gồm BANK_*. T03 cung cấp codec và kiểm tra kiểu dữ liệu trên dây lúc chạy, không thay thế kiểm tra nghiệp vụ/quyền/DB. Socket/router nối ở T04; handler và IPC admin triển khai ở T09.2. Có codec/contract không đồng nghĩa API đã được nối và chạy.

### 1.2. Tương thích và thay đổi phiên bản

- `version` là phiên bản **giao thức trên dây**, độc lập phiên bản ứng dụng và `PRAGMA user_version` của SQLite. Nâng schema nội bộ không tự làm đổi `version`.
- Đối với V1, giữ nguyên kiểu, ý nghĩa, nullability, mã lỗi và hành vi của các trường/lệnh đã quy định. Không đổi tên trường, thay đơn vị giây thành mili giây hoặc đổi cấu trúc payload mà vẫn dùng `version: 1`.
- Có thể thêm trường bổ sung không ảnh hưởng hành vi cũ trong cùng V1; bên nhận bỏ qua trường chưa biết. Không tự thêm giá trị mới vào enum mà client cũ phải hiểu. Event chưa biết tên được client bỏ qua và có thể ghi log tên event, không đóng kết nối vì riêng lý do đó.
- Lệnh mới trong cùng V1 chỉ được coi là phần mở rộng tùy chọn: client mới phải xử lý `UNKNOWN_ACTION` và vẫn dùng được tập lệnh V1 gốc. Tính năng mới bắt buộc, thay đổi enum/kiểu/ý nghĩa hoặc bỏ lệnh cần phiên bản giao thức mới; không sửa ngầm hợp đồng V1.
- Không hứa phát lại event hoặc thực hiện request đúng một lần xuyên reconnect. Các giới hạn này là hành vi V1 đã chốt ở mục 3.5 và 4.4; thay đổi triển khai không được làm client tự suy ra thao tác thất bại chỉ từ timeout.
- Một phiên bản chỉ được coi là đã kiểm chứng tương thích sau khi client và server chạy qua các ca kiểm tra mục 12. Kiểm tra kiểu/JSON của tài liệu chưa thay thế kiểm thử tích hợp TCP/TLS, DB và reconnect.

## 2. Đóng gói thông điệp

### 2.1. Frame

```text
┌───────────────────────────────┬──────────────────────────┐
│ Độ dài payload: 4 byte       │ Payload: N byte          │
│ uint32, big-endian           │ JSON UTF-8               │
└───────────────────────────────┴──────────────────────────┘
```

`N` chỉ đếm byte payload, không tính header. Giới hạn `1 <= N <= 1048576` (1 MiB), áp dụng cả hai chiều. Không thêm NUL, dấu xuống dòng hoặc dấu phân cách sau JSON.

Ví dụ `{"x":1}` có 7 byte, header là `00 00 00 07`. Với tiếng Nhật, dùng số **byte UTF-8**, không dùng số ký tự hoặc `string.length` trong JavaScript.

### 2.2. Nhận và gửi

Một lần `recv()`/sự kiện `data` có thể chứa nửa header, một phần payload hoặc nhiều frame. Codec phải:

1. Tích lũy đủ 4 byte header.
2. Đọc `N`, kiểm tra giới hạn trước khi cấp phát payload.
3. Chờ đủ `N` byte, giải mã UTF-8 và parse đúng một JSON object.
4. Chuyển object cho router, tiếp tục lấy frame còn lại; giữ phần chưa đủ cho lần nhận sau.

Phía gửi dùng hàng đợi riêng từng kết nối, giữ offset khi `send()` gửi một phần. Không xen byte hai frame. `EAGAIN`/`EWOULDBLOCK` giữ dữ liệu chờ lần socket ghi được; `EINTR` thử lại.

Độ dài 0/quá giới hạn, UTF-8 lỗi, JSON lỗi, key JSON trùng hoặc root không phải object: đóng kết nối và ghi log lý do. EOF giữa frame: bỏ frame dở, không thực hiện request đó. Envelope lỗi chỉ được trả response nếu đọc được `request_id` và `action` hợp lệ; nếu không thì đóng kết nối.

Đóng kết nối nếu frame chưa hoàn tất sau 15 giây kể từ byte đầu tiên của frame. Hàng đợi gửi tối đa 4 MiB/kết nối, tính cả header và payload chưa gửi; vượt giới hạn thì đóng kết nối chậm.

## 3. Envelope

Mỗi thông điệp có `version: 1` và `type`. Client chỉ gửi `request`; server chỉ gửi `response` hoặc `event`.

### 3.1. Request

```json
{
  "version": 1,
  "type": "request",
  "request_id": "req-42",
  "action": "UPDATE_ANSWER",
  "payload": {
    "exam_id": 12,
    "position": 3,
    "selected_option_position": 2
  }
}
```

- `request_id`: chuỗi ASCII dài 1–64 byte, chỉ gồm chữ, số, `_`, `-`; duy nhất trong vòng đời kết nối.
- `action`: tên lệnh ở mục 7. Không có tham số vẫn gửi `payload: {}`.
- Mỗi request hợp lệ có đúng một response nếu kết nối còn hoạt động. Lỗi nghiệp vụ không làm ngắt kết nối.

`action` phải khớp `[A-Z][A-Z0-9_]{0,63}` và `payload` luôn là object, không nhận `null`, array hoặc chuỗi JSON. Thiếu/sai trường envelope (`version`, `type`, `request_id`, `action`, `payload`) trả `INVALID_ENVELOPE` nếu có cặp ID/tên lệnh đúng định dạng để ghép phản hồi; nếu không thì đóng kết nối như mục 2.2. Envelope hợp lệ nhưng tên lệnh không có trong danh mục trả `UNKNOWN_ACTION`; trường nghiệp vụ sai trong object payload trả `INVALID_PAYLOAD`. `version` là số nguyên nhưng khác 1 trả `UNSUPPORTED_VERSION` rồi đóng kết nối.

Chuỗi phải giải mã thành Unicode hợp lệ: từ chối surrogate đơn lẻ hoặc ký tự NUL (`U+0000`, kể cả dạng escape). Không để parser C cắt chuỗi ở NUL rồi tiếp tục xử lý thông điệp như hợp lệ. Vi phạm mã hóa hoặc cấu trúc JSON đóng kết nối theo mục 2.2.

### 3.2. Response thành công

```json
{
  "version": 1,
  "type": "response",
  "request_id": "req-42",
  "action": "UPDATE_ANSWER",
  "ok": true,
  "server_time": 1795900000,
  "payload": {
    "exam_id": 12,
    "position": 3,
    "selected_option_position": 2,
    "answers_revision": 7
  }
}
```

`request_id` và `action` giữ nguyên từ request. `server_time` là lúc server tạo response. `ok: true` có `payload` là object và không có `error`.

Client chỉ áp response khi cả `request_id` và `action` khớp request gốc trên cùng kết nối. Response đến muộn của request đã timeout được đối chiếu với thông tin request cũ, không áp vào thao tác mới. Response có ID chưa từng gửi hoặc sai action là lỗi giao thức: dừng xử lý dữ liệu của kết nối và đóng để đồng bộ lại. Response/event sai phiên bản, sai cấu trúc hoặc sai kiểu của trường đã biết cũng là lỗi giao thức; không ép kiểu để tiếp tục.

### 3.3. Response lỗi

```json
{
  "version": 1,
  "type": "response",
  "request_id": "req-42",
  "action": "UPDATE_ANSWER",
  "ok": false,
  "server_time": 1795900300,
  "error": {
    "code": "EXAM_EXPIRED",
    "message": "Bài thi đã hết giờ.",
    "details": {"exam_id": 12}
  }
}
```

`ok: false` có `error`, không có `payload`. `code` ổn định để client xử lý; `message` dùng hiển thị và có thể thay đổi. `details` luôn là object, dùng `{}` khi không có thông tin bổ sung. Không trả SQL, stack trace, password hash hoặc đường dẫn nội bộ.

Payload `{}` của PING, LOGOUT, BANK_UPLOAD_ABORT và ROOM_LIST_UPDATED nghĩa là không có trường bắt buộc trong V1, không cấm trường bổ sung tương thích. Bên gửi hiện dùng `{}`; bên nhận chấp nhận object có trường chưa biết và bỏ qua chúng theo mục 1.2. Payload vẫn phải là object, không nhận null, array hoặc kiểu nguyên thủy.

Nếu gặp mã lỗi mở rộng chưa biết, client hiển thị `message` hoặc thông báo lỗi chung, không tự retry thao tác ghi chỉ vì chưa nhận diện code. Lỗi nghiệp vụ không phải lỗi cấu trúc response.

### 3.4. Event

```json
{
  "version": 1,
  "type": "event",
  "event": "ROOM_UPDATED",
  "server_time": 1795900000,
  "payload": {"exam_id": 12}
}
```

Event không có `request_id`, `action`, `ok`; client không trả lời event. Event báo thay đổi để tải lại dữ liệu khi cần, không thay response của request.

### 3.5. Thứ tự và timeout

- Server xử lý tuần tự request trên từng kết nối theo thứ tự nhận, bao gồm thứ tự ghi đáp án. Client ghép response bằng `request_id`; event có thể xuất hiện giữa các response.
- Chỉ trả thành công/phát event sau khi transaction commit. Trên kết nối gây thay đổi, xếp response trước event tương ứng.
- Client chờ response tối đa 15 giây. Timeout là **chưa biết kết quả**, không đồng nghĩa thất bại. Response đến muộn vẫn được nhận diện, không áp dụng sang request khác.
- Không tự gửi lại thao tác tạo phòng, bắt đầu luyện tập hoặc bắt đầu thi sau timeout. Dùng lệnh đọc để đối chiếu. V1 không có khóa chống tạo trùng xuyên kết nối.
- Không tái sử dụng `request_id`. Nếu phát hiện trùng, server đóng kết nối. Không yêu cầu server lưu toàn bộ lịch sử ID; client dùng bộ đếm tăng dần hoặc ID ngẫu nhiên để bảo đảm duy nhất.

## 4. Kết nối, phiên và quyền

### 4.1. Xác thực và gắn kết nối

1. Client mở TCP, hoàn tất TLS rồi gửi `HELLO` trước mọi lệnh ứng dụng. Server chỉ chấp nhận `version = 1`; phiên bản khác trả `UNSUPPORTED_VERSION` rồi đóng kết nối.
2. Sau `HELLO`, cho phép `REGISTER`, `LOGIN`, `RESUME_SESSION`, `PING`. Các lệnh khác cần phiên đã xác thực và còn hiệu lực.
3. `LOGIN` tạo phiên mới và trả `{user, session}`. `RESUME_SESSION` xác thực token để gắn lại phiên đã có; không tạo bài làm hoặc phòng mới.
4. Một kết nối chỉ gắn một phiên; phải `LOGOUT` trước khi đăng nhập tài khoản khác. Gọi `LOGIN`/`RESUME_SESSION` trên kết nối đã xác thực trả `ALREADY_AUTHENTICATED`.
5. Một tài khoản có thể có nhiều phiên từ các lần đăng nhập độc lập. Event cá nhân gửi đến mọi kết nối đang gắn với phiên hợp lệ của tài khoản đó.
6. Mỗi phiên chỉ gắn tối đa một kết nối tại một thời điểm. Resume thành công chuyển phiên sang kết nối mới một cách nguyên tử, vô hiệu hóa quyền của kết nối cũ rồi đóng kết nối cũ. Cách này xử lý cả trường hợp server chưa phát hiện socket cũ đã mất mạng.
7. EOF, lỗi socket, timeout hoặc restart server chỉ mất liên kết kết nối; **không thu hồi token**. `LOGOUT` thu hồi phiên hiện tại trong DB, xóa liên kết và yêu cầu client xóa token. Không xóa bài làm, phòng, đáp án hoặc kết quả.

Client gửi `PING` sau 20 giây không gửi request. Server đóng kết nối nếu 60 giây không nhận request hoàn chỉnh; frame dở vẫn chịu timeout 15 giây. `PING` không cần đăng nhập và có `server_time` như mọi response.

Tài khoản được suy ra từ phiên. `exam_id` chỉ định tài nguyên, không cấp quyền. Chỉ chủ phòng được bắt đầu/kết thúc phòng; thành viên được đọc phòng, đề và kết quả phòng; chỉ người làm được sửa/nộp bài và xem lịch sử cá nhân. Danh sách phòng công khai cho người đã đăng nhập.

`User.role` là `user` hoặc `admin`, do server đọc từ DB. Đăng ký luôn tạo `user`; dữ liệu `role` do client tự gửi không được dùng để cấp quyền. `UPDATE_PROFILE` chỉ đổi tên hiển thị. Cả hai role đều tuân theo quyền thành viên, chủ phòng và sở hữu bài; `admin` không được tự động xem/sửa bài người khác. Các action BANK_* ở mục 7.4 yêu cầu role admin hiện tại trong DB; quyền quản trị kho không cấp quyền xem/sửa bài của người khác. Khi kiểm tra quyền, dùng dữ liệu server hiện tại, không tin role cache trong Renderer hoặc gán quyền cố định từ token. Sau `LOGIN`, `RESUME_SESSION`, `GET_PROFILE`, `UPDATE_PROFILE`, response phải có role hiện tại trong `User`.

### 4.2. Token khôi phục phiên

Token là chuỗi bí mật ngẫu nhiên do **server C** tạo, không phải JWT và không chứa username, mật khẩu hoặc quyền tự khai báo.

| Thuộc tính | Quy định |
| --- | --- |
| Nguồn ngẫu nhiên | CSPRNG của hệ điều hành hoặc thư viện mật mã; kiểm tra lỗi, không dùng `rand()`, timestamp hoặc ID tăng dần |
| Định dạng | 32 byte ngẫu nhiên, mã hóa thành 64 ký tự hex chữ thường `[0-9a-f]` |
| Thời hạn | Hết hiệu lực tuyệt đối sau 86400 giây (24 giờ) kể từ `LOGIN` |
| Tra cứu server | SHA-256 của chuỗi token ASCII chính xác; DB chỉ lưu hash, không lưu token gốc |
| Truyền trên mạng | Chỉ ở response `LOGIN` và request `RESUME_SESSION`, qua kết nối TLS đã xác minh |
| Gia hạn | `PING`, request nghiệp vụ và `RESUME_SESSION` không kéo dài hạn dùng |
| Thu hồi | `LOGOUT` thu hồi phiên hiện tại; các phiên đăng nhập độc lập khác vẫn có hiệu lực |

`SessionCredentials` trong response `LOGIN` là `{resume_token, expires_at}`. `SessionInfo` trong response `RESUME_SESSION` chỉ có `{expires_at}`. Token có quyền khôi phục tài khoản, nên không trả qua `GET_PROFILE`, `GET_EXAM`, event hoặc IPC cho Renderer.

Trong V1 token giữ nguyên qua các lần resume đến khi hết hạn/thu hồi. Không xoay token trong `RESUME_SESSION`: nếu server đã nhận nhưng response bị mất, client vẫn dùng được token cũ để thử lại trên kết nối mới. Đăng nhập bằng mật khẩu luôn tạo token ngẫu nhiên mới; không nhận token do client chọn để tạo phiên.

Resume chỉ thành công khi định dạng đúng, hash tồn tại, `revoked_at IS NULL`, tài khoản tồn tại và `server_time < expires_at`. Token sai định dạng trả `INVALID_PAYLOAD`; token đúng định dạng nhưng không tồn tại, hết hạn hoặc bị thu hồi cùng trả `INVALID_SESSION`, không tiết lộ lý do chi tiết. Kết nối vẫn chưa đăng nhập, client xóa token và yêu cầu đăng nhập lại.

Kiểm tra phiên trước mỗi request cần đăng nhập và trước khi phát event cá nhân. Vòng I/O cũng kiểm tra hết hạn ít nhất mỗi giây. Phiên đang gắn kết nối hết hạn/bị thu hồi: vô hiệu hóa quyền trước, gửi `SESSION_ENDED` nếu còn gửi được rồi đóng kết nối. Request phát hiện phiên không còn hiệu lực trả `INVALID_SESSION` trước khi đóng; không thực hiện nghiệp vụ. Phòng/bài vẫn chạy theo đồng hồ server.

Các quy tắc token ngẫu nhiên, hạn dùng phía server và bảo vệ đường truyền tham chiếu [OWASP Session Management](https://cheatsheetseries.owasp.org/cheatsheets/Session_Management_Cheat_Sheet.html). Thời hạn 24 giờ và không xoay khi resume là lựa chọn của giao thức NihonQuiz.

### 4.3. Lưu token tại client

- Electron Main giữ token trong bộ nhớ để tự resume sau lỗi mạng; không lưu mật khẩu để đăng nhập lại tự động.
- Nếu lưu qua lần mở ứng dụng, dùng `safeStorage` với cơ chế mã hóa của hệ điều hành, lưu bản mã trong thư mục dữ liệu ứng dụng. Chỉ Main được giải mã và gửi token; Preload chỉ cung cấp trạng thái đăng nhập và thao tác tài khoản, không có API lấy token.
- Kiểm tra backend bảo mật thực sự khả dụng; nếu không có hoặc dùng fallback không được bảo vệ như `basic_text`, chỉ giữ trong bộ nhớ. Không lưu token dạng rõ trong JSON, `localStorage`, log, URL hoặc cấu hình repo. Chọn API phù hợp phiên bản Electron của dự án theo [tài liệu safeStorage](https://www.electronjs.org/docs/latest/api/safe-storage).
- Lưu token gắn với danh tính server đã xác minh (host, port, cấu hình CA), không tự gửi token cho server khác sau khi đổi địa chỉ.
- Khi `LOGOUT` thành công, token hết hạn hoặc `INVALID_SESSION`: xóa token khỏi bộ nhớ và đĩa. Đăng xuất lúc offline phải dừng reconnect, xóa token cục bộ; chưa thể bảo đảm thu hồi trên server cho đến khi gửi được yêu cầu hoặc token hết hạn. Không hiển thị là đã thu hồi từ xa nếu chưa có xác nhận.

### 4.4. Kết nối lại và đồng bộ trạng thái

1. Khi mất kết nối, vô hiệu hóa thao tác cần mạng và hiển thị trạng thái đang kết nối lại. Chỉ một vòng reconnect hoạt động; thử sau 1, 2, 4, 8 rồi tối đa 15 giây, cộng jitter 0–500 ms. Reset thời gian chờ sau khi resume thành công.
2. Mở kết nối mới, xác minh TLS, gửi `HELLO`, rồi `RESUME_SESSION` với token đã lưu nếu còn hạn. Mỗi kết nối dùng request ID mới; không chuyển request đang chờ từ socket cũ sang socket mới.
3. Mất response resume: đóng socket chưa rõ trạng thái và thử lại bằng cùng token trên kết nối mới. Chỉ retry lỗi vận chuyển hoặc `SERVER_BUSY`; không tự bỏ qua lỗi chứng chỉ, sai phiên bản hoặc `INVALID_SESSION`. Token hết hạn/không hợp lệ thì chuyển sang màn hình đăng nhập.
4. Sau resume, tải lại `LIST_MY_EXAMS` và `GET_EXAM` cho bài đã mở. Nếu đang ở phòng chờ thì gọi `GET_ROOM`/`LIST_ROOM_MEMBERS`. Không gọi lại `CREATE_ROOM`, `JOIN_ROOM`, `START_ROOM` hoặc `START_PRACTICE` để phục hồi.
5. Lấy thời gian và phiên bản đáp án từ `GET_EXAM`, tải các trang `GET_EXAM_ANSWERS` cùng phiên bản làm trạng thái chính thức. Nếu bài còn mở, tải phần hiện tại qua `GET_EXAM_SECTION`. Đã nộp/hết giờ thì hiển thị kết quả; đã chuyển phần thì không khôi phục quyền sửa phần cũ.
6. Lựa chọn chưa có xác nhận giữ riêng trạng thái chưa đồng bộ. Sau khi đọc lại server, chỉ gửi lại nếu bài/phần còn mở và người dùng vẫn muốn giữ lựa chọn đó; không tự phát lại thao tác có thể ghi đè đáp án mới từ phiên khác. Event bị lỡ không được phát lại.

## 5. Kiểu dữ liệu dùng chung

Mục 5.5 định nghĩa kiểu chuẩn của các payload response bằng cú pháp TypeScript để hai phía C/TypeScript đối chiếu. Các bảng và ví dụ phải tuân theo các kiểu này. Mọi trường của object response đều **bắt buộc xuất hiện**, trừ thuộc tính có dấu `?` trong node nội dung. Trường nullable phải gửi `null`, không bỏ key; danh sách rỗng gửi `[]`, không gửi `null`. Giá trị `false`/0 là dữ liệu hợp lệ ở các trường tương ứng, không dùng để thay cho `null`.

### 5.1. Tài khoản, phòng và kết quả

| Kiểu | Các trường |
| --- | --- |
| `User` | `id`, `username`, `display_name`, `role` |
| `RoomSummary` | `exam_id`, `room_code`, `owner_id`, `owner_name`, `status`, `member_count`, `question_count`, `duration_seconds`, `deadline_at`, `exam_format`, `jlpt_level`, `selection_mode` |
| `Member` | `user_id`, `display_name`, `is_owner` (boolean), `joined_at`, `submitted_at` |
| `Result` | `exam_id`, `user_id`, `mode`, `room_code`, `started_at`, `submitted_at`, `submit_reason`, `correct_count`, `question_count` |

`status`: `waiting`, `running`, `finished`. `room_code` là `null` cho luyện tập. `started_at`, `deadline_at`, `submitted_at` có thể `null` khi chưa có giá trị. `jlpt_level`: `N1`–`N5` hoặc `null`. `question_count` có thể `null` ở phòng `by_type` đang chờ; khi bắt đầu là tổng số câu thực tế.

`submit_reason`: `manual`, `timeout`, `room_closed`. Chỉ trả kết quả sau khi bài đã nộp. Điểm là số câu đúng, chưa quy đổi sang thang điểm JLPT. Câu chưa trả lời tính là sai.

Danh sách phân trang nhận `limit` là số nguyên trong `1..100`, mặc định 20; `offset` là số nguyên không âm, mặc định 0. Chỉ dùng mặc định khi trường bị bỏ qua. `limit=0`, `offset<0`, null, sai kiểu hoặc vượt giới hạn trả `INVALID_PAYLOAD`; `offset=0` hợp lệ, không tự ép giá trị sai về giới hạn. Response có `items`, `limit`, `offset`, `has_more`. Phòng/lượt cá nhân xếp `exam_id DESC`; lịch sử xếp `submitted_at DESC, exam_id DESC`; thành viên/kết quả phòng xếp `user_id ASC`; chủ đề xếp `id ASC`; dạng bài xếp theo `jlpt_question_types.position`. Dữ liệu thay đổi giữa hai trang có thể làm dịch offset; tải lại từ trang đầu khi làm mới.

### 5.2. Cấu hình đề `ExamConfig`

Đề tùy chỉnh chọn tổng số câu theo độ khó:

```json
{
  "exam_format": "custom",
  "selection_mode": "total",
  "topic_id": null,
  "jlpt_level": null,
  "duration_seconds": 900,
  "difficulty_quotas": {"1": 3, "2": 0, "3": 4, "4": 0, "5": 3}
}
```

Đề chọn nguyên bài theo dạng:

```json
{
  "exam_format": "custom",
  "selection_mode": "by_type",
  "topic_id": null,
  "jlpt_level": "N3",
  "duration_seconds": 1800,
  "type_quotas": [
    {"question_type": "sentence_composition", "difficulty": 3, "quantity": 1},
    {"question_type": "reading_short", "difficulty": null, "quantity": 2}
  ]
}
```

- Bắt buộc `exam_format`, `selection_mode`, `topic_id`, `jlpt_level`. `topic_id: null` không lọc chủ đề; ID nếu có phải tồn tại.
- Không đặt trần số câu cố định để đáp ứng kích thước frame. Nội dung câu hỏi và đáp án được phân trang riêng; server vẫn phải kiểm tra đủ kho, tổ hợp nguyên nhóm và giới hạn biểu diễn số nguyên chính xác khi tính tổng.
- `total`: đủ năm key `1`–`5` trong `difficulty_quotas`, mỗi giá trị nguyên không âm, tổng lớn hơn 0. Mỗi giá trị và tổng phải không vượt `9007199254740991`; ngoài phạm vi trả `INVALID_PAYLOAD`. Không gửi `type_quotas`.
- `by_type`: chỉ dùng với `custom`, bắt buộc cấp N và `type_quotas` không rỗng. Không gửi `difficulty_quotas`. Mỗi cặp `(question_type, difficulty)` xuất hiện tối đa một lần; `difficulty` là 1–5 hoặc `null`; `quantity` là số nguyên dương. Mỗi số lượng, tổng số đơn vị và tổng câu thực tế phải biểu diễn chính xác trong khoảng `1..9007199254740991`; kiểm tra phép cộng trước khi ghi DB.
- `custom`: bắt buộc `duration_seconds > 0`; `jlpt_level` có thể `null` ở chế độ `total`.
- `jlpt`: chỉ dùng `total`, bắt buộc cấp N; bỏ `duration_seconds`, server lấy thời lượng và các phần từ `jlpt_test_sections`. Trong response cấu hình đã chuẩn hóa, server bổ sung `duration_seconds` đã tính.
- Đơn vị `question` đếm câu độc lập, dùng độ khó câu; `group` đếm nguyên bài, dùng độ khó nhóm. Không cắt nhóm đọc/nghe để khớp số lượng.
- Chỉ tiêu mức cụ thể được dành trước; `difficulty: null` dùng kho còn lại, kể cả nhóm chưa gắn mức. Một nhóm xuất hiện tối đa một lần trong đề.
- Server kiểm tra khả năng ghép khi tạo và kiểm tra lại khi bắt đầu. Đủ từng mức chưa chắc có tổ hợp nguyên nhóm phù hợp; không ghép được thì trả `INSUFFICIENT_QUESTIONS`, rollback toàn bộ thao tác.

### 5.3. Trạng thái bài thi `ExamState`

`ExamState` gồm `exam_id`, `mode`, `status`, `config` (đã chuẩn hóa), `question_count`, `created_at`, `started_at`, `deadline_at`, `closed_at`, `sections`, `current_section_position`, `attempt`, `result`.

- `sections`: mảng `{position, section_code, duration_seconds, start_offset_seconds}`; trả từ khi đề bắt đầu, trước đó là `[]`.
- `current_section_position`: phần đang mở hoặc `null` khi chưa bắt đầu/đã hết thời gian/đã đóng.
- `attempt`: `{joined_at, submitted_at, submit_reason, answer_count, answers_revision}` của người đăng nhập. `answer_count` là số câu đang có lựa chọn đã lưu; `answers_revision` là phiên bản của tập lựa chọn. `ExamState` không chứa mảng `answers`; tải qua `GET_EXAM_ANSWERS`, kể cả phần đã qua.
- `result`: `Result` của chính người dùng nếu đã nộp, nếu chưa là `null`.
- Không chứa nội dung câu, đáp án đúng hoặc transcript. Lấy nội dung phần hiện tại qua `GET_EXAM_SECTION`.

`GET_EXAM` chỉ trả metadata, tổng số câu/đáp án và kết quả; kích thước không tăng theo số câu hoặc số lựa chọn đã lưu. Đáp án, nội dung và media đi qua các lệnh riêng, không nhúng lại vào response `START_ROOM`/`START_PRACTICE`.

Server vẫn phải đo số byte UTF-8 của **toàn bộ envelope đã serialize** trước khi xếp gửi. Nếu response vượt 1048576 byte thì trả lỗi `PAYLOAD_TOO_LARGE` bằng một frame lỗi nhỏ, không gửi frame quá cỡ hoặc response thành công thiếu dữ liệu. Quy tắc này áp dụng cả dữ liệu cũ/nhập offline; không tự xóa đáp án hoặc sửa đề lịch sử. Với thao tác tạo/bắt đầu đề, kiểm tra kích thước response trước commit để có thể rollback nếu quá cỡ.

### 5.4. Nội dung phần thi

`GET_EXAM_SECTION` trả metadata `section` như trên và `groups` theo thứ tự snapshot. Mỗi nhóm có:

| Trường | Ý nghĩa |
| --- | --- |
| `group_position` | Vị trí nhóm trong phần |
| `instructions` | Object tài liệu JSON có mảng `blocks` |
| `stimuli` | Mảng `{position, label, content}`; `content` là tài liệu JSON |
| `questions` | Mảng câu theo thứ tự trong nhóm |
| `assets` | Mảng `{id, kind, media_type, sha256, byte_size}` |

Mỗi câu gồm `position` (toàn đề), `position_in_group`, `jlpt_level`, `question_type`, `prompt` (tài liệu JSON), `target_ref_id`, `options`. Mỗi lựa chọn gồm `position`, `presentation`, `content`; `presentation` là `content` hoặc `number_only`, loại chỉ hiện số có `content: null`.

Node nội dung giữ cấu trúc snapshot: `paragraph`/`table`/`table_row`/`table_cell` có `children`; `text` có `text`; `marked_text` có `id`, `text`; `ruby` có `base`, `reading`; `blank`/`star` có `id`; `image`/`audio` có `asset_version_id`; `line_break` xuống dòng. Giữ thuộc tính trình bày và thứ tự mảng. Ví dụ:

```json
{
  "blocks": [
    {
      "type": "paragraph",
      "children": [
        {"type": "ruby", "base": "日本語", "reading": "にほんご"},
        {"type": "text", "text": "を勉強します。"}
      ]
    }
  ]
}
```

Không gửi `correct_option_position`, `transcript`, `storage_key` trong payload làm bài. Server dựng object bằng danh sách trường được phép, không gửi nguyên `exam_groups.payload_json`.

### 5.5. Định nghĩa kiểu response

Các alias số bên dưới vẫn là `number` trong TypeScript nhưng phải được kiểm tra là số nguyên trong miền đã nêu ở runtime, cả khi đọc JSON bằng C. Không ép chuỗi/boolean thành số. Tên `QuestionTypeCode` chỉ nhận các mã trong danh mục schema, không phải chuỗi tùy ý.

```typescript
// Tất cả số nguyên không vượt Number.MAX_SAFE_INTEGER = 9007199254740991.
type NonNegativeInt = number // Số nguyên >= 0.
type PositiveInt = number // Số nguyên >= 1.
type Timestamp = NonNegativeInt // Unix UTC theo giây.
type Difficulty = 1 | 2 | 3 | 4 | 5
type JlptLevel = 'N1' | 'N2' | 'N3' | 'N4' | 'N5'
type ExamMode = 'room' | 'practice'
type ExamStatus = 'waiting' | 'running' | 'finished'
type SubmitReason = 'manual' | 'timeout' | 'room_closed'
type UserRole = 'user' | 'admin'
type Category = 'vocabulary' | 'grammar' | 'reading' | 'listening'
type SectionCode = 'custom' | 'knowledge_reading' | 'vocabulary'
  | 'grammar_reading' | 'listening'
type QuestionTypeCode = 'kanji_reading' | 'orthography' | 'word_formation'
  | 'contextual_expression' | 'paraphrase' | 'usage' | 'grammar_form'
  | 'sentence_composition' | 'text_grammar' | 'reading_short' | 'reading_medium'
  | 'reading_long' | 'reading_integrated' | 'reading_thematic'
  | 'reading_information' | 'listening_task' | 'listening_points'
  | 'listening_outline' | 'listening_utterance' | 'listening_quick'
  | 'listening_integrated'

interface User {
  id: PositiveInt
  username: string
  display_name: string
  role: UserRole
}
interface SessionInfo { expires_at: Timestamp }
interface SessionCredentials extends SessionInfo { resume_token: string }
interface Topic { id: PositiveInt; name: string }
interface AvailableQuestionType {
  question_type: QuestionTypeCode
  category: Category
  selection_unit: 'question' | 'group'
  available_count: PositiveInt
  level_1_count: NonNegativeInt
  level_2_count: NonNegativeInt
  level_3_count: NonNegativeInt
  level_4_count: NonNegativeInt
  level_5_count: NonNegativeInt
  unrated_count: NonNegativeInt
}
interface Page<T> {
  items: T[]
  limit: PositiveInt // 1..100; giá trị limit đã chấp nhận trong request.
  offset: NonNegativeInt
  has_more: boolean
}
interface RoomSummary {
  exam_id: PositiveInt
  room_code: string // Không null vì đây luôn là phòng, không phải practice.
  owner_id: PositiveInt
  owner_name: string
  status: ExamStatus
  member_count: PositiveInt // Bao gồm chủ phòng.
  question_count: PositiveInt | null
  duration_seconds: PositiveInt
  deadline_at: Timestamp | null
  exam_format: 'custom' | 'jlpt'
  jlpt_level: JlptLevel | null
  selection_mode: 'total' | 'by_type'
}
interface Member {
  user_id: PositiveInt
  display_name: string
  is_owner: boolean
  joined_at: Timestamp
  submitted_at: Timestamp | null
}
interface Result {
  exam_id: PositiveInt
  user_id: PositiveInt
  mode: ExamMode
  room_code: string | null // Null khi mode = practice.
  started_at: Timestamp
  submitted_at: Timestamp
  submit_reason: SubmitReason
  correct_count: NonNegativeInt
  question_count: PositiveInt
}
interface RoomResult extends Result {
  mode: 'room'
  room_code: string
  display_name: string
}

interface DifficultyQuotas {
  '1': NonNegativeInt
  '2': NonNegativeInt
  '3': NonNegativeInt
  '4': NonNegativeInt
  '5': NonNegativeInt
}
interface TypeQuota {
  question_type: QuestionTypeCode
  difficulty: Difficulty | null
  quantity: PositiveInt
}
// Cấu hình trong RESPONSE đã chuẩn hóa, khác request JLPT bỏ duration_seconds.
interface ConfigBase { topic_id: PositiveInt | null; duration_seconds: PositiveInt }
type ExamConfig = ConfigBase & (
  | { exam_format: 'custom'; selection_mode: 'total'; jlpt_level: JlptLevel | null;
      difficulty_quotas: DifficultyQuotas }
  | { exam_format: 'jlpt'; selection_mode: 'total'; jlpt_level: JlptLevel;
      difficulty_quotas: DifficultyQuotas }
  | { exam_format: 'custom'; selection_mode: 'by_type'; jlpt_level: JlptLevel;
      type_quotas: TypeQuota[] }
)
interface Section {
  position: PositiveInt
  section_code: SectionCode
  duration_seconds: PositiveInt
  start_offset_seconds: NonNegativeInt
}
interface AttemptState {
  joined_at: Timestamp
  submitted_at: Timestamp | null
  submit_reason: SubmitReason | null
  answer_count: NonNegativeInt
  answers_revision: NonNegativeInt
}
interface ExamState {
  exam_id: PositiveInt
  mode: ExamMode
  status: ExamStatus // Trạng thái toàn đề, không phải trạng thái nộp cá nhân.
  config: ExamConfig
  question_count: PositiveInt | null
  created_at: Timestamp
  started_at: Timestamp | null
  deadline_at: Timestamp | null
  closed_at: Timestamp | null
  sections: Section[]
  current_section_position: PositiveInt | null
  attempt: AttemptState // Luôn có: chỉ người có bài làm được GET_EXAM.
  result: Result | null
}
interface MyExamSummary {
  exam_id: PositiveInt
  mode: ExamMode
  room_code: string | null
  status: ExamStatus
  started_at: Timestamp | null
  deadline_at: Timestamp | null
  submitted_at: Timestamp | null
}
interface SavedAnswer {
  position: PositiveInt
  selected_option_position: PositiveInt
}
interface AnswerPage {
  exam_id: PositiveInt
  answers_revision: NonNegativeInt
  answer_count: NonNegativeInt
  items: SavedAnswer[]
  next_after_position: PositiveInt | null
}

interface ContentDocument { blocks: ContentNode[] }
type ContentNode =
  | { type: 'paragraph' | 'table' | 'table_row' | 'table_cell'; children: ContentNode[] }
  | { type: 'text'; text: string }
  | { type: 'marked_text'; id: string; text: string; label?: string; underline?: boolean }
  | { type: 'ruby'; base: string; reading: string }
  | { type: 'blank' | 'star'; id: string; label?: string }
  | { type: 'line_break' }
  | { type: 'image'; asset_version_id: string; alt?: string }
  | { type: 'audio'; asset_version_id: string }
type QuestionOption =
  | { position: PositiveInt; presentation: 'content'; content: ContentDocument }
  | { position: PositiveInt; presentation: 'number_only'; content: null }
interface ExamQuestion {
  position: PositiveInt
  position_in_group: PositiveInt
  jlpt_level: JlptLevel | null
  question_type: QuestionTypeCode | null
  prompt: ContentDocument
  target_ref_id: string | null
  options: QuestionOption[]
}
interface Stimulus {
  position: PositiveInt
  label: string | null
  content: ContentDocument
}
interface AssetMetadata {
  id: string
  kind: 'image' | 'audio'
  media_type: string
  sha256: string // Đúng 64 ký tự hex chữ thường.
  byte_size: PositiveInt
}
interface ExamGroup {
  group_position: PositiveInt
  instructions: ContentDocument
  stimuli: Stimulus[]
  questions: ExamQuestion[]
  assets: AssetMetadata[]
}
interface SectionPage {
  exam_id: PositiveInt
  section: Section
  groups: ExamGroup[]
  next_after_group_position: PositiveInt | null
}
interface AssetChunk {
  exam_id: PositiveInt
  asset_id: string
  offset: NonNegativeInt
  byte_size: PositiveInt
  data_base64: string // Có thể rỗng ở EOF.
  eof: boolean
}
type EmptyPayload = Record<string, unknown> // Object không có trường bắt buộc; bỏ qua trường mở rộng chưa biết.

// Các kiểu dưới đây là payload, chưa bao gồm envelope response.
interface ResponsePayloads {
  HELLO: { protocol_version: 1; max_frame_bytes: 1048576;
    heartbeat_interval_seconds: 20; idle_timeout_seconds: 60 }
  PING: EmptyPayload
  REGISTER: { user: User }
  LOGIN: { user: User; session: SessionCredentials }
  RESUME_SESSION: { user: User; session: SessionInfo }
  LOGOUT: EmptyPayload
  GET_PROFILE: { user: User }
  UPDATE_PROFILE: { user: User }
  LIST_TOPICS: Page<Topic>
  LIST_QUESTION_TYPES: Page<AvailableQuestionType>
  CREATE_ROOM: { room: RoomSummary; config: ExamConfig }
  LIST_ROOMS: Page<RoomSummary>
  JOIN_ROOM: { room: RoomSummary }
  GET_ROOM: { room: RoomSummary; config: ExamConfig }
  LIST_ROOM_MEMBERS: Page<Member>
  LEAVE_ROOM: { exam_id: PositiveInt }
  START_ROOM: { exam: ExamState }
  CLOSE_ROOM: { exam_id: PositiveInt; closed_at: Timestamp }
  GET_ROOM_RESULTS: Page<RoomResult> & { exam_id: PositiveInt; question_count: PositiveInt }
  START_PRACTICE: { exam: ExamState }
  LIST_MY_EXAMS: Page<MyExamSummary>
  GET_EXAM: { exam: ExamState }
  GET_EXAM_ANSWERS: AnswerPage
  GET_EXAM_SECTION: SectionPage
  GET_ASSET: AssetChunk
  UPDATE_ANSWER: SavedAnswer & { exam_id: PositiveInt; answers_revision: NonNegativeInt }
  CLEAR_ANSWER: { exam_id: PositiveInt; position: PositiveInt;
    selected_option_position: null; answers_revision: NonNegativeInt }
  SUBMIT_EXAM: { result: Result }
  GET_HISTORY: Page<Result>
  BANK_LIST_TOPICS: Page<Topic>
  BANK_GET_TYPE_CATALOG: { items: BankType[] }
  BANK_LIST_GROUPS: Page<BankGroupSummary>
  BANK_GET_GROUP: { group: BankGroupDetail }
  BANK_CREATE_GROUP: BankWriteResult
  BANK_UPDATE_GROUP: BankWriteResult
  BANK_SET_GROUP_ACTIVE: { group: BankGroupSummary }
  BANK_LIST_ASSETS: Page<AssetMetadata>
  BANK_GET_ASSET_CHUNK: BankAssetChunk
  BANK_UPLOAD_BEGIN: BankUploadState
  BANK_UPLOAD_CHUNK: BankUploadState
  BANK_UPLOAD_FINISH: { asset: AssetMetadata }
  BANK_UPLOAD_ABORT: EmptyPayload
}

// Response thành công giữ action và kiểu payload tương ứng với nhau.
type SuccessResponse = {
  [A in keyof ResponsePayloads]: {
    version: 1
    type: 'response'
    request_id: string
    action: A
    ok: true
    server_time: Timestamp
    payload: ResponsePayloads[A]
  }
}[keyof ResponsePayloads]
type JsonValue = null | boolean | number | string | JsonValue[]
  | { [key: string]: JsonValue }
interface ErrorResponse {
  version: 1
  type: 'response'
  request_id: string
  action: string // Giữ cả tên lệnh chưa biết khi trả UNKNOWN_ACTION.
  ok: false
  server_time: Timestamp
  error: {
    code: string // Chỉ dùng các mã được liệt kê ở mục 9.
    message: string
    details: { [key: string]: JsonValue }
  }
}
type ResponseMessage = SuccessResponse | ErrorResponse

interface EventPayloads {
  ROOM_LIST_UPDATED: EmptyPayload
  ROOM_UPDATED: { exam_id: PositiveInt }
  EXAM_STARTED: { exam_id: PositiveInt; started_at: Timestamp; deadline_at: Timestamp }
  SECTION_CHANGED: { exam_id: PositiveInt; section_position: PositiveInt;
    section_started_at: Timestamp; section_deadline_at: Timestamp }
  ATTEMPT_UPDATED: { exam_id: PositiveInt; answers_revision: NonNegativeInt }
  ATTEMPT_SUBMITTED: { result: Result }
  EXAM_CLOSED: { exam_id: PositiveInt; closed_at: Timestamp;
    reason: 'timeout' | 'room_closed' | 'practice_submitted' }
  SESSION_ENDED: { reason: 'expired' | 'revoked' | 'replaced' }
}
type EventMessage = {
  [E in keyof EventPayloads]: {
    version: 1
    type: 'event'
    event: E
    server_time: Timestamp
    payload: EventPayloads[E]
  }
}[keyof EventPayloads]
```

Mỗi nhánh response chỉ có trường của nhánh đó: thành công không có `error`, thất bại không có `payload`. Tương tự, `ExamConfig` chỉ có trường của biến thể đã chọn; không thêm `type_quotas: null` ở `total` hoặc `difficulty_quotas: null` ở `by_type`. `ErrorResponse.error.details` luôn là object; cấu trúc chi tiết đặc thù theo mã lỗi ở các mục liên quan.

`ContentNode` mô tả trường lõi được hỗ trợ; các thuộc tính trình bày bổ sung trong snapshot có thể được giữ và bên nhận bỏ qua nếu chưa hỗ trợ theo mục 1. Không dùng cơ chế mở rộng này để thêm đáp án đúng, transcript hoặc đường dẫn nội bộ vào response.

Các điều kiện liên trường bắt buộc:

- `question_count` chỉ `null` khi đề/phòng `by_type` đang `waiting`. Ở `total`, giá trị bằng tổng năm chỉ tiêu; khi đã bắt đầu, bằng tổng câu thực tế của snapshot.
- `ExamState.status = waiting`: `started_at`, `deadline_at`, `closed_at`, `current_section_position`, `result` đều `null`; `sections = []`, chưa có đáp án. `status = running`: `started_at`/`deadline_at` không null, `closed_at = null`. `status = finished`: cả ba mốc bắt đầu/hạn/đóng không null, `current_section_position = null`.
- `current_section_position` là phần đang mở của toàn đề, kể cả khi người dùng đã nộp sớm. Có phần hiện tại không cấp quyền sửa bài đã nộp; phải kiểm tra thêm `attempt.submitted_at`. Trước khi trả trạng thái, server xử lý đề quá hạn như mục 6.
- `attempt.submitted_at` và `attempt.submit_reason` cùng null hoặc cùng có giá trị; `result` null đúng khi chưa nộp. Nộp sớm trong phòng: `status` vẫn `running`, nhưng `attempt.submitted_at` và `result` đã có giá trị.
- `result.exam_id`, `result.user_id`, thời điểm/lý do nộp và tổng số câu phải khớp bài của phiên hiện tại. `0 <= correct_count <= question_count`; `0 <= answer_count <= question_count` khi tổng câu đã có. `Result` độc lập luôn có đủ thời điểm bắt đầu/nộp, không dùng null cho kết quả chưa sẵn sàng.
- `mode = practice` thì `room_code = null` ở `Result`/`MyExamSummary`; `mode = room` thì là chuỗi. `RoomSummary` chỉ dùng cho phòng nên mã phòng luôn là chuỗi. `is_owner` là boolean, không gửi 0/1.
- `jlpt_level` và `question_type` trong câu cùng null hoặc cùng có giá trị. `target_ref_id` và `Stimulus.label` có thể null, các object nội dung và mảng luôn có mặt.
- `AvailableQuestionType.available_count` bằng tổng năm mức cộng `unrated_count`; danh mục chỉ trả dạng có kho nên không có mục số lượng 0. `Page.items` có thể rỗng, tối đa `limit` phần tử; `has_more` phản ánh có dòng tiếp theo, không suy ra chỉ từ việc trang hiện tại đầy.
- `AnswerPage.items` tối đa limit đã chấp nhận; cursor và phiên bản theo mục 7.3. `SectionPage.groups` tối đa limit nhóm đã chấp nhận. Con trỏ `null` là hết trang, không dùng 0 hoặc bỏ key.
- `AssetChunk.eof` đúng khi `offset + số byte sau giải mã data_base64 = byte_size`. Số byte trả không vượt `length` đã chấp nhận; ở EOF tại offset bằng kích thước file gửi chuỗi rỗng.

### 5.6. Ví dụ response GET_EXAM theo trạng thái

Các ví dụ dùng cùng phòng tùy chỉnh hai câu, một phần thi 900 giây. Đây là response đầy đủ; `request_id` khác nhau theo từng lần gọi. Đáp án chi tiết luôn tải riêng qua `GET_EXAM_ANSWERS`.

**Phòng đang chờ:**

```json
{
  "version": 1, "type": "response", "request_id": "exam-1", "action": "GET_EXAM",
  "ok": true, "server_time": 1795900000,
  "payload": {
    "exam": {
      "exam_id": 12, "mode": "room", "status": "waiting",
      "config": {
        "exam_format": "custom", "selection_mode": "total", "topic_id": null,
        "jlpt_level": null, "duration_seconds": 900,
        "difficulty_quotas": {"1": 2, "2": 0, "3": 0, "4": 0, "5": 0}
      },
      "question_count": 2, "created_at": 1795900000,
      "started_at": null, "deadline_at": null, "closed_at": null,
      "sections": [], "current_section_position": null,
      "attempt": {
        "joined_at": 1795900000, "submitted_at": null, "submit_reason": null,
        "answer_count": 0, "answers_revision": 0
      },
      "result": null
    }
  }
}
```

**Đang làm bài:**

```json
{
  "version": 1, "type": "response", "request_id": "exam-2", "action": "GET_EXAM",
  "ok": true, "server_time": 1795900120,
  "payload": {
    "exam": {
      "exam_id": 12, "mode": "room", "status": "running",
      "config": {
        "exam_format": "custom", "selection_mode": "total", "topic_id": null,
        "jlpt_level": null, "duration_seconds": 900,
        "difficulty_quotas": {"1": 2, "2": 0, "3": 0, "4": 0, "5": 0}
      },
      "question_count": 2, "created_at": 1795900000,
      "started_at": 1795900100, "deadline_at": 1795901000, "closed_at": null,
      "sections": [
        {"position": 1, "section_code": "custom", "duration_seconds": 900, "start_offset_seconds": 0}
      ],
      "current_section_position": 1,
      "attempt": {
        "joined_at": 1795900000, "submitted_at": null, "submit_reason": null,
        "answer_count": 1, "answers_revision": 1
      },
      "result": null
    }
  }
}
```

**Đã nộp sớm, phòng vẫn đang chạy:**

```json
{
  "version": 1, "type": "response", "request_id": "exam-3", "action": "GET_EXAM",
  "ok": true, "server_time": 1795900200,
  "payload": {
    "exam": {
      "exam_id": 12, "mode": "room", "status": "running",
      "config": {
        "exam_format": "custom", "selection_mode": "total", "topic_id": null,
        "jlpt_level": null, "duration_seconds": 900,
        "difficulty_quotas": {"1": 2, "2": 0, "3": 0, "4": 0, "5": 0}
      },
      "question_count": 2, "created_at": 1795900000,
      "started_at": 1795900100, "deadline_at": 1795901000, "closed_at": null,
      "sections": [
        {"position": 1, "section_code": "custom", "duration_seconds": 900, "start_offset_seconds": 0}
      ],
      "current_section_position": 1,
      "attempt": {
        "joined_at": 1795900000, "submitted_at": 1795900200, "submit_reason": "manual",
        "answer_count": 1, "answers_revision": 1
      },
      "result": {
        "exam_id": 12, "user_id": 3, "mode": "room", "room_code": "AB23CD",
        "started_at": 1795900100, "submitted_at": 1795900200, "submit_reason": "manual",
        "correct_count": 1, "question_count": 2
      }
    }
  }
}
```

Khi phòng kết thúc, response vẫn đủ các key trên; đổi `status` thành `finished`, đặt `closed_at` theo DB và `current_section_position: null`. Kết quả người đã nộp sớm không bị đổi lý do/thời điểm nộp thành timeout hoặc room_closed.

## 6. Thời gian, nộp bài và phục hồi

- Server quyết định thời gian. Mỗi phần mở trong khoảng `[started_at + start_offset_seconds, started_at + start_offset_seconds + duration_seconds)`. Đúng mốc kết thúc thì phần cũ đã đóng.
- Không chuyển phần sớm hoặc quay lại sửa phần đã qua. Không gửi nội dung và media phần tương lai; metadata thời lượng các phần được phép hiển thị trước.
- Trước mỗi lệnh liên quan bài thi, server hoàn tất đề đã quá hạn. Vòng I/O cũng quét hạn ít nhất mỗi giây, không phụ thuộc client gửi request; quét khi khởi động trước khi phục vụ client.
- Hoàn tất do hết hạn dùng `closed_at` là lúc server xử lý; trigger đặt `submitted_at = deadline_at`, lý do `timeout` cho bài chưa nộp. Đóng phòng sớm dùng `room_closed`. Không sửa bài đã nộp trước đó.
- Luyện tập: `SUBMIT_EXAM` hoàn tất bài và đóng đề trong cùng transaction. Thi phòng: nộp chỉ hoàn tất bài cá nhân; phòng kết thúc khi chủ phòng đóng hoặc hết giờ.
- Hoàn tất tự động và nộp thủ công dùng chung nghiệp vụ. Request tại/sau hạn: hoàn tất trước, từ chối sửa bằng `EXAM_EXPIRED`.
- Xét thời gian server kiểm tra và ghi trong transaction, không lấy thời gian client gửi. Request đến trước hạn nhưng chưa được xử lý không được bảo đảm nhận đáp án.
- `SUBMIT_EXAM` lặp trả kết quả cũ, không nộp lần hai. `UPDATE_ANSWER` cùng giá trị vẫn thành công nếu bài/phần còn mở.
- Mất kết nối không dừng đồng hồ hoặc tự nộp. Đáp án đã xác nhận được giữ. Người đã có `attempts` phục hồi qua `GET_EXAM`, không `JOIN_ROOM` lại sau khi thi bắt đầu.

## 7. Danh sách lệnh

Trường có `?` là được bỏ qua. Các bảng chỉ mô tả `payload`; envelope theo mục 3. Mọi lệnh ngoài `HELLO`, `PING`, `REGISTER`, `LOGIN`, `RESUME_SESSION` đều cần phiên đã xác thực và còn hiệu lực.

### 7.1. Kết nối và tài khoản

| Lệnh | Request payload | Response payload | Điều kiện |
| --- | --- | --- | --- |
| `HELLO` | `{client_name, client_version}`: chuỗi không rỗng, tối đa 64 byte mỗi trường | `{protocol_version: 1, max_frame_bytes: 1048576, heartbeat_interval_seconds: 20, idle_timeout_seconds: 60}` | Lệnh đầu tiên, chỉ một lần/kết nối |
| `PING` | `{}` | `{}` | Đã `HELLO` |
| `REGISTER` | `{username, display_name, password}` | `{user: User}` | Chưa đăng nhập; không tự đăng nhập sau đăng ký |
| `LOGIN` | `{username, password}` | `{user: User, session: SessionCredentials}` | Chưa đăng nhập; tạo và lưu phiên trước khi trả thành công |
| `RESUME_SESSION` | `{resume_token}` | `{user: User, session: SessionInfo}` | Chưa đăng nhập, đã `HELLO`; token hợp lệ, chưa hết hạn/thu hồi |
| `LOGOUT` | `{}` | `{}` | Thu hồi phiên hiện tại trong DB và gỡ khỏi kết nối; không thu hồi các phiên độc lập khác |
| `GET_PROFILE` | `{}` | `{user: User}` | Tài khoản hiện tại |
| `UPDATE_PROFILE` | `{display_name}` | `{user: User}` | Chỉ đổi tên hiển thị của chính mình |

Username dài 3–32 ký tự ASCII, chỉ chữ, số, `_`, `-`; server chuẩn hóa chữ thường khi lưu/tìm. `display_name` sau trim dài 1–200 byte UTF-8. `REGISTER` yêu cầu mật khẩu có ít nhất 9 ký tự Unicode (đếm code point), ít nhất một số ASCII `0–9` và một ký tự đặc biệt ASCII (các khoảng U+0021–002F, U+003A–0040, U+005B–0060, U+007B–007E, ví dụ `!`, `@`, `#`, `_`). Khoảng trắng và chữ Unicode không tính là ký tự đặc biệt. Giới hạn tối đa vẫn là 128 byte UTF-8; cấm NUL hoặc Unicode không hợp lệ. Chính sách mới được kiểm tra tại UI, Main/IPC và server (cả protocol lẫn service); vi phạm trả `INVALID_PAYLOAD`, không tạo tài khoản/phiên. `LOGIN` giữ miền 8–128 byte UTF-8 để tương thích tài khoản cũ, không yêu cầu độ mạnh mới. Mật khẩu không trim, không trả lại/ghi log. Server giữ nguyên cách băm kèm salt trước khi lưu. Sai username và sai mật khẩu cùng trả `INVALID_CREDENTIALS`. V1 chưa có lệnh đổi username hoặc mật khẩu; thay đổi này không đổi schema hay cấu trúc envelope/payload.

Ví dụ payload thành công của `LOGIN` (token minh họa, không dùng làm token thực):

```json
{
  "user": {"id": 3, "username": "learner", "display_name": "Người học", "role": "user"},
  "session": {
    "resume_token": "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
    "expires_at": 1795986400
  }
}
```

Request khôi phục trên kết nối mới, sau `HELLO`:

```json
{
  "version": 1,
  "type": "request",
  "request_id": "resume-1",
  "action": "RESUME_SESSION",
  "payload": {
    "resume_token": "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
  }
}
```

Response thành công giữ nguyên hạn dùng ban đầu, không phát hành token mới:

```json
{
  "version": 1,
  "type": "response",
  "request_id": "resume-1",
  "action": "RESUME_SESSION",
  "ok": true,
  "server_time": 1795900100,
  "payload": {
    "user": {"id": 3, "username": "learner", "display_name": "Người học", "role": "user"},
    "session": {"expires_at": 1795986400}
  }
}
```

### 7.2. Danh mục và phòng thi

| Lệnh | Request payload | Response payload | Điều kiện |
| --- | --- | --- | --- |
| `LIST_TOPICS` | `{limit?, offset?}` | Trang `items: [{id, name}]` | Đã đăng nhập |
| `LIST_QUESTION_TYPES` | `{jlpt_level, topic_id, limit?, offset?}` | Trang dạng bài có kho hợp lệ, mô tả bên dưới | Cấp N bắt buộc; chủ đề là ID hoặc `null` |
| `CREATE_ROOM` | `{config: ExamConfig}` | `{room: RoomSummary, config: ExamConfig}` | Server cấp mã và tự thêm chủ phòng |
| `LIST_ROOMS` | `{status?, limit?, offset?}` | Trang `items: [RoomSummary]` | Lọc `waiting`, `running`, `finished` nếu có |
| `JOIN_ROOM` | `{room_code}` | `{room: RoomSummary}` | Phòng đang chờ; gọi lặp khi đã là thành viên trả cùng phòng |
| `GET_ROOM` | `{exam_id}` | `{room: RoomSummary, config: ExamConfig}` | Thành viên |
| `LIST_ROOM_MEMBERS` | `{exam_id, limit?, offset?}` | Trang `items: [Member]` | Thành viên |
| `LEAVE_ROOM` | `{exam_id}` | `{exam_id}` | Thành viên không phải chủ phòng, phòng đang chờ |
| `START_ROOM` | `{exam_id}` | `{exam: ExamState}` | Chủ phòng, đang chờ; ghép/chốt trong transaction |
| `CLOSE_ROOM` | `{exam_id}` | `{exam_id, closed_at}` | Chủ phòng, đã bắt đầu; gọi lặp trả thời điểm đóng cũ |
| `GET_ROOM_RESULTS` | `{exam_id, limit?, offset?}` | `{exam_id, question_count, items: [Result kèm display_name], limit, offset, has_more}` | Thành viên, phòng đã kết thúc |

Khi bắt đầu phòng, server ưu tiên ghép các bộ nhóm khác nhau cho từng thành viên từ cùng cấu hình, giữ nguyên tổng số câu và thời lượng. Đổi thứ tự nhóm không được tính là một bộ khác. Nếu không tìm được thêm bộ phù hợp trong kho, thành viên dùng lại bộ gốc và phòng vẫn bắt đầu. exam_id vẫn là ID phòng chung. Các request đọc đề, media, lưu đáp án và xem lại dùng snapshot đã chốt cho người gọi; kết nối lại không bốc đề lần nữa.

Response thành công của `START_ROOM` trả `exam.mode = room`, `exam.status = running`. Điều kiện phòng đang chờ áp dụng trước khi bắt đầu; không trả phòng `waiting` hoặc bài `practice` trong response thành công.

Một mục `LIST_QUESTION_TYPES` có `question_type`, `category`, `selection_unit`, `available_count`, `level_1_count` đến `level_5_count`, `unrated_count`. Chỉ đếm nhóm sẵn sàng, hoạt động, đúng cấp/chủ đề và đơn vị chọn như `exam_available_types`. Thông tin này để tham khảo; tạo/bắt đầu vẫn kiểm tra kho lại.

Mã phòng mới gồm 6 ký tự từ `ABCDEFGHJKLMNPQRSTUVWXYZ23456789`; server sinh ngẫu nhiên, thử lại nếu trùng. Client trim/chuyển chữ hoa, server kiểm tra lại. Vẫn chấp nhận mã demo có trong DB như `JP-102`; chuẩn 6 ký tự áp dụng cho mã sinh mới. Mã phòng không thay kiểm tra phiên/quyền.

V1 chưa có lệnh đổi cấu hình hoặc hủy phòng đang chờ. Chủ phòng không được rời phòng; disconnect không xóa tư cách chủ phòng. Thành viên đã rời gọi lại `LEAVE_ROOM` nhận `FORBIDDEN`.

### 7.3. Làm bài và luyện tập

| Lệnh | Request payload | Response payload | Điều kiện |
| --- | --- | --- | --- |
| `START_PRACTICE` | `{config: ExamConfig}` | `{exam: ExamState}` | Tạo lượt, ghép và bắt đầu trong một transaction |
| `LIST_MY_EXAMS` | `{status?, limit?, offset?}` | Trang `items: [{exam_id, mode, room_code, status, started_at, deadline_at, submitted_at}]` | Chỉ lượt có `attempts` của người dùng; `status` lọc trạng thái đề |
| `GET_EXAM` | `{exam_id}` | `{exam: ExamState}` | Có bài làm của chính người dùng |
| `GET_EXAM_ANSWERS` | `{exam_id, answers_revision, after_position?, limit?}` | `{exam_id, answers_revision, answer_count, items, next_after_position}` | Chỉ lựa chọn của chính người dùng; đọc được cả trước/sau nộp và sau khi đề kết thúc |
| `GET_EXAM_SECTION` | `{exam_id, section_position, after_group_position?, limit?, review?}` | `{exam_id, section, groups, next_after_group_position}` | Bài đang làm, đúng phần hiện tại, hoặc bài của chính người dùng đã nộp và đề đã kết thúc với review=true |
| `GET_ASSET` | `{exam_id, asset_id, offset, length?, review?}` | `{exam_id, asset_id, offset, byte_size, data_base64, eof}` | Media phần hiện tại của bài đang làm hoặc media snapshot của bài đã nộp và đề đã kết thúc của chính người dùng khi review=true |
| `UPDATE_ANSWER` | `{exam_id, position, selected_option_position}` | `{exam_id, position, selected_option_position, answers_revision}` | Bài chưa nộp; câu thuộc phần đang mở; lựa chọn tồn tại |
| `CLEAR_ANSWER` | `{exam_id, position}` | `{exam_id, position, selected_option_position: null, answers_revision}` | Như sửa đáp án; chưa có lựa chọn vẫn thành công |
| `SUBMIT_EXAM` | `{exam_id}` | `{result: Result}` | Chính người làm; đề đã bắt đầu |
| `GET_HISTORY` | `{mode?, limit?, offset?}` | Trang `items: [Result]` | Chỉ bài đã nộp của người dùng; `mode`: `room` hoặc `practice` |

Response thành công của `START_PRACTICE` trả `exam.mode = practice`, `exam.status = running`. Hai lệnh bắt đầu phải kiểm tra thêm mode/status theo action bên cạnh validator `ExamState` chung; `GET_EXAM` tiếp tục trả trạng thái hiện tại của bài theo mục 5.

`GET_EXAM_ANSWERS` phân trang bằng vị trí câu, không dùng offset trên tập đáp án có thể thêm/xóa. `after_position` là số nguyên không âm, mặc định 0; `limit` là số nguyên trong `1..100`, mặc định 100. `answers_revision` bắt buộc, là số nguyên không âm lấy từ `GET_EXAM`. `items` gồm `{position, selected_option_position}`, chỉ các câu có lựa chọn đã lưu, mỗi vị trí xuất hiện một lần, xếp `position ASC` và lớn hơn cursor. Không có lựa chọn ở một vị trí không đồng nghĩa phải trả một phần tử `null`.

`next_after_position` là vị trí cuối vừa trả nếu còn đáp án, ngược lại `null`. Không có đáp án hoặc cursor qua cuối trả `items: []`, cursor `null`. `answer_count` là tổng số lựa chọn tại phiên bản đang đọc. Kiểm tra phiên bản, đếm và đọc trang trong cùng snapshot đọc SQLite; phiên bản khác request trả `ANSWERS_CHANGED` với `details: {"answers_revision": <phiên bản hiện tại>}`, không trả trang dữ liệu trộn phiên bản.

Đọc lựa chọn không yêu cầu phần thi còn mở hoặc bài chưa nộp, không khôi phục quyền sửa phần đã qua. Nếu request làm hoàn tất đề quá hạn, server chỉ phát sự kiện của lần hoàn tất đã COMMIT. `ANSWERS_CHANGED` hoặc lỗi đọc/dựng response sau đó không hủy lần hoàn tất và các sự kiện đã commit; client vẫn xử lý metadata kết thúc bài và tải lại revision khi cần.

Client lấy `GET_EXAM`, tải từng trang với cùng phiên bản và cursor server trả, lưu vào bộ đệm tạm rồi mới thay toàn bộ tập đáp án khi tải xong. Gặp `ANSWERS_CHANGED`, bỏ bộ đệm, đọc lại `GET_EXAM` và tải từ cursor 0. Trong lúc phục hồi, tạm khóa sửa đáp án trên chính màn hình đó. Kết nối khác vẫn có thể sửa; event có revision mới hơn bộ đệm thì phải đồng bộ lại, không áp bộ đệm cũ đè lựa chọn mới. Trường bị bỏ qua mới dùng mặc định; sai kiểu, `null` hoặc ngoài phạm vi trả `INVALID_PAYLOAD`.

Ví dụ payload request trang đầu với revision lấy từ `GET_EXAM`:

```json
{"exam_id": 12, "answers_revision": 7, "after_position": 0, "limit": 2}
```

Payload response khi đã lưu lựa chọn ở các câu 3, 9 và 20:

```json
{
  "exam_id": 12,
  "answers_revision": 7,
  "answer_count": 3,
  "items": [
    {"position": 3, "selected_option_position": 2},
    {"position": 9, "selected_option_position": 1}
  ],
  "next_after_position": 9
}
```

Trang kế tiếp gửi cùng revision và `after_position: 9`, nhận câu 20 và `next_after_position: null`. Nếu câu 3 bị đổi/xóa sau trang đầu, trang kế tiếp trả lỗi `ANSWERS_CHANGED` thay vì ghép dữ liệu revision 7 với revision mới.

`GET_EXAM_SECTION` phân trang theo **nguyên nhóm**: `after_group_position` là số nguyên không âm, mặc định 0; `limit` là số nguyên trong `1..10`, mặc định 5. Chỉ dùng mặc định khi trường bị bỏ qua; giá trị sai kiểu hoặc ngoài phạm vi trả `INVALID_PAYLOAD`. Lấy nhóm có vị trí lớn hơn cursor, tăng dần; có thể trả ít hơn limit để giữ frame trong 1 MiB. `next_after_group_position` là vị trí nhóm cuối vừa trả nếu còn nhóm, ngược lại `null`. Cursor hết hiệu lực khi phần đóng. Client thay thế nhóm theo `(exam_id, section_position, group_position)`, không nối trùng khi retry.

Trước khi bắt đầu, kiểm tra từng nhóm khi bọc response có vừa một frame không; nhóm đơn lẻ quá lớn trả `PAYLOAD_TOO_LARGE`, rollback bắt đầu. Không âm thầm cắt/bỏ câu. Cursor qua cuối trả `groups: []`, cursor `null`.

Khi đặt `review: true`, người dùng chỉ được đọc mọi phần từ snapshot của lượt làm cá nhân đã nộp và đề đã kết thúc. Luyện tập được xem sau khi nộp; thi phòng phải chờ phòng kết thúc, kể cả khi đã nộp sớm. Mỗi câu trả thêm `correct_option_position`. Trường `explanation` chỉ xuất hiện khi snapshot có lời giải dạng văn bản. Yêu cầu của tài khoản không có lượt làm, bài chưa nộp hoặc phòng chưa kết thúc bị từ chối. Client dùng `GET_EXAM_ANSWERS` để ghép lựa chọn đã lưu theo vị trí câu. Khi nhập dữ liệu ngân hàng, lời giải tùy chọn được lưu trong khóa `explanation` ở gốc `questions.prompt_json` để sao chép vào snapshot. Server bỏ khóa này khỏi nội dung câu gửi trong lúc làm bài.

`GET_ASSET` truyền file thành chunk JSON, không nhúng cả file vào đề. `offset` là số nguyên byte không âm, `length` là số nguyên trong `1..49152`, mặc định 49152 khi bỏ qua; `null`, 0 hoặc ngoài phạm vi trả `INVALID_PAYLOAD`. `data_base64` dùng base64 chuẩn có padding. Offset bằng kích thước file trả dữ liệu rỗng, `eof: true`; lớn hơn là `INVALID_PAYLOAD`. Client ghép byte và kiểm tra SHA-256 từ metadata; sai thì bỏ file/tải lại. Server ánh xạ ID sang file phiên bản trong snapshot, không nhận đường dẫn tùy ý. Kiểm tra quyền/phần thi ở **mỗi chunk**; phần đóng giữa lúc tải thì chunk kế tiếp bị từ chối. Để tải media khi xem lại, gửi cờ review=true trên mỗi chunk. Client cache theo ID phiên bản; server vẫn không phát trước media phần sau.

Các lệnh làm bài không có API xem lại đáp án đúng/transcript và không trả đáp án đúng, kể cả sau nộp sớm. Quản trị ngân hàng qua mạng dùng các action BANK_* riêng ở mục 7.4, có kiểm tra admin.

### 7.4. Admin quản lý ngân hàng câu hỏi

**Phụ trách:** Việt (mục 15). Khai báo C ở [question_bank.h](../server/include/question_bank.h); DTO ở [models.ts](../client/src/shared/models.ts), request/response ở [protocol.ts](../client/src/shared/protocol.ts), API Renderer ở [desktop.ts](../client/src/shared/desktop.ts) và kiểu lời gọi IPC ở [ipc.ts](../client/src/shared/ipc.ts). Dữ liệu theo DB v6.

### 7.4.1. Envelope và quyền

Dùng envelope version 1, request_id, response success/error và server_time theo mục 3. Action bên dưới dùng tiền tố `BANK_`, cần HELLO và phiên còn hiệu lực. Mỗi request kiểm tra role admin hiện tại trong DB qua `require_admin_tx`, kể cả mỗi chunk upload/preview. Chưa đăng nhập trả AUTH_REQUIRED, phiên không hợp lệ trả INVALID_SESSION, user thường trả FORBIDDEN. Không cấp quyền từ role/user_id trong payload.

Giới hạn frame 1 MiB, số nguyên an toàn JavaScript. Trường không có khác null; không ép kiểu. Danh sách dùng limit mặc định 20, 1..100, offset mặc định 0; thứ tự nhóm/chủ đề theo id giảm dần, asset theo id tăng dần. Mọi trang trả items/limit/offset/has_more. Danh mục dạng trả toàn bộ 21 dạng, xếp position tăng dần, gồm cả dạng chưa có kho.

Hai action cũ `BANK_CREATE_TOPIC` và `BANK_UPDATE_TOPIC` đã bị gỡ; request gửi các tên này trả `UNKNOWN_ACTION`, không ghi DB. Giữ `BANK_LIST_TOPICS` (admin) và `LIST_TOPICS` (người dùng) để đọc ID hiện có, không hardcode ID ở client.

### 7.4.2. API và hàm xử lý

Mỗi dòng có handler `handle_<tên hàm dịch vụ>`; riêng BANK_UPLOAD_CHUNK là `handle_bank_upload_chunk`, gọi `bank_upload_write_chunk`. Các handler đều do Việt viết; Quân tích hợp route ở T09.2.7 khi có handler thực tế. Tên action thuộc danh sách chung trong protocol.h; chữ ký handler vẫn đặt trong question_bank.h. Request/response admin dùng chung RequestMessage/ResponseMessage, không có envelope admin riêng. T09.2.7 đã nối các API cố định trong `BankDesktopAPI` vào `DesktopAPI`/Main/Preload; `PlannedBankDesktopAPI` chỉ giữ alias tương thích kiểu cũ. Upload/preview được Main điều phối; `cancelBankUpload` và `onBankUploadProgress` là IPC cục bộ, không thêm action/event trên giao thức TCP. Renderer không nhận token, upload_id hoặc đường dẫn lưu tệp.

| Action | Request payload | Response payload | Hàm dịch vụ C / API client |
| --- | --- | --- | --- |
| BANK_LIST_TOPICS | `{limit?, offset?}` | `Page<Topic>` | `bank_list_topics` / `listBankTopics` |
| BANK_GET_TYPE_CATALOG | `{}` | `{items: BankType[]}` | `bank_get_type_catalog` / `getBankTypeCatalog` |
| BANK_LIST_GROUPS | `BankFilter` | `Page<BankGroupSummary>` | `bank_list_groups` / `listBankGroups` |
| BANK_GET_GROUP | `{group_id}` | `{group: BankGroupDetail}` | `bank_get_group` / `getBankGroup` |
| BANK_CREATE_GROUP | `{group: BankGroupInput}` | `BankWriteResult` | `bank_create_group` / `createBankGroup` |
| BANK_UPDATE_GROUP | `{group_id, group: BankGroupInput}` | `BankWriteResult` | `bank_update_group` / `updateBankGroup` |
| BANK_SET_GROUP_ACTIVE | `{group_id, is_active}` | `{group: BankGroupSummary}` | `bank_set_group_active` / `setBankGroupActive` |
| BANK_LIST_ASSETS | `{limit?, offset?}` | `Page<AssetMetadata>` | `bank_list_assets` / `listBankAssets` |
| BANK_GET_ASSET_CHUNK | `{asset_id, offset, length?}` | `BankAssetChunk` | `bank_get_asset_chunk` / Main gọi cho `previewBankAsset` |
| BANK_UPLOAD_BEGIN | `{kind, media_type, byte_size}` | `BankUploadState` | `bank_upload_begin` / Main gọi cho `uploadBankAsset` |
| BANK_UPLOAD_CHUNK | `{upload_id, offset, data_base64}` | `BankUploadState` | `bank_upload_write_chunk` / Main gọi cho `uploadBankAsset` |
| BANK_UPLOAD_FINISH | `{upload_id}` | `{asset: AssetMetadata}` | `bank_upload_finish` / Main gọi cho `uploadBankAsset` |
| BANK_UPLOAD_ABORT | `{upload_id}` | `{}` | `bank_upload_abort` / Main hủy upload |

### 7.4.3. DTO nhóm và ánh xạ DB

- `BankGroupInput`: instructions là ContentDocument; transcript là string hoặc null; difficulty nhóm là 1..5 hoặc null; is_active là boolean; stimuli là mảng Stimulus; questions là mảng BankQuestionInput. Không nhận ID nhóm/câu mới hoặc storage_key từ client.
- `BankQuestionInput`: position, topic_id, difficulty 1..5, prompt, target_ref_id nullable, correct_option_position, is_active và options. jlpt_level/question_type cùng null hoặc cùng có giá trị thuộc danh mục DB. Options theo QuestionOption trong protocol: content có document, number_only có content=null. Mỗi câu gắn chủ đề riêng, nhóm có thể chứa nhiều chủ đề.
- `BankGroupDetail` thêm id, is_referenced, eligible_now, jlpt_options_valid nullable, assets metadata; mỗi câu thêm id. Ngữ liệu/câu/lựa chọn xếp position tăng dần. Được trả đáp án đúng/transcript vì API kiểm tra admin; không tái sử dụng DTO này cho API bài thi công khai.
- `BankGroupSummary`: id, question_count, difficulty nhóm nullable, question_difficulty, is_active, is_referenced, eligible_now, jlpt_options_valid nullable. question_difficulty là độ khó 1..5 của câu duy nhất khi question_count=1, null khi nhóm rỗng hoặc nhiều câu (kể cả khi bộ lọc cấp câu chỉ khớp một câu). Trường này độc lập với difficulty nhóm; nhóm JLPT một câu vẫn là nhóm theo catalog. Server mới luôn trả question_difficulty trong BANK_LIST_GROUPS/BANK_SET_GROUP_ACTIVE; client chấp nhận omit để tương thích server cũ nhưng không lấy difficulty nhóm thay thế. question_count được đếm, không có cột tương ứng ở bảng nhóm. eligible_now là có dòng bank_ready_groups; không có dòng thì jlpt_options_valid=null. Có dòng với jlpt_options_valid=false vẫn có thể dùng cho custom.
- `BankFilter`: limit/offset; tùy chọn is_active, topic_id, jlpt_level, question_type, question_difficulty, group_difficulty. Omit bộ lọc nghĩa là không lọc; null ở cấp/dạng là lọc câu custom; null ở group_difficulty là lọc nhóm chưa gắn mức. Các điều kiện ở cấp câu dùng cùng một EXISTS để cùng một câu thỏa mọi điều kiện. Không có bộ lọc topic_id=null vì questions.topic_id bắt buộc có giá trị.
- `BankWriteResult`: group_id, previous_group_id nullable, created_version. Tạo mới hoặc sửa tại chỗ: previous_group_id=null, created_version=false. Nếu nhóm cũ đã có trong exam_groups, tạo nhóm mới, tắt nhóm cũ và trả previous_group_id cũ, created_version=true. Client tải lại chi tiết bằng group_id trả về.
- Tạo/sửa nhóm là một transaction: kiểm tra phiên/admin, nội dung và liên kết, ghi đầy đủ rồi COMMIT. ID nhóm/câu do DB cấp; cập nhật thay toàn bộ thành phần con nên client phải tải lại ID câu hiện tại. Position ở mỗi mảng stimuli/questions/options là hoán vị 1..count; server không phụ thuộc thứ tự gửi của mảng. ID node tham chiếu duy nhất toàn nhóm; target nếu có phải trỏ đúng stimulus hoặc prompt của chính câu đó theo dạng bài.
- Dữ liệu v6 cũ có thể có stimuli.position dương/duy nhất nhưng bị hổng (ví dụ chỉ có vị trí 2); BANK_GET_GROUP giữ nguyên vị trí đã lưu. Khi chuyển sang dữ liệu biên tập, sắp ngữ liệu theo position tăng dần rồi đánh lại 1..n trước khi gửi CREATE/UPDATE; giữ nguyên nội dung, label và mọi ID node/target. Không đánh lại position câu/options hoặc sửa snapshot đề cũ. Validator ghi vẫn từ chối position hổng/trùng trong request; chuẩn hóa thuộc bước chuẩn bị input biên tập, không phải nới contract wire.
- Nhóm `is_active=false` được lưu tạm dù chưa đủ điều kiện bank_ready_groups, nhưng mọi dữ liệu vẫn phải hợp lệ về cấu trúc/CHECK/FK, gồm lựa chọn được correct_option_position trỏ tới. Khi tạo/sửa nhóm bật, phải đủ bank_ready_groups trước COMMIT; jlpt_options_valid=false không cấm dùng cho custom. Nhóm lưu thành công phải đọc lại nguyên nhóm trong frame 1 MiB, gồm metadata và envelope. Trường document mở rộng chưa biết được bỏ qua theo V1; giữ các thuộc tính trình bày V1 và thứ tự node.
- BANK_SET_GROUP_ACTIVE chỉ thay cờ nhóm trong một transaction có quyền admin. Khi bật, server đặt is_active=true rồi kiểm tra bank_ready_groups trước COMMIT; chưa sẵn sàng trả INVALID_PAYLOAD và rollback. Nhóm bật còn phải vừa một frame GET_EXAM_SECTION: dùng snapshot từ bank_group_payloads và cùng phép chiếu công khai/quy tắc đo của exam_plan_group_fits, dự phòng group_position và các số metadata phần thi bằng MaxSafeInt cùng section_code dài nhất. Payload xem lại được dùng để kiểm tra giới hạn vì còn có đáp án đúng và lời giải. Payload vượt giới hạn trả PAYLOAD_TOO_LARGE và rollback. Transcript và storage_key là dữ liệu nội bộ. Tắt không kiểm tra kích thước nội dung, không thay nội dung hoặc is_active từng câu và không tạo phiên bản nhóm mới; snapshot/bài làm/kết quả cũ giữ nguyên. Gọi lặp trên nhóm hợp lệ trả summary hiện tại. Nhóm tắt có eligible_now=false, jlpt_options_valid=null; nhóm bật có jlpt_options_valid=false vẫn có thể dùng cho custom. Không áp quy tắc vị trí input biên tập lên thao tác chỉ đổi cờ.
- V1 chưa có optimistic locking/revision ngân hàng. Không gửi expected_revision; client tải lại sau lưu và không tự gửi lại thao tác ghi khi mất response. Việc sửa nhóm đã tham chiếu không cập nhật snapshot, bài làm hoặc tính lại kết quả cũ.
- `BankType`: code, category, position, option_count, selection_unit và levels; đọc từ hai bảng danh mục JLPT. Topic chỉ có id/name, chỉ đọc bốn chủ đề Từ vựng, Ngữ pháp, Đọc hiểu và Nghe hiểu; không có API thêm, đổi tên, tắt chủ đề hoặc sửa quy tắc JLPT.

Các kiểu wire admin được định nghĩa cụ thể như sau; dùng lại ContentDocument, QuestionOption, Stimulus, AssetMetadata và các kiểu cơ sở ở mục 5.

```ts
interface PageRequest { limit?: PositiveInt; offset?: NonNegativeInt }
interface BankFilter extends PageRequest {
  entry_kind?: 'single' | 'group'
  is_active?: boolean
  topic_id?: PositiveInt
  jlpt_level?: JlptLevel | null
  question_type?: QuestionTypeCode | null
  question_difficulty?: Difficulty
  group_difficulty?: Difficulty | null
}
type BankQuestionInput = {
  position: PositiveInt
  topic_id: PositiveInt
  difficulty: Difficulty
  prompt: ContentDocument
  target_ref_id: string | null
  correct_option_position: PositiveInt
  is_active: boolean
  options: QuestionOption[]
} & ({ jlpt_level: JlptLevel; question_type: QuestionTypeCode }
  | { jlpt_level: null; question_type: null })
interface BankGroupInput {
  instructions: ContentDocument
  transcript: string | null
  difficulty: Difficulty | null
  is_active: boolean
  stimuli: Stimulus[]
  questions: BankQuestionInput[]
}
interface BankReadiness { eligible_now: boolean; jlpt_options_valid: boolean | null }
interface BankGroupSummary extends BankReadiness {
  id: PositiveInt
  question_count: NonNegativeInt
  difficulty: Difficulty | null
  question_difficulty?: Difficulty | null
  is_active: boolean
  is_referenced: boolean
}
type BankQuestion = BankQuestionInput & { id: PositiveInt }
interface BankGroupDetail extends Omit<BankGroupInput, 'questions'>, BankReadiness {
  id: PositiveInt
  is_referenced: boolean
  questions: BankQuestion[]
  assets: AssetMetadata[]
}
interface BankWriteResult {
  group_id: PositiveInt
  previous_group_id: PositiveInt | null
  created_version: boolean
}
interface BankIssue { field: string; message: string }
interface BankValidation { items: BankIssue[] }
interface BankType {
  code: QuestionTypeCode
  category: Category
  position: PositiveInt
  option_count: 3 | 4
  selection_unit: 'question' | 'group'
  levels: JlptLevel[]
}
interface BankAssetChunk {
  asset_id: string
  offset: NonNegativeInt
  byte_size: PositiveInt
  data_base64: string
  eof: boolean
}
interface BankUploadInput { kind: 'image' | 'audio'; media_type: string; byte_size: PositiveInt }
interface BankUploadState {
  upload_id: string
  next_offset: NonNegativeInt
  byte_size: PositiveInt
  expires_at: Timestamp
}
```

C sử dụng StringView mượn dữ liệu ở input; document JSON được truyền vào trường instructions_json/prompt_json/content_json, serialize từ object wire. StringView nullable dùng data=NULL/length=0; chuỗi rỗng có data khác NULL, length=0. Đầu ra dùng OwnedString/ContentDocument và hàm free tương ứng. BankFilter phân biệt bỏ qua/null group_difficulty bằng has_group_difficulty và NullableInt; cờ has_jlpt_level/has_question_type phân biệt omit với LEVEL_NONE/QUESTION_TYPE_NONE. C không ép enum thành chuỗi hoặc trả raw struct lên mạng; handler ánh xạ từng trường vào wire DTO.

Repository `_tx` nhận sqlite3* và dùng transaction caller; dịch vụ mở transaction rồi gọi quyền admin. Chèn câu/lựa chọn cùng transaction để khóa ngoại đáp án được kiểm tra ở COMMIT. Validator thuần/link trả BankValidation.items gồm field/message; lỗi validate trả INVALID_PAYLOAD và kết quả issues vẫn phải free. Chưa đưa issues vào AppError.details của wire; hiện response lỗi dùng code/message và details={} theo mẫu giao thức.

### 7.4.4. Media và upload

- FINISH phân biệt lỗi đọc file với lỗi định dạng: EIO hoặc EOF bất ngờ trong vùng đã kiểm kích thước trả INTERNAL_ERROR, gồm đọc header đầu, header codec tại offset và lượt đọc tính hash. EINTR được thử lại và đọc một phần được ghép đủ trước khi kiểm tra. Chỉ nội dung không nhận diện được hoặc MIME/kind không khớp mới trả INVALID_PAYLOAD; không báo tệp hợp lệ thành dữ liệu sai khi ổ đĩa lỗi. Lỗi vẫn hủy upload/dọn file mới và không INSERT metadata như quy tắc FINISH bên dưới.
- AssetMetadata không có storage_key. AssetAccess và storage_key chỉ dùng nội bộ giữa repository và helper đọc của Quân; chỉ INSERT phiên bản mới vào assets.
- BANK_LIST_ASSETS xếp id tăng dần; có thể trả ít hơn limit để giữ frame 1 MiB, has_more=true khi còn mục. Khi tải tiếp, tăng offset theo số items thực nhận để không bỏ mục. Mục đơn lẻ không vừa frame trả PAYLOAD_TOO_LARGE. Asset mới phải vừa response FINISH và một trang limit=1 với envelope V1; metadata cũ vẫn được kiểm tra khi đọc.
- BANK_GET_ASSET_CHUNK mặc định length=49152, nhận 1..49152; offset trong 0..byte_size. Offset bằng kích thước trả chuỗi rỗng/eof=true; vượt kích thước trả INVALID_PAYLOAD. BankAssetChunk gồm asset_id/offset/byte_size/data_base64/eof, không có exam_id.
- Upload V1 nhận PNG/JPEG/GIF/WebP và WAV/MP3/Ogg audio (Opus/Vorbis/Speex)/FLAC, với MIME chuẩn image/png, image/jpeg, image/gif, image/webp, audio/wav, audio/mpeg, audio/ogg, audio/flac. Chấp nhận alias audio/x-wav, audio/wave, audio/mp3, audio/x-flac và lưu MIME chuẩn. BEGIN từ chối định dạng/kind-MIME ngoài tập hỗ trợ bằng INVALID_PAYLOAD; FINISH đối chiếu chữ ký/header trên file thật, không tin phần mở rộng hoặc MIME client. Kiểm tra này nhận diện định dạng, không giải mã toàn bộ hoặc bảo đảm file phát/hiển thị thành công; client vẫn xử lý lỗi giải mã khi xem trước.
- BankUploadLimits mặc định: maximum_file_bytes=104857600 (100 MiB/file), idle_timeout_seconds=120 và maximum_uploads=2 trên toàn server. Một file hợp lệ có kích thước 1..104857600 byte khi dùng mặc định. Module khởi tạo registry từ NQ_BANK_UPLOAD_DEFAULT_LIMITS trong C; client có DEFAULT_BANK_MAX_FILE_BYTES để kiểm tra trước khi đọc/gửi file, server vẫn kiểm tra lại. Chưa cần thêm tùy chọn CLI; giới hạn tài nguyên này có thể điều chỉnh phía server, không phải cột DB hoặc thay đổi phiên bản giao thức. BEGIN từ chối file vượt maximum_file_bytes bằng PAYLOAD_TOO_LARGE, hết maximum_uploads trả SERVER_BUSY.
- BankUploadState gồm upload_id/next_offset/byte_size/expires_at. upload_id ngẫu nhiên do server sinh, gắn user_id và session_id; request từ phiên khác không có quyền, trả FORBIDDEN. ID không tồn tại/hết hạn trả INVALID_STATE. Server không lưu bản rõ token trong registry.
- CHUNK dùng base64 chuẩn có padding, giải mã thành 1..49152 byte; offset phải đúng next_offset và không vượt byte_size khai báo. Main gửi tuần tự, chờ xác nhận rồi mới gửi chunk tiếp; server ghi thẳng vào tệp tạm, không gom cả file trong RAM. Không retry mù chunk mất response; hủy và bắt đầu upload mới khi không xác định được tiến độ, upload cũ không hủy được sẽ hết hạn. Mỗi chunk hợp lệ gia hạn thời gian chờ đến now+idle_timeout_seconds; mặc định 120 giây tính từ BEGIN hoặc chunk hợp lệ gần nhất, không giới hạn tổng thời gian upload. Heartbeat/timeout kết nối vẫn theo mục 4, độc lập với thời hạn upload; khôi phục phiên không hứa khôi phục tiến độ upload.
- FINISH chỉ chấp nhận đã nhận đủ byte_size, server kiểm tra kiểu tệp/MIME và tự tính SHA-256/kích thước, tạo id/storage_key mới, ghi metadata bằng transaction và trả AssetMetadata. Gọi lại FINISH sau thành công trả INVALID_STATE; không tự tạo bản thứ hai. ABORT của chủ upload xóa đúng tệp tạm; upload không tồn tại trả INVALID_STATE.
- FINISH khi chưa đủ byte trả INVALID_STATE và giữ upload. BEGIN transaction ghi bị SERVER_BUSY chưa thay file/tiến độ. Khi đã kiểm đủ byte, lỗi kiểm tệp/công bố file/INSERT/COMMIT hủy upload và dọn file mới do thao tác sở hữu; client bắt đầu upload mới sau lỗi. CHUNK gặp lỗi ghi có thể đã ghi một phần nên hủy slot/tệp tạm, trả INTERNAL_ERROR; không giữ tiến độ có thể sai. Nếu ABORT không xóa được tệp tạm do lỗi I/O, trả INTERNAL_ERROR và giữ slot để thử dọn lại; expire cũng giữ slot chưa dọn được, nhưng upload đã hết hạn không được tiếp tục ghi.
- Media lưu trên máy server: dùng media_root đã cấu hình (thư mục gốc phải có sẵn), tệp tạm trong `.bank-upload/<upload_id>`, file mới trong `bank-assets/<asset_id>`; storage_key chỉ là đường dẫn tương đối của file mới. Hai thư mục con được tạo nếu thiếu, không đi qua symlink; tên file do server sinh và không ghi đè. File mới được fsync trước INSERT; lỗi DB dọn đúng file mới, asset đã COMMIT không bị expire/destroy xóa. Không có transaction chung file/SQLite: crash hoặc lỗi cleanup I/O có thể để tệp mồ côi cần đối soát; không tự quét/xóa file của registry cũ.
- Registry không tồn tại qua restart. App của Quân giữ `ServiceContext.bank_uploads`, tạo/hủy khi module admin được tích hợp và gọi bank_upload_expire trong loop; Việt triển khai registry/workflow. Khi module chưa hoạt động, con trỏ được khởi tạo NULL. Hàm expire chỉ dọn tệp tạm thuộc registry; không xóa asset đã đăng ký. `ServerConfig.media_root` cung cấp thư mục media; helper đọc của Quân nhận gốc này và trả AssetChunkData không chứa exam_id. API thi thêm exam_id khi tạo AssetChunk; API admin dùng cùng dữ liệu dưới tên BankAssetChunk.
- Main giữ upload_id, điều phối begin/chunk/finish/abort; Renderer chỉ gọi uploadBankAsset với bytes. previewBankAsset tải metadata bằng BANK_LIST_ASSETS, ghép chunk và kiểm tra hash trước hiển thị. Các API upload/preview đều cần quyền admin, không thay GET_ASSET phục vụ bài thi của Quân.

### 7.4.5. Lỗi và kiểm tra

`BANK_LIST_GROUPS.entry_kind` là bộ lọc tuỳ chọn: bỏ trường nghĩa là tất cả; chỉ nhận `single` hoặc `group`, không nhận null, `all`, chuỗi rỗng hay kiểu khác (INVALID_PAYLOAD). Server áp dụng trên toàn bộ aggregate **trước ORDER BY/LIMIT/OFFSET**, kết hợp AND với các bộ lọc hiện có. Các bộ lọc cấp câu vẫn phải khớp cùng một câu, nhưng không làm thay đổi số câu dùng để phân loại aggregate. Offset, has_more và số item áp dụng trên tập sau lọc; response summary giữ nguyên.

- `single`: aggregate có đúng một câu, dạng/cấp hợp lệ theo catalog và selection_unit=question; hoặc câu custom (cấp/dạng cùng null) có đúng một câu và không có stimuli chung.
- `group`: aggregate rỗng/nhiều câu; hoặc một câu thuộc dạng/cấp hợp lệ có selection_unit=group; hoặc một câu custom có stimuli chung. Trạng thái active/readiness không quyết định loại; nhóm một câu đọc/nghe/text_grammar vẫn là group. Dữ liệu có dạng/cấp không khớp catalog không được đoán thành single/group trong bộ lọc này.

Đây là mở rộng request tương thích cho client cũ bỏ entry_kind; không thêm action, bảng/cột hoặc thay response. Cần nâng server trước khi dùng bộ lọc ở client mới: server cũ có thể bỏ qua trường chưa biết theo quy tắc V1. UI hiển thị Tất cả/Câu đơn/Nhóm câu hỏi; Tất cả phải bỏ trường, không gửi entry_kind=all. Khi đổi loại hoặc bộ lọc khác, UI về trang đầu; không lọc bớt item trong trang đã nhận.

Dùng AUTH_REQUIRED/INVALID_SESSION/FORBIDDEN cho quyền; INVALID_PAYLOAD cho kiểu/giá trị/nội dung/khóa ngoại ; QUESTION_NOT_FOUND cho group_id không tồn tại; ASSET_NOT_FOUND cho asset thiếu; INVALID_STATE cho trạng thái upload sai; PAYLOAD_TOO_LARGE cho frame/tệp vượt giới hạn; SERVER_BUSY cho DB bị khóa hoặc giới hạn tài nguyên; INTERNAL_ERROR cho lỗi không do dữ liệu đầu vào. topic_id không tồn tại trả INVALID_PAYLOAD. Không gửi lỗi SQL, đường dẫn, hash mật khẩu hoặc token.

T09.2.2–T09.2.8 triển khai quyền, nghiệp vụ, kiểm tra runtime, upload và UI. T01 đã thống nhất 44 tên action, nhận diện tên và kiểu request/response chung; T03 triển khai codec kiểm tra dữ liệu runtime theo contract, T09.2 hoàn thiện kiểm tra nghiệp vụ admin. Thứ tự tích hợp: dịch vụ admin → handler/validator → đăng ký router → Main/Preload → UI → kiểm thử tích hợp. Chỉ đăng ký route khi có handler thực tế; không tạo handler giả trả thành công. Kiểm tra include/typecheck/helper và hàm free chưa chứng minh API admin đã chạy thật.

## 8. Sự kiện server

Chỉ gửi đến kết nối đã đăng nhập và có quyền. Không phát đáp án cá nhân cho thành viên khác.

| Event | Payload | Người nhận và thời điểm |
| --- | --- | --- |
| `ROOM_LIST_UPDATED` | `{}` | Mọi kết nối đã đăng nhập có phiên hợp lệ khi dữ liệu danh sách phòng thay đổi; quy tắc tải lại ở mục 8.1 |
| `ROOM_UPDATED` | `{exam_id}` | Mọi kết nối của thành viên sau tạo/vào/rời phòng; gồm cả người vừa rời để đóng màn hình phòng. Khi nộp bài thủ công lần đầu, gửi riêng cho chủ phòng để tải lại trạng thái `submitted_at` của thành viên; không chứa điểm số, không phát lại khi nộp lặp. |
| `EXAM_STARTED` | `{exam_id, started_at, deadline_at}` | Thành viên sau bắt đầu phòng; người luyện tập sau `START_PRACTICE` |
| `SECTION_CHANGED` | `{exam_id, section_position, section_started_at, section_deadline_at}` | Người chưa nộp khi đổi phần; phần đầu đã có `EXAM_STARTED` |
| `ATTEMPT_UPDATED` | `{exam_id, answers_revision}` | Mọi kết nối của chính người làm sau lưu/xóa đáp án; dùng `GET_EXAM` và `GET_EXAM_ANSWERS` để đồng bộ |
| `ATTEMPT_SUBMITTED` | `{result: Result}` | Mọi kết nối của chính người làm sau nộp, hết giờ hoặc đóng phòng |
| `EXAM_CLOSED` | `{exam_id, closed_at, reason}` | Mọi kết nối thành viên/người luyện tập; `reason`: `timeout`, `room_closed`, `practice_submitted` |
| `SESSION_ENDED` | `{reason}` | Kết nối mất quyền do phiên hết hạn, thu hồi hoặc chuyển sang socket mới; `reason`: `expired`, `revoked`, `replaced` |

`EXAM_CLOSED` sau các `ATTEMPT_SUBMITTED` phát sinh từ lần đóng đó. Không phát thêm event khi request lặp không thay đổi dữ liệu. Nếu xử lý chậm qua nhiều phần, chỉ phát `SECTION_CHANGED` cho phần hiện tại; hết đề thì chỉ hoàn tất/phát kết thúc.

Event giữ thứ tự hàng đợi trên từng kết nối, không lưu để phát lại sau reconnect. Sau reconnect/timeout, dùng lệnh đọc lấy trạng thái; không chỉ dựa vào event để quyết định còn quyền sửa bài.

`SESSION_ENDED` là thông báo cuối được phép gửi đến kết nối vừa mất quyền; có thể không đến nơi nếu socket lỗi. Với `expired`/`revoked`, client xóa token và yêu cầu đăng nhập. Với `replaced`, kết nối cũ dừng reconnect để tránh hai socket giành lại cùng phiên; không xóa token của kết nối mới. Trong Main, chỉ callback của socket hiện hành được thay đổi trạng thái đăng nhập; callback đóng từ socket cũ phải bị bỏ qua. `LOGOUT` thành công đã có response nên không cần phát thêm `SESSION_ENDED` trên kết nối gọi lệnh.

### 8.1. Cập nhật màn hình danh sách phòng

`ROOM_LIST_UPDATED` báo rằng kết quả `LIST_ROOMS` có thể đã cũ; không mang danh sách phòng hoặc dữ liệu thành viên. Server phát đến **mọi kết nối đã đăng nhập có phiên hợp lệ**, kể cả người chưa tham gia phòng nào. V1 không yêu cầu lệnh đăng ký/hủy theo dõi danh sách ở server.

Phát sau khi commit một thay đổi ảnh hưởng `RoomSummary`:

- Tạo phòng mới qua `CREATE_ROOM`.
- Thành viên thực sự vào/rời phòng qua `JOIN_ROOM`/`LEAVE_ROOM`, làm đổi `member_count`.
- Bắt đầu phòng qua `START_ROOM`, làm đổi trạng thái, deadline hoặc tổng số câu thực tế.
- Kết thúc phòng qua `CLOSE_ROOM` hoặc tự hoàn tất do hết giờ.
- `UPDATE_PROFILE` làm đổi tên hiển thị của chủ một phòng, vì danh sách có `owner_name`.

Không phát khi rollback, đọc dữ liệu, sửa đáp án, nộp bài cá nhân trong phòng còn chạy, tạo/kết thúc luyện tập hoặc request lặp không làm thay đổi dữ liệu. Disconnect/logout/resume không xóa thành viên hoặc đổi thông tin `RoomSummary`, nên không phát vì các lý do này. Với thay đổi do request, response thành công được xếp trước event trên kết nối gọi lệnh. Một transaction làm đổi nhiều phòng chỉ cần phát một `ROOM_LIST_UPDATED`; khi đóng phòng, xếp event này sau các event hoàn tất bài và `EXAM_CLOSED` của lần đóng đó.

Ví dụ event:

```json
{
  "version": 1,
  "type": "event",
  "event": "ROOM_LIST_UPDATED",
  "server_time": 1795900000,
  "payload": {}
}
```

Client xử lý như sau:

1. Khi mở màn hình danh sách, luôn gọi `LIST_ROOMS`; sau đăng nhập/resume nếu màn hình này đang mở cũng tải lại, vì event lúc offline không được phát lại.
2. Khi nhận event mà màn hình không mở, chỉ đánh dấu cache cũ, không gửi request nền. Khi đang mở, đánh dấu cần làm mới và gộp event trong **300 ms kể từ event đầu tiên** thành một lần tải; event tiếp theo không kéo dài thời gian chờ vô hạn.
3. Tải lại bằng bộ lọc `status` và `limit` hiện tại, đặt `offset: 0`, bỏ các trang cũ và cursor tải tiếp của danh sách. Không nối trang mới vào các trang cũ vì thêm/xóa/chuyển trạng thái phòng có thể làm dịch offset.
4. Chỉ có một request `LIST_ROOMS` đang chờ trên màn hình tại một thời điểm, gồm cả thao tác tải trang tiếp. Event đến trong lúc request đang chờ phải giữ cờ cần làm mới; khi request kết thúc, tải lại trang đầu sau thời gian gộp còn lại, không xóa cờ do response cũ vừa về. Không áp response của bộ lọc, lần mở màn hình hoặc kết nối cũ sang trạng thái hiện tại.
5. Nếu request timeout/lỗi, không đánh dấu cache đã đồng bộ. Giữ thông báo danh sách có thể cũ và cho phép thử lại; sau reconnect luôn tải lại từ trang đầu. Rời màn hình thì hủy timer và listener của màn hình; response đến muộn không được cập nhật màn hình đã đóng.

Không polling định kỳ trong luồng bình thường. Nút làm mới thủ công vẫn gọi `LIST_ROOMS` từ trang đầu. Main nhận event và chuyển thông báo qua IPC; Renderer chỉ theo dõi khi màn hình cần cập nhật.

`ROOM_UPDATED` phục vụ chi tiết phòng/thành viên của người đã tham gia; `ROOM_LIST_UPDATED` phục vụ danh sách công khai. Hai event có thể cùng phát sau vào/rời phòng, nhưng màn hình danh sách chỉ dùng `ROOM_LIST_UPDATED` để tránh tải lại hai lần cho cùng thay đổi. Màn hình chi tiết tiếp tục dùng `EXAM_STARTED`/`EXAM_CLOSED` cho chuyển trạng thái thi.

## 9. Mã lỗi

| Mã | Ý nghĩa |
| --- | --- |
| `UNSUPPORTED_VERSION` | Phiên bản không hỗ trợ |
| `HANDSHAKE_REQUIRED` | Chưa hoàn tất `HELLO` |
| `INVALID_STATE` | `HELLO` lặp, trạng thái kết nối hoặc upload không phù hợp |
| `UNKNOWN_ACTION` | Lệnh không tồn tại |
| `INVALID_ENVELOPE` | Thiếu/sai cấu trúc thông điệp; chỉ trả response nếu có ID và action đúng định dạng để ghép |
| `INVALID_PAYLOAD` | Thiếu trường, sai kiểu, ngoài giới hạn hoặc giá trị không hợp lệ |
| `AUTH_REQUIRED` | Chưa đăng nhập |
| `ALREADY_AUTHENTICATED` | Kết nối đã đăng nhập |
| `USERNAME_TAKEN` | Username đã tồn tại |
| `INVALID_CREDENTIALS` | Sai thông tin đăng nhập |
| `INVALID_SESSION` | Token khôi phục không tồn tại/hết hạn/thu hồi, hoặc phiên đang gắn kết nối đã mất hiệu lực |
| `FORBIDDEN` | Không có quyền với tài nguyên |
| `ROOM_NOT_FOUND` | Không tìm thấy phòng bằng mã/ID |
| `ROOM_NOT_WAITING` | Không thể vào/rời/bắt đầu phòng đã bắt đầu |
| `ROOM_NOT_STARTED` | Không thể đóng phòng đang chờ |
| `RESULTS_NOT_READY` | Phòng chưa kết thúc |
| `EXAM_NOT_FOUND` | Không tìm thấy đề |
| `EXAM_NOT_STARTED` | Chưa thể làm/nộp bài |
| `EXAM_EXPIRED` | Đã tới/qua hạn toàn đề |
| `EXAM_CLOSED` | Đề đóng trước hạn |
| `ATTEMPT_SUBMITTED` | Bài đã nộp, không thể sửa/tải nội dung làm bài |
| `SECTION_NOT_ACTIVE` | Phần chưa mở hoặc đã qua |
| `QUESTION_NOT_FOUND` | Vị trí câu không tồn tại trong snapshot; hoặc group_id ngân hàng không tồn tại trong API admin |
| `INVALID_OPTION` | Lựa chọn không tồn tại |
| `ANSWERS_CHANGED` | Tập lựa chọn đã đổi phiên bản trong lúc phân trang; tải lại từ `GET_EXAM` |
| `ASSET_NOT_FOUND` | Asset không thuộc phần được phép, hoặc không tồn tại khi admin tra cứu media |
| `INSUFFICIENT_QUESTIONS` | Thiếu kho hoặc không ghép được nguyên nhóm khớp cấu hình |
| `PAYLOAD_TOO_LARGE` | Nhóm nội dung/response không vừa frame, hoặc upload vượt giới hạn kích thước tệp |
| `SERVER_BUSY` | Tài nguyên tạm bận; thao tác chưa commit |
| `INTERNAL_ERROR` | Lỗi nội bộ; rollback thao tác |

Thứ tự kiểm tra: envelope/phiên bản → handshake → tên lệnh → phiên đăng nhập → kiểu payload → tồn tại tài nguyên/quyền → trạng thái/thời gian → nghiệp vụ. Với thao tác làm bài sau khi có quyền: chưa bắt đầu → hết hạn → đóng trước hạn → bài đã nộp → câu/phần/lựa chọn. `SUBMIT_EXAM` là ngoại lệ: đã nộp thì trả kết quả cũ, kể cả đề hết hạn/đóng. `GET_EXAM` và lịch sử vẫn đọc được sau kết thúc.

Lỗi thiếu kho có thể bổ sung chi tiết sau. Không xác định được một mức thiếu riêng do tổ hợp nguyên nhóm thì `details: {}` hợp lệ:

```json
{
  "code": "INSUFFICIENT_QUESTIONS",
  "message": "Không đủ bài đọc ngắn mức 2.",
  "details": {
    "question_type": "reading_short",
    "difficulty": 2,
    "selection_unit": "group",
    "required_count": 3,
    "available_count": 2
  }
}
```

## 10. Luồng giao tiếp mẫu

### 10.1. Thi phòng

```mermaid
sequenceDiagram
    participant Host as Chủ phòng
    participant Server as Server
    participant Member as Thành viên

    Note over Host,Member: Kết nối và đăng nhập
    Host->>Server: HELLO
    Server-->>Host: Thông số giao thức
    Host->>Server: LOGIN
    Server-->>Host: User và SessionCredentials
    Member->>Server: HELLO
    Server-->>Member: Thông số giao thức
    Member->>Server: LOGIN
    Server-->>Member: User và SessionCredentials

    Note over Host,Member: Tạo và tham gia phòng
    Host->>Server: CREATE_ROOM(config)
    Server-->>Host: RoomSummary và config
    Server-)Host: ROOM_UPDATED
    Member->>Server: JOIN_ROOM(room_code)
    Server-->>Member: RoomSummary
    Server-)Host: ROOM_UPDATED
    Server-)Member: ROOM_UPDATED

    Note over Host,Member: Bắt đầu và tải phần thi hiện tại
    Host->>Server: START_ROOM(exam_id)
    Server-->>Host: ExamState
    Server-)Host: EXAM_STARTED
    Server-)Member: EXAM_STARTED
    Host->>Server: GET_EXAM_SECTION
    Server-->>Host: Nhóm câu của phần hiện tại
    Member->>Server: GET_EXAM_SECTION
    Server-->>Member: Nhóm câu của phần hiện tại

    Note over Host,Member: Lưu đáp án và nộp bài cá nhân
    Member->>Server: UPDATE_ANSWER
    Server-->>Member: Xác nhận đáp án đã lưu
    Server-)Member: ATTEMPT_UPDATED
    Member->>Server: SUBMIT_EXAM
    Server-->>Member: Result
    Server-)Member: ATTEMPT_SUBMITTED

    Note over Host,Member: Kết thúc phòng và xem kết quả
    Host->>Server: CLOSE_ROOM
    Server-->>Host: exam_id và closed_at
    opt Chủ phòng chưa nộp bài
        Server-)Host: ATTEMPT_SUBMITTED
    end
    Server-)Host: EXAM_CLOSED
    Server-)Member: EXAM_CLOSED
    Host->>Server: GET_ROOM_RESULTS
    Server-->>Host: Trang kết quả phòng
    Member->>Server: GET_ROOM_RESULTS
    Server-->>Member: Trang kết quả phòng
```

Mũi tên liền `->>` là request, nét đứt `-->>` là response, mũi tên mở `-)` là event. Event không thay response. Sơ đồ minh họa hai người dùng; nếu chủ phòng chưa nộp, đóng phòng hoàn tất bài chủ phòng và phát `ATTEMPT_SUBMITTED` trước `EXAM_CLOSED`.

### 10.2. Luyện tập và mất kết nối

1. `HELLO` → `LOGIN` nhận tài khoản/token, lưu token tại Main; `START_PRACTICE` nhận `ExamState`.
2. `GET_EXAM_SECTION`, tải asset rồi `UPDATE_ANSWER`; chỉ hiển thị đã lưu sau response thành công.
3. Mất kết nối: giữ trạng thái chưa xác nhận trên UI; kết nối lại qua TLS → `HELLO` → `RESUME_SESSION`. Token không hợp lệ/hết hạn thì đăng nhập bằng mật khẩu.
4. `LIST_MY_EXAMS`/`GET_EXAM` lấy trạng thái bài; `GET_EXAM_ANSWERS` lấy các trang lựa chọn đã lưu cùng phiên bản. Chỉ gửi lại lựa chọn chưa lưu sau khi kiểm tra bài/phần còn mở.
5. `SUBMIT_EXAM` nhận `Result`; `GET_HISTORY` cung cấp dữ liệu biểu đồ. Hết giờ lúc offline thì server hoàn tất, lần đọc sau trả kết quả.

### 10.3. Khôi phục phiên sau mất mạng

```mermaid
sequenceDiagram
    participant Client as Electron Main
    participant Server as Server C
    participant DB as SQLite

    Note over Client,Server: Kết nối cũ bị mất, đồng hồ thi vẫn chạy
    Client->>Server: Kết nối mới, xác minh TLS và HELLO
    Server-->>Client: Thông số giao thức
    Client->>Server: RESUME_SESSION(resume_token)
    Server->>DB: Tra hash token, kiểm tra hạn và thu hồi
    DB-->>Server: Trạng thái phiên
    alt Phiên hợp lệ
        Note over Server: Gỡ quyền socket cũ và gắn phiên vào socket mới
        Server-->>Client: User và SessionInfo
        Client->>Server: GET_EXAM(exam_id)
        Server->>DB: Hoàn tất nếu quá hạn, đọc metadata và revision đáp án
        DB-->>Server: Trạng thái đã lưu
        Server-->>Client: ExamState
        loop Tải các trang với cùng answers_revision
            Client->>Server: GET_EXAM_ANSWERS(revision, after_position)
            Server-->>Client: Trang lựa chọn và cursor tiếp theo
        end
        Note over Client: Nếu ANSWERS_CHANGED, đọc lại trạng thái và tải từ đầu
        alt Bài chưa nộp và còn thời gian
            Client->>Server: GET_EXAM_SECTION(phần hiện tại)
            Server-->>Client: Nội dung phần hiện tại
        else Bài đã nộp hoặc hết giờ
            Note over Client: Hiển thị kết quả từ ExamState
        end
    else Phiên không tồn tại, hết hạn hoặc bị thu hồi
        Server-->>Client: INVALID_SESSION
        Note over Client: Xóa token, yêu cầu đăng nhập lại
    end
```

## 11. Ánh xạ khi triển khai

| Thành phần | Trách nhiệm |
| --- | --- |
| `server/src/net/` | Socket/TLS, buffer, hàng đợi gửi, giới hạn/timeout kết nối |
| `server/src/protocol/` | Header 4 byte, UTF-8/JSON, envelope/phiên bản |
| `server/src/router.c` | Chọn handler theo `action` |
| `server/src/auth/` | Tài khoản, tạo/hash token, lưu/thu hồi/resume phiên, gắn kết nối và quyền |
| `server/src/rooms/` | Thành viên và vòng đời phòng |
| `server/src/questions/` | Danh mục cấu hình và ghép/chốt đề dùng chung của Quân |
| `server/src/question_bank/` | API admin của Việt: quản trị nhóm/câu, chủ đề và media |
| `server/src/exam/` | Phần đang mở, đáp án, hạn, hoàn tất/chấm dùng chung |
| `server/src/practice/`, `history/` | Luyện tập và lịch sử cá nhân |
| `client/src/main/network/` | Socket/TLS, codec, reconnect/resume, request chờ và phân phối event |
| `client/src/shared/` | Kiểu TypeScript cho envelope, payload, mã lỗi |

`exam_payload` và `exam_group_payload` không tự giới hạn phần đang thi. Repository lọc cả `exam_id` và `section_position` sau khi service kiểm tra quyền/thời gian. Asset chỉ lấy từ nhóm của phần đang mở. `attempts`, `answers`, `room_results`, `attempt_history` được lọc theo quyền và tài khoản từ phiên; không nhận tài khoản đích cho lệnh cá nhân.

Tạo đề/phòng, bắt đầu, nộp và đóng phải nguyên tử. SQLite bận trước khi ghi thành công trả `SERVER_BUSY`; không phát event cho dữ liệu rollback. Nhiều kết nối cùng sửa bài thì thứ tự commit quyết định lựa chọn cuối, sau đó phát `ATTEMPT_UPDATED` để đồng bộ.

### 11.1. Yêu cầu lưu trữ phục vụ giao thức

Thông tin phiên (hash token, tài khoản, hạn dùng và trạng thái thu hồi) và `answers_revision` phải được lưu bền vững để giữ qua lần khởi động lại server. Mất kết nối chỉ gỡ liên kết socket, không thu hồi phiên. Thay đổi lựa chọn thực sự tăng revision đúng một lần trong cùng transaction; ghi lại cùng lựa chọn hoặc xóa vị trí chưa có lựa chọn không tăng revision.

GET_EXAM đọc metadata, số lựa chọn và revision trong cùng snapshot. GET_EXAM_ANSWERS kiểm tra revision và đọc trang trong cùng snapshot của request, không giữ transaction xuyên nhiều request. Cấu trúc bảng, trigger và migration được triển khai trong phần database; tài liệu này quy định hành vi trao đổi dữ liệu.

DB phải lưu role của tài khoản (`user`/`admin`), mặc định `user` cho đăng ký và dữ liệu cũ. Role trả trong `User` lấy từ DB; việc cấp admin là thao tác tại server trong V1. Yêu cầu này bổ sung cho dữ liệu phiên và revision, không thay đổi quan hệ chủ phòng/thành viên hiện có.

## 12. Ca kiểm tra khi cài đặt

- BANK_*: user thường bị từ chối, kiểm tra lại role mỗi request; CRUD nhóm/câu/options đúng ràng buộc DB v6.
- Admin sửa nhóm đã dùng tạo phiên bản nhóm mới; snapshot, media và điểm đề cũ giữ nguyên.
- Upload/preview admin: quyền theo phiên, offset/chunk/size/hash, hủy và hết hạn; không lộ storage_key hoặc ghi đè asset cũ.

- Header chia nhiều lần nhận; payload chia giữa byte UTF-8; nhiều frame gộp một lần nhận.
- Độ dài 0, quá 1 MiB, JSON/UTF-8 lỗi, key trùng, EOF giữa frame, timeout và client đọc chậm.
- `send()` một phần, retry sau `EAGAIN`, giữ thứ tự byte/frame.
- Thiếu `HELLO`, sai phiên bản, thiếu trường, lệnh lạ, chưa đăng nhập, truy cập bài người khác.
- Phân biệt INVALID_ENVELOPE/INVALID_PAYLOAD/UNKNOWN_ACTION; event mở rộng chưa biết được bỏ qua, trường bổ sung không làm hỏng client V1.
- LOGIN/resume/profile trả role; đăng ký không thể tự cấp admin. Admin không vượt quyền thành viên, chủ phòng hoặc sở hữu bài cá nhân.
- Response đủ key theo biến thể; nullable gửi null, danh sách rỗng gửi []; không đổi integer/boolean thành chuỗi hoặc 0/1. Payload phải khớp action và tách đúng nhánh thành công/lỗi.
- GET_EXAM đang chờ, đang làm, nộp sớm và đã kết thúc tuân thủ các điều kiện liên trường; nộp cá nhân không tự đổi trạng thái phòng thành finished.
- Người chưa tham gia phòng vẫn nhận `ROOM_LIST_UPDATED` sau tạo/vào/rời/bắt đầu/đóng phòng và đổi tên chủ phòng; request lặp, rollback, luyện tập hoặc chỉ sửa đáp án không phát event này.
- Nhiều event trong 300 ms chỉ tạo một lần tải danh sách; event đến trong lúc chờ response không bị mất. Bộ lọc được giữ nhưng các trang cũ bị bỏ và tải lại từ offset 0.
- Đóng/mở màn hình, đổi bộ lọc, timeout và reconnect không áp response cũ; reconnect luôn tải lại dù không nhận event đã lỡ.
- Thiếu kho phải rollback; chọn nguyên nhóm, tổng câu sau `by_type` khớp snapshot.
- Đề lớn có đủ kho vẫn ghép được theo cấu hình; không áp trần 500 câu hoặc cắt nhóm vì giới hạn frame.
- Phục hồi 25.000 đáp án bằng nhiều trang, mỗi frame đúng giới hạn; câu bỏ trống, trang cuối và cursor qua cuối không gây mất/trùng lựa chọn.
- Đổi/xóa đáp án giữa hai trang trả `ANSWERS_CHANGED`; chỉ áp bộ đệm đủ cùng revision. Ghi không đổi không tăng revision; restart giữ revision; tài khoản khác không đọc được trang đáp án.
- `limit` danh sách ở biên 1/100, `limit` nhóm ở biên 1/10, `length` asset ở biên 1/49152; từ chối 0, âm, vượt trần, số thực, boolean, chuỗi số và `null`.
- Trả lời đúng deadline, sửa phần đã qua, tải media phần tương lai, tải tiếp chunk sau chuyển phần.
- Không có đáp án đúng/transcript/đường dẫn file trong payload làm bài hoặc event.
- Token không xuất hiện trong log, Renderer, IPC hoặc DB dạng rõ; hai lần đăng nhập tạo hai token độc lập.
- Resume sau mất mạng và restart server giữ đúng tài khoản, phòng và đáp án; không tạo thêm `attempts`.
- Token sai, hết hạn, đã logout bị từ chối; request trên socket đã xác thực cũng mất quyền khi hết hạn.
- Resume thành công nhưng mất response vẫn retry được; chỉ socket mới được dùng phiên, callback socket cũ không xóa liên kết mới.
- Logout mất response, logout khi offline, kho lưu trữ bảo mật không khả dụng, lỗi chứng chỉ và reconnect nhiều lần.
- `PING`/resume không gia hạn token; token hợp lệ không vượt kiểm tra thành viên hoặc hạn làm bài.
- Nộp/đóng hai lần, nộp đồng thời hết giờ, disconnect sau commit trước response.
- Khởi động lại sau deadline, phục hồi bài đang làm, giữ điểm snapshot khi ngân hàng đổi.
