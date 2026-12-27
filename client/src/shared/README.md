# Shared

Thư mục này chứa kiểu dữ liệu, hằng số và helper dùng chung cho Electron Main, Preload và Renderer. Các file chia theo vai trò kỹ thuật, không chia theo chức năng hoặc người thực hiện.

## Vai trò từng file

| File | Nội dung |
| --- | --- |
| `models.ts` | DTO và enum nghiệp vụ: tài khoản, phòng, bài làm, câu hỏi, media, ngân hàng và phân trang |
| `protocol.ts` | Kiểu request/response/event và hằng số giao thức giữa client với server C; gồm contract admin BANK_* |
| `errors.ts` | Danh sách mã lỗi và cấu trúc lỗi dùng chung |
| `ipc.ts` | Kiểu kết quả IPC, trạng thái kết nối/xác thực, ConnectionSettings gồm host/port, callback và kiểu lời gọi API |
| `desktop.ts` | Chữ ký các phương thức Preload cung cấp cho Renderer |
| `channels.ts` | Tên các kênh IPC, tránh lặp chuỗi giữa Main và Preload |
| `validation.ts` | Helper kiểm tra số nguyên an toàn, phân trang và địa chỉ/cổng kết nối |

`DesktopAPI` mô tả API đã nối vào Preload, gồm `BankDesktopAPI` của T09.2.7. `PlannedBankDesktopAPI` giữ tương thích kiểu; API thi chưa tích hợp vẫn nằm trong `PlannedDesktopAPI`. BANK_* dùng chung 42 action/request/response và codec runtime; đủ 13 route admin đã chạy qua C TLS. Renderer chỉ gọi API cụ thể, không có IPC/action/SQL/đường dẫn tùy ý. Main giữ upload_id, kiểm phiên/quyền/generation, điều phối chunk 49.152 byte, kiểm offset/kích thước/hash và không tự retry thao tác ghi. `cancelBankUpload`/`onBankUploadProgress` là IPC cục bộ có cleanup, không phải action/event wire. Preview trả metadata công khai và bytes đã xác minh, giới hạn 100 MiB; UI tạo và thu hồi Blob URL. Phân trang tăng offset theo số item thực nhận để hỗ trợ trang ngắn.

T05 đã nối TLS transport, request broker và event listener trong Main, dùng trực tiếp kiểu wire và hằng số của shared. Cấu hình `.env` được đọc riêng trong Main; shared/Renderer không đọc file hoặc nhận các biến cấu hình này. Lỗi mạng/timeout cục bộ không phải mã lỗi mới trên dây. Hướng dẫn cấu hình/test ở [development.md](../../../docs/development.md#6-client-network-t05).

T06 nối năm phương thức kết nối: `getAppInfo`, `connect`, `disconnect`, `getConnectionStatus`, `onConnectionStatus`. Hai thao tác kết nối trả IpcResult<ConnectionStatus>; đọc trạng thái trả snapshot; listener chỉ nhận DTO và trả unsubscribe, không nhận event Electron. Main kiểm tra cửa sổ/mainFrame/URL và dùng cùng một transport cho khởi động lẫn thao tác UI. Connected chỉ sau TLS/HELLO, không đồng nghĩa đã đăng nhập. Lỗi kết nối được đổi sang code/message cố định và details rỗng; không chuyển token, cấu hình, stack hoặc lỗi thư viện vào IPC. Hướng dẫn ở [development.md](../../../docs/development.md#7-ipcpreload-và-ui-kết-nối-t06).

Logic và UI T08 đã nối `getAuthState`, `onAuthState`, `register`, `login`, `logout`, `getProfile`, `updateProfile` trong DesktopAPI và Main/Preload. Login/register trả IpcResult<User>; getProfile/updateProfile trả IpcResult<{user}>. AuthState chỉ có status/user; token/hạn token và RESUME_SESSION ở riêng Main. AuthProvider/useAuth nhận snapshot/event thật và dùng reconnect/resume của Main. Các API phòng/bài/media/admin vẫn là hợp đồng dự kiến, chưa có stub. Main dùng OUTCOME_UNKNOWN cho thao tác gửi rồi chưa rõ kết quả, SESSION_STORAGE_ERROR khi không thể cập nhật kho token; đây là lỗi cục bộ, không thêm mã lỗi trên dây. Xem [bàn giao T08](../../../docs/implementation-plan.md#bàn-giao-t08--giao-diện-client-auth-và-tích-hợp).

Dialog Cài đặt dùng thêm `getConnectionSettings(): Promise<IpcResult<ConnectionSettings | null>>` và `saveAndConnect({host, port}): Promise<IpcResult<ConnectionStatus>>`. Data=null nghĩa chưa có địa chỉ được người dùng lưu; UI để trống hai ô, không lấy env hoặc placeholder làm dữ liệu điền sẵn. Địa chỉ đã lưu chỉ được hiển thị để xác nhận, không kích hoạt kết nối lúc mở app. Đây là hai API IPC cục bộ, không thêm action trên giao thức C. Main và Renderer dùng chung helper kiểm tra địa chỉ/cổng; Main chỉ lưu hai trường này trong userData, không nhận CA/serverName/đường dẫn/tùy chọn bỏ TLS từ Renderer. Dữ liệu TLS và token vẫn thuộc Main; đọc/lưu cấu hình có cùng kiểm tra sender/mainFrame/URL như các IPC khác.

Transport nhận frame qua callback đồng bộ của codec để không mất response hoàn chỉnh trước frame lỗi trong cùng chunk. Lịch sử request chưa rõ kết quả của kết nối đã đóng giới hạn 256 mục; Main xác nhận các mục đã đối soát bằng `acknowledgeUncertainRequests`. Broker đang mở cũng giới hạn tổng pending và ID ghép response muộn ở 256, gồm cả ID đã xác nhận nhưng chưa nhận response. Khi đầy, từ chối request mới bằng lỗi cục bộ `REQUEST_LIMIT` trước khi gửi, giữ nguyên ID cũ để ghép phản hồi. Response tới hoặc đóng kết nối sẽ giải phóng chỗ; không đổi DTO hoặc protocol wire.

Upload mặc định 100 MiB/file (104857600 byte), 48 KiB/chunk; server chờ tối đa 120 giây giữa các chunk và nhận tối đa 2 upload đồng thời. `DEFAULT_BANK_MAX_FILE_BYTES` trong protocol.ts dùng để kiểm tra trước khi client đọc file; server vẫn kiểm tra giới hạn thực tế. Main điều phối upload/preview, Renderer không gọi các lệnh chunk trực tiếp qua IPC.

## Khi thêm một chức năng

T13 đã chuyển 10 API danh mục/phòng vào `DesktopAPI`: listTopics/listQuestionTypes, createRoom/listRooms/joinRoom/getRoom/listRoomMembers/leaveRoom/startRoom/closeRoom. Bốn subscription runtime là onRoomListUpdated/onRoomUpdated/onExamStarted/onExamClosed; unsubscribe chỉ gỡ đúng listener của lời gọi đó. `ROOM_METHODS`/`ROOM_EVENTS` trong channels.ts là whitelist nội bộ Main cho các API đã nối, không mở hàm sendRequest tùy ý cho Renderer. Kết quả vẫn dùng `IpcResult` và DTO wire hiện có. Main giữ kiểm tra auth/generation và thông báo lỗi đã làm sạch; không nhận token/socket qua IPC. `getRoomResults`, GET_EXAM và các API player/media/admin vẫn là API dự kiến cho task sau. Xem [bàn giao T13](../../../docs/implementation-plan.md#bàn-giao-t13--client-danh-sách-và-phòng-chờ).

T15.1 nối `listMyExams(input)` và `getHistory(input)` qua `HISTORY_METHODS` → HistoryController → IPC → Preload; cả hai dùng DTO phân trang chung và `IpcResult`. Main kiểm tra phiên/kết nối, filter và generation; response/lỗi của tài khoản hoặc kết nối cũ bị bỏ, chỉ trả thông báo đã làm sạch. Không tự retry, không nhận user_id làm danh tính đích và không thêm endpoint thống kê. Hai handler C đã được đăng ký router; `/app/history` dùng getHistory thật, tải đủ các trang trước khi tính thống kê và bỏ response cũ khi đổi tài khoản/kết nối. UI không dùng mock hoặc token.

Ví dụ đăng nhập:

1. `models.ts` định nghĩa `User` và dữ liệu phiên.
2. `protocol.ts` định nghĩa payload request/response `LOGIN` trên mạng.
3. `desktop.ts` khai báo phương thức `login()` cho Renderer; kết quả chỉ có User, không có token.
4. `ipc.ts` cung cấp kiểu kết quả/lời gọi; `channels.ts` đặt tên kênh IPC.
5. Code thực thi nằm ở `main/`, `preload/` và `renderer/`.

Các chức năng phòng thi, luyện tập và admin cũng tổ chức theo cách này. Không cần tạo một file TypeScript ứng với mỗi header C; những API nội bộ server như SQLite, băm mật khẩu hoặc bộ ghép đề không có bản sao phía client.

## Quy ước

- DTO nghiệp vụ đặt ở `models.ts`; payload/envelope ở `protocol.ts`; API Renderer ở `desktop.ts`. Không định nghĩa lại cùng một kiểu ở nhiều file.
- Dùng `import type` khi chỉ nhập kiểu. `models.ts` không phụ thuộc tầng giao thức/IPC/UI; `protocol.ts` dùng model, `ipc.ts` dùng model/protocol, `desktop.ts` dùng các kiểu chung đó.
- Kiểu TypeScript chỉ kiểm tra lúc biên dịch. Dữ liệu nhận từ mạng hoặc IPC vẫn phải kiểm tra lúc chạy; không chỉ ép kiểu bằng `as`.
- Shared không chứa socket, SQL, xử lý file, component React hoặc logic nghiệp vụ. Không nhập trực tiếp Electron/Node.js vào các module dùng chung với Renderer.
- Main giữ socket và token; Preload cung cấp phương thức cụ thể. Không expose token, raw IPC hoặc API gửi action tùy ý cho Renderer.
- Khi bổ sung hoặc đổi contract, đồng bộ [protocol](../../../docs/protocol.md) (gồm API admin ở mục 7.4), kiểu C và test liên quan.

Từ thư mục `client/`, chạy `npm run typecheck` và `npm run test:contracts` để kiểm tra kiểu và các helper dùng chung.

`npm run test:protocol` kiểm tra codec T03. `parseServerMessage` trả response/event đã kiểm tra kiểu lúc chạy; trả null khi gặp event mở rộng được bỏ qua, ném ProtocolError với thông báo không chứa đầu vào khi dữ liệu sai. Kiểm tra wire đặt trong Main vì dùng Buffer/UTF-8; shared tiếp tục giữ DTO/hằng số và helper độc lập môi trường.

`EmptyPayload` là object không có trường bắt buộc; parser vẫn nhận trường bổ sung tương thích, không nhận null/array/kiểu nguyên thủy. Các trường số nguyên được đối chiếu token JSON gốc để tránh nhận số thập phân/số mũ đã bị JSON.parse làm tròn. Bộ quét giữ vị trí object/key hoặc chỉ số mảng của các token số thực, tạm đánh dấu chúng trong cây JSON nội bộ khi chạy validator và phục hồi giá trị sau kiểm tra; trường chưa biết vẫn được bỏ qua, message trả về không chứa dấu đánh dấu nội bộ. Không thêm dữ liệu này vào DTO wire.

`encodeFrame` kiểm tra envelope/payload trên object đầu vào trước `JSON.stringify`, rồi kiểm tra lại byte JSON sau serialize. Nhờ đó `NaN`/`Infinity` ở trường đã biết không bị đổi thành `null` hợp lệ, và trường tùy chọn có mặt nhưng sai kiểu không bị bỏ qua; `null` vẫn hợp lệ ở trường nullable.

Validator `ExamState` kiểm tra quan hệ trạng thái với thời điểm, phần thi, số câu/đáp án và kết quả theo mục 5 của protocol. Phòng `running` vẫn có thể chứa bài cá nhân đã nộp cùng `result` và phần hiện tại; luyện tập đã nộp thì đề phải `finished`. Parser không có danh tính phiên để đối chiếu `result.user_id`; phần này do service phía server bảo đảm, không lấy từ request client.

Response `START_ROOM` bổ sung ràng buộc `mode: room`, `status: running`; `START_PRACTICE` bổ sung `mode: practice`, `status: running`. `GET_EXAM` dùng validator chung để nhận trạng thái hiện tại, gồm phòng chờ, bài đang chạy và bài đã kết thúc.


BANK_LIST_QUESTIONS trả các mục có đúng một câu. Bộ lọc nhóm cũ entry_kind/group_difficulty đã bỏ. Tên action quản lý kho và phương thức Electron đã đổi sang câu đơn, nên client và server phải được cập nhật cùng nhau.

Chủ đề chỉ đọc: bốn mục Từ vựng, Ngữ pháp, Đọc hiểu và Nghe hiểu. Không còn createBankTopic/updateBankTopic, kênh IPC ghi chủ đề hoặc BANK_CREATE_TOPIC/BANK_UPDATE_TOPIC. Action cũ bị từ chối UNKNOWN_ACTION.

`GET_EXAM_SECTION` dùng `items`, request `after_position` và response `next_after_position` cho cả đang thi lẫn xem lại. Mỗi câu có `instructions`, `stimuli`, `assets` riêng; không còn `groups` hoặc `position_in_group`. Main từ chối cursor nhóm cũ. Đang thi không được có `correct_option_position`/`explanation`; `review:true` bắt buộc có đáp án đúng. Chi tiết nằm trong docs/protocol.md.

`BANK_GET_TYPE_CATALOG` chỉ trả code/category/position/option_count/levels; `selection_unit` vẫn thuộc `LIST_QUESTION_TYPES` của luồng ghép đề.
