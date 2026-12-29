# Bàn giao UI luyện tập, làm bài và kết quả

Nhánh: `feat/practice-exam-results-ui`, tạo từ `main` sau PR #39 (`ca82717`).

## Đọc trước: đã nối tới đâu?

**Luồng phòng đã nối thật tới sảnh, gồm cả thao tác bắt đầu/đóng phòng. Luồng làm bài và kết quả mới có UI; chưa nối dữ liệu thật. START_PRACTICE phía server đã được triển khai trên nhánh feat/practice-server; phần client vẫn chưa nối.** Không chỉ truyền liveAdapter vào Provider là hoàn tất.

| Chặng | UI hiện có | Nối thực tế tại bản bàn giao | Người nhận cần làm |
| --- | --- | --- | --- |
| Danh sách phòng → Tạo phòng | Có | Đã qua Renderer → Preload → Main → C TLS → DB | Giữ lại, không viết lại CREATE_ROOM |
| Tham gia → Sảnh phòng → Thành viên → Rời phòng | Có | Đã nối thật, gồm phân trang và cập nhật event | Giữ lại và chạy regression |
| Chủ phòng bấm Bắt đầu/Kết thúc phòng | Có | START_ROOM/CLOSE_ROOM đã nối thật; server đã xử lý và phát event | Nối tiếp điều hướng/trạng thái sang player hoặc kết quả |
| Bấm Vào làm bài ở phòng đang thi | Có nút và route | Chỉ điều hướng tới player; ID thật hiện báo đang chờ kết nối dữ liệu | Nối GET_EXAM, tải đề/đáp án/media và liveAdapter |
| Cấu hình luyện tập → Bắt đầu luyện tập | Có | Đang chạy adapter minh họa; server START_PRACTICE đã có implementation/route | Nối Main/IPC/Preload và adapter UI |
| Đọc câu, chọn/đổi/bỏ đáp án, nộp bài | Có | Chỉ hoạt động với dữ liệu minh họa ở Renderer; các handler lõi tương ứng đã có route C | Nối Main/IPC/Preload, xác nhận lưu và khôi phục state thật |
| Kết quả cá nhân sau nộp/hết giờ | Có | UI minh họa; chưa nhận Result thật từ SUBMIT_EXAM/GET_EXAM | Nối kết quả và chuyển trang theo attempt hiện hành |
| Kết quả toàn phòng | Có | C đã có GET_ROOM_RESULTS; client mới có khai báo PlannedDesktopAPI | Nối controller/IPC/Preload/adapter và kiểm quyền/trạng thái đóng |
| Lịch sử và thống kê cá nhân cũ | Có | GET_HISTORY/LIST_MY_EXAMS đã nối thật | Dùng lại để kiểm chứng bài thật đã nộp; không đưa kết quả minh họa vào lịch sử |

**Bằng chứng trong source:**

- `features/rooms/model/store.ts` đang gọi createRoom/joinRoom/getRoom/listRoomMembers/startRoom/closeRoom thật; các method có trong `DesktopAPI` và `src/preload/index.ts`.
- `src/shared/desktop.ts` tách `PlannedDesktopAPI` khỏi `DesktopAPI`: các method làm bài/kết quả bên dưới vẫn nằm ở phần Planned, chưa được Preload phát hành cung cấp. Khai báo type/channel/validator không có nghĩa đã implement.
- `server/src/router.c` đã nối GET_EXAM, GET_EXAM_ANSWERS, GET_EXAM_SECTION, GET_ASSET, UPDATE_ANSWER, CLEAR_ANSWER, SUBMIT_EXAM và GET_ROOM_RESULTS. Nhánh feat/practice-server đã thêm route START_PRACTICE.
- `server/src/practice` đã có repository/service/handler; gọi lại helper dùng chung của phòng và lõi Quân. Xem [bàn giao server practice](practice-server-handover.md).
- `app/providers.tsx` chưa truyền liveAdapter cho ExamUiProvider. Các route ID thật bị chặn thay vì giả trả bài mẫu.

## Checklist người nhận phải nối, theo thứ tự

### 1. START_PRACTICE phía C — đã triển khai trên feat/practice-server

- [x] Đọc T11 trong implementation-plan.md, triển khai `server/src/practice/practice_repository.c`, `practice_service.c`, `practice_handler.c` theo chữ ký public đã có.
- [x] Kiểm tra phiên/quyền/cấu hình; UI hiện chỉ tạo exam_format=custom, selection_mode=total hoặc by_type. Dùng bộ ghép và lõi bài thi hiện có của Quân; không viết lại selector/chấm điểm.
- [x] Trong transaction tạo bài practice, chọn/ghép/lưu snapshot, bắt đầu và đọc ExamState. DB đã có trigger thêm owner attempt; không insert attempt lần hai. Thiếu kho/lỗi phải rollback hết, không để lại lượt dở.
- [x] Đăng ký ACTION_START_PRACTICE vào router bằng handler thật và thêm nguồn vào Makefile. Response giữ contract `{ exam }`; dùng envelope/error/events hiện có.
- [x] Test C/TLS: total, by_type, thiếu kho, cấu hình sai, user chưa đăng nhập, rollback, started_at/deadline/attempt và snapshot. Không đánh dấu xong chỉ từ test protocol validator.

### 2. Hoàn thiện Main → IPC → Preload cho 9 method và 3 event

Các method sau **chưa có trong API window.desktop đang phát hành**:

| Method cần triển khai | Action/nguồn | Tình trạng server |
| --- | --- | --- |
| startPractice | START_PRACTICE | Đã có route C trên feat/practice-server |
| getExam | GET_EXAM | Đã có route C |
| getExamAnswers | GET_EXAM_ANSWERS | Đã có route C |
| getExamSection | GET_EXAM_SECTION | Đã có route C |
| updateAnswer | UPDATE_ANSWER | Đã có route C |
| clearAnswer | CLEAR_ANSWER | Đã có route C |
| submitExam | SUBMIT_EXAM | Đã có route C |
| downloadAsset | GET_ASSET, điều phối tải nhiều chunk ở Main | Đã có route C |
| getRoomResults | GET_ROOM_RESULTS | Đã có route C |

- [ ] Viết controller Main cho các method trên, theo mẫu RoomsController/HistoryController. Guard auth + kết nối + generation/identity; kiểm payload/response bằng validator hiện có; trả IpcResult với lỗi an toàn.
- [ ] Khởi tạo/dọn controller trong `client/src/main/index.ts`; đăng ký handler trong `main/ipc/ipc-handlers.ts` với trusted sender và whitelist cố định. IPC_CHANNELS đã có tên, dùng lại; không tạo bản trùng.
- [ ] Expose đúng method qua `preload/index.ts`. Chỉ chuyển từng method đã implement từ PlannedDesktopAPI sang DesktopAPI; không ép kiểu window.desktop thành PlannedDesktopAPI để lách phần còn thiếu.
- [ ] Bridge thêm onSectionChanged, onAttemptUpdated, onAttemptSubmitted. onExamStarted/onExamClosed đã có, cần dùng lại. Lọc event đúng phiên/audience, hủy đăng ký khi không còn dùng.
- [ ] Viết test IPC/controller/Preload: sender lạ, payload sai, mất phiên, đổi user/server, response cũ, cleanup và không tự phát lại lệnh ghi.

### 3. Nối liveAdapter vào UI hiện có

- [ ] Implement ExamUiAdapter ở `features/exam/model/types.ts`; có thể tạo `model/liveAdapter.ts`. Không thay layout/player đã bàn giao để làm việc nối dữ liệu.
- [ ] `getRoomCreationCatalog/getAvailableRoomTypes` dùng lại listTopics/listQuestionTypes đã nối thật, đọc đủ trang. Thay inventory mẫu bằng số liệu thật; giữ selection_unit từ catalog.
- [ ] Adapter unwrap IpcResult thành DTO hoặc lỗi có code an toàn mà UI hiểu; không hiển thị đường dẫn, SQL hay lỗi nội bộ.
- [ ] Chuyển ID route sang số nguyên dương an toàn khi gọi DesktopAPI; DTO exam_id/user_id vẫn là number. Route dùng String(exam_id), không thêm tiền tố exam- hoặc preview- cho bài thật.
- [ ] Truyền liveAdapter theo phiên/kết nối hiện hành vào ExamUiProvider trong `app/providers.tsx`. Dispose adapter và tài nguyên do bên tích hợp sở hữu khi đổi user/server/unmount.
- [ ] Khi adapter thật lỗi phải giữ trạng thái lỗi; không fallback sang preview. Kiểm lại form luyện tập đã đọc catalog thật và Bắt đầu tạo ID thật.

### 4. Nối từ sảnh phòng vào làm bài — đây là đoạn đang đứt

- [ ] Giữ luồng CREATE_ROOM → `/app/rooms/:examId` hiện có; tạo phòng xong chỉ vào sảnh, không tự bắt đầu hoặc tự nộp bài.
- [ ] Chủ phòng bấm Bắt đầu: dùng START_ROOM đã nối. Khi thành công, tải trạng thái bằng GET_EXAM trước khi mở player; không tạo lại exam hoặc snapshot ở client.
- [ ] Thành viên nhận EXAM_STARTED: xác minh thuộc bài hiện hành, đọc lại state rồi cho vào `/app/rooms/:examId/exam`. Hiện event mới giúp làm mới sảnh, chưa nối chuyển player tự động.
- [ ] Nút Vào làm bài và mở lại route/F5 phải cùng dùng một bước kiểm tra: chưa bắt đầu → về sảnh; running và chưa nộp → player; attempt đã nộp/có result → kết quả cá nhân. Không quyết định chỉ bằng room.status.
- [ ] Owner close/timer timeout/EXAM_CLOSED phải khóa player, đọc lại Result rồi chuyển đúng màn. Không gọi CLOSE_ROOM thay cho SUBMIT_EXAM.
- [ ] Chặn người ngoài phòng; không cấp đề/media chỉ vì người dùng đoán được examId hoặc biết mã phòng.

### 5. Nối bài luyện tập thật

- [ ] Bắt đầu luyện tập gửi đúng `{ config }` tới START_PRACTICE, nhận ExamState thật rồi điều hướng `/app/practice/:examId/exam`.
- [ ] Cùng player/adapter/API lõi với thi phòng; không tách thêm bộ lưu/chấm riêng tại Renderer.
- [ ] Thiếu kho phải báo rõ để người dùng đổi cấu hình, giữ form đã nhập; không mở bài mẫu thay thế.
- [ ] Hoàn thiện UX tiếp tục bài đang làm từ LIST_MY_EXAMS khi F5/khởi động lại/mất kết nối; API này đã nối, UI tiếp tục bài trong flow mới chưa có. Lấy lại state server trước khi chọn route; không giữ đáp án riêng trong localStorage làm nguồn chuẩn.

### 6. Nối đề, media, lưu đáp án và khôi phục

- [ ] GET_EXAM → GET_EXAM_ANSWERS theo revision, đọc hết cursor → GET_EXAM_SECTION theo phần hiện hành, đọc hết cursor. Xác minh exam_id, revision, phần và freshness trước khi mở tương tác; không công bố bộ đề chỉ đọc được một phần trang.
- [ ] `loadExam.ts` hiện đã có vòng đọc trang và retry giới hạn cho ANSWERS_CHANGED/SECTION_CHANGED; người nối cần bổ sung recovery có kiểm chứng khi chuyển phần/reconnect/đáp án thay đổi trong lúc đọc. FORBIDDEN/AUTH_REQUIRED không được coi như lỗi phân trang có thể lặp vô hạn.
- [ ] Đồng hồ: TcpClient.serverTime ở Main đã có mốc server. PublicCall/IpcResult hiện chỉ đưa payload nghiệp vụ ra Renderer, chưa có cầu thời gian cho ExamSession.server_time của UI. Chốt DTO/helper IPC đồng hồ sạch để đưa mốc này ra adapter; không bịa thời gian server bằng Date.now() và không tự thêm field vào wire protocol GET_EXAM.
- [ ] downloadAsset tải GET_ASSET theo offset/chunk, kiểm độ dài/eof/byte_size và hash theo metadata của assets trong đề. Main giữ kiểm tra/quyền; Renderer nhận bytes đã kiểm và tạo Blob URL đúng MIME. Không dùng previewBankAsset cho thí sinh.
- [ ] Quản lý blob/cache theo user/server/exam/asset; revoke URL, ngừng audio cũ khi đổi bài/thoát/đăng xuất. Media lỗi có retry riêng, không xóa phần văn bản đã đọc. Không autoplay.
- [ ] Chọn/đổi/bỏ đáp án gọi UPDATE_ANSWER/CLEAR_ANSWER, đợi xác nhận revision; xử lý lỗi và rollback/reload. Dòng “Đã lưu” phải phản ánh server xác nhận, không phải chỉ đổi state React.
- [ ] Khi mất kết nối hoặc chưa xác nhận phần/phiên, khóa lệnh ghi và nộp. Reconnect/restore xong đọc lại canonical state + answers; loại request/event cũ. Trạng thái nộp cá nhân dùng attempt.submitted_at/result, không đồng nhất với trạng thái cả phòng.
- [ ] Request ghi mất response có thể đã commit: dùng cơ chế request không xác định kết quả và đọc lại server hiện có; không tự lặp lại UPDATE/SUBMIT/START chỉ vì timeout transport.

### 7. Nối nộp bài, kết quả cá nhân và kết quả phòng

- [ ] Dialog Nộp/Rời màn làm bài hiện có UI. Nối SUBMIT_EXAM thật, khóa nhấn lặp và chỉ chuyển kết quả khi đã xác nhận server. Nếu không rõ kết quả request, kiểm tra GET_EXAM trước khi thử thao tác khác.
- [ ] Nộp cá nhân trong phòng chỉ chốt attempt của người đó; phòng có thể vẫn running. Result lấy từ SUBMIT_EXAM hoặc GET_EXAM.result. Tính sai/chưa trả lời bằng số liệu canonical của cùng bài, không bằng số câu đang tải trên một trang.
- [ ] Kết quả cá nhân: `/app/practice/:id/result` hoặc `/app/rooms/:id/result`. F5 đọc lại được; hết giờ/đóng phòng hiển thị đúng submit_reason và không chấm lại phía UI.
- [ ] Kết quả phòng: `/app/rooms/:id/results`, GET_ROOM_RESULTS khi server xác nhận phòng đã finished và caller có quyền. Chưa đóng → trạng thái chờ công bố, không hiển thị danh sách kết quả mẫu.
- [ ] Đọc đủ trang kết quả server trước khi dùng tìm kiếm/sắp xếp/phân trang 8 dòng của UI hiện tại. Không chỉ lấy 100 dòng đầu rồi tính thống kê toàn phòng.
- [ ] Sau nộp/đóng bài, làm mới lịch sử đã nối thật để người dùng thấy kết quả persisted. Không chèn thủ công kết quả vào DB/lịch sử từ Renderer. Không bổ sung màn xem đáp án đúng nếu protocol hiện chưa cấp dữ liệu đó.

## Điều kiện nghiệm thu người nhận phải đạt

| Ca thật cần chạy | Kết quả bắt buộc |
| --- | --- |
| Hai tài khoản tạo/vào phòng → chủ phòng bắt đầu | Cùng exam ID, mỗi người vào player đúng quyền; đề và deadline lấy từ server |
| User ngoài phòng mở ID/link media | Bị từ chối, không lộ câu/đáp án/media |
| Chọn → đổi → bỏ đáp án → F5 | Đọc lại khớp DB và answers_revision; không mất hoặc nhân đôi thao tác |
| Mất mạng khi đang lưu/nộp rồi nối lại | Có trạng thái rõ, không tự replay ghi; xác minh kết quả đã commit trước khi tiếp tục |
| Luyện tập total và by_type | Có exam practice/attempt/snapshot thật; thiếu kho rollback sạch |
| Ảnh/audio trong đề thật | Tải bằng GET_ASSET đúng quyền/chunk/hash; phát được, không dùng tài nguyên preview |
| Nộp cá nhân trong phòng đang chạy | Có kết quả riêng; người khác vẫn làm bài; chưa xem được toàn phòng |
| Hết giờ/owner đóng phòng | Khóa ghi, nhận kết quả thật một lần; không gửi thêm lệnh chấm từ client |
| Kết quả phòng nhiều trang | Thống kê/tìm/phân trang dựa toàn bộ dữ liệu được phép; user_id giữ number |
| Đăng xuất/đổi tài khoản/đổi máy chủ | Xóa đề, đáp án, kết quả và URL của phiên cũ; bỏ response/event cũ |
| Mở lại ứng dụng | Tiếp tục đúng bài hoặc vào kết quả đã nộp bằng dữ liệu persisted |

Chỉ đánh dấu T11/T14/phần kết quả T15.2 hoàn tất sau các kiểm thử UI → Preload → Main → C TLS → DB/tệp thật trên fixture tạm. Test player hiện tại dùng preload giả và chỉ chứng minh UI; test rooms qua TLS đã chứng minh phần sảnh/bắt đầu/đóng phòng. Không dùng kết quả test UI mẫu để tuyên bố đã nối bài thi.

## Phạm vi và nguồn giao diện

Chuyển giao diện do Việt làm tại `C:/Users/ADMIN/Desktop/LTM/NihonQuiz-FE-Prototype/client` sang client hiện tại. Thư mục prototype được đọc, không chỉnh sửa. Giữ cấu hình luyện tập hai vùng, màn làm bài riêng không có sidebar, thẻ ngữ liệu/câu hỏi, bảng điều hướng, dialog nộp bài và bố cục kết quả của prototype. Import được đổi để dùng component UI, auth, router và design system của client hiện tại. Không mang theo mock transport, tài khoản, session hoặc DB của prototype.

Đợt UI trong PR #40 hoàn thành **UI và tương tác trên bản mẫu**, chưa nghiệm thu luyện tập/thi/kết quả qua Main → IPC → C TLS; tại đợt đó backend, schema, protocol, Main và Preload không thay đổi. Trạng thái server mới nhất đã cập nhật ở mục đầu và [bàn giao server practice](practice-server-handover.md). Không đánh dấu T11/T14/T15.2 end-to-end hoàn tất theo bản bàn giao này. Phần chọn đề, vòng đời bài/phòng, chấm điểm và bảo toàn snapshot của Quân giữ nguyên.

## Màn hình và đường dẫn

Các đường dẫn bên dưới là hash route sau khi đăng nhập, ví dụ `#/app/practice`.

| Đường dẫn | Màn hình |
| --- | --- |
| `/app/practice` | Cấu hình bài luyện tập: trình độ; chủ đề; thời lượng; số câu theo độ khó hoặc dạng; tóm tắt và bắt đầu |
| `/app/practice/:examId/exam` | Làm bài luyện tập |
| `/app/rooms/:examId/exam` | Làm bài trong phòng, cùng component player |
| `/app/practice/:examId/result` | Kết quả luyện tập cá nhân |
| `/app/rooms/:examId/result` | Kết quả thi phòng của cá nhân |
| `/app/rooms/:examId/results` | Kết quả phòng sau khi phòng kết thúc; tìm tên, 8 thành viên/trang |

Phòng đang thi có nút **Vào làm bài**; phòng kết thúc có **Kết quả phòng**. Các ID số thật hiện hiển thị trạng thái chưa nối dữ liệu, tuyệt đối không đổi sang bài mẫu. Route làm bài/kết quả được bảo vệ bằng auth hiện có.

## Những gì đã hoạt động trong UI

- Form theo thiết kế prototype, dùng dropdown component có label và bàn phím; cấu hình được kiểm tra trước bắt đầu; chỉ sinh exam_format=custom. Chuyển trình độ/chủ đề xóa các dòng dạng không còn phù hợp. Đã bỏ mục Hình thức và chọn cấu hình JLPT khỏi luyện tập; tạo phòng chỉ có Theo độ khó hoặc Theo dạng câu hỏi.
- Player: chọn/bỏ lựa chọn, trạng thái đang lưu/đã lưu/lỗi, đánh dấu cá nhân, tiến độ, điều hướng trong phần hiện tại và giữa các câu dùng chung ngữ liệu. Khi lưu/nộp, các nút gây xung đột được khóa. Đánh dấu chỉ ở Renderer, không sửa đáp án và không lưu vào localStorage.
- 21 dạng / 83 cặp cấp–dạng dùng chung renderer document. Hỗ trợ gạch chân, ô trống, ★, tài liệu A/B, bảng, ảnh, audio, lựa chọn nội dung và lựa chọn chỉ có số. Bài đọc ngắn mẫu giới hạn một câu; các mẫu đọc/nghe nhiều câu vẫn đi trọn ngữ liệu. Ruby cũ đọc được, không thêm editor furigana.
- Đọc hiểu: văn bản có vùng cuộn; ở cửa sổ rộng, ngữ liệu và câu hỏi chia vùng. Nội dung dài không bị header cố định đè. Nghe dùng audio controls, không autoplay. WAV/ảnh có sẵn trong `public/exam-preview`, không đọc đường dẫn runtime media.
- Dialog nộp/rời nằm giữa màn hình, có số câu chưa trả lời, hủy/Escape, chống nhấn lặp, lỗi và thử lại. Phần trống không cho nộp.
- Player có đồng hồ tổng và từng phần; khóa phần đã qua/chưa mở. Kết quả chốt và phần hiện hành phải do adapter/server quyết định; đồng hồ hiển thị không được tự chấm bài.
- Kết quả cá nhân: tỷ lệ đúng, đúng/sai/chưa trả lời, thời gian và thời điểm nộp; không suy ra đỗ/trượt hoặc điểm JLPT chuẩn hóa. Kết quả phòng chỉ hiện sau khi đóng; bài cá nhân đã nộp không đóng phòng của người khác.
- Loading, lỗi/thử lại, đề chờ bắt đầu, phần trống, kết quả chưa công bố, tìm thành viên không có kết quả. Context bản mẫu được tạo lại khi đổi tài khoản; không mang bài làm của tài khoản trước sang tài khoản sau.

## Đầu nối cho người tích hợp

Contract duy nhất: `client/src/renderer/features/exam/model/types.ts`, interface **ExamUiAdapter**. `ExamUiProvider` tại `model/gateway.tsx` nhận prop `liveAdapter`. Tạo adapter theo identity/kết nối hiện hành, truyền tại `app/providers.tsx`; chủ sở hữu adapter chịu trách nhiệm dọn listener, hủy request và blob URL. Không thay chữ ký DesktopAPI hoặc truyền credentials vào Renderer.

| Hàm adapter | API/dữ liệu cần nối |
| --- | --- |
| `getRoomCreationCatalog()` | `listTopics`, đọc hết trang; trả `{ topics }`. Không cần mẫu tạo đề JLPT. |
| `getAvailableRoomTypes(level, topicId)` | `listQuestionTypes` đọc hết trang; giữ `selection_unit` và số lượng thật từ catalog |
| `startPractice(config)` | `START_PRACTICE`; trả `{ id: String(exam.exam_id), session }` và điều hướng bằng ID thật |
| `getExamState(id)` | `GET_EXAM`; trả `{ exam, server_time, room_code }`. Dùng thời gian server có từ transport hiện hành, không tự đổi thời gian client thành thời gian server. Mã phòng có thể lấy từ `GET_ROOM`. |
| `getExamAnswers(id, revision, after)` | `GET_EXAM_ANSWERS`, đúng revision/cursor, trả AnswerPage nguyên kiểu shared |
| `getExamSection(id, section, after)` | `GET_EXAM_SECTION`, chỉ phần server cho phép, đọc đủ các nhóm theo cursor |
| `getExamAsset(id, assetId)` | `downloadAsset`; tạo URL cho img/audio từ resource đã kiểm tra, trả metadata + URL; quản lý revoke/lifecycle, quyền và cache theo phiên/đề |
| `saveExamAnswer(id, position, selected)` | `UPDATE_ANSWER`, hoặc `CLEAR_ANSWER` nếu selected=null; trả revision server xác nhận |
| `submitExam(id)` | `SUBMIT_EXAM`; result và submit_reason lấy từ server |
| `getRoomDetails(id)` | `GET_ROOM`, giữ trạng thái phòng chính thức |
| `getRoomResults(id, offset)` | `GET_ROOM_RESULTS`, phân trang 100; user_id là số, không đổi sang string |
| `subscribeRoomChanges(fn)` | Các event EXAM_STARTED/SECTION_CHANGED/ATTEMPT_UPDATED/ATTEMPT_SUBMITTED/EXAM_CLOSED và tín hiệu reconnect; gọi lại fn với String(exam_id). Hủy listener khi unmount/đổi identity. |
| `dispose()` | Thu hồi tài nguyên thuộc adapter, không thay backend |

`loadExam.ts` đọc hết trang đáp án/nhóm, chặn cursor không tiến, thử lại tối đa 3 lần với ANSWERS_CHANGED/SECTION_CHANGED. Tệp media lỗi riêng không làm mất toàn bộ văn bản; renderer hiển thị thiếu media. Hook bỏ response cũ bằng generation khi unmount/đổi route, tính đồng hồ hiển thị từ mốc thời gian adapter và performance.now(), rollback lựa chọn khi lưu lỗi.

**Đây chưa thay thế bộ khôi phục T14.** Người nối cần kiểm tra freshness cuối trang, phiên/reconnect/đổi server, đồng bộ revision khi ghi, lỗi đã commit nhưng chưa nhận response và nộp idempotent theo contract thật. Không tự retry ghi không xác định kết quả. Phải vô hiệu hóa thao tác khi chưa xác nhận phần/phiên hiện hành, tải lại canonical state sau reconnect và giải phóng URL tài nguyên cũ. Chỉ công bố “đã lưu” sau xác nhận server. Không gửi đáp án đúng/transcript vào UI player. Player không cung cấp xem lại đáp án chuẩn sau thi vì protocol hiện có chưa cấp dữ liệu đó.

## Yêu cầu mới: bỏ gallery và tạo đề JLPT

Không có trang Xem thử giao diện, liên kết gallery hoặc lựa chọn Theo phần thi JLPT trong phòng/luyện tập. Luyện tập bắt đầu bằng Trình độ → Chủ đề → Thời lượng, sau đó phân bổ theo độ khó hoặc dạng. Tạo phòng có hai cách Theo độ khó/Theo dạng câu hỏi. Validators phòng và luyện tập từ chối cấu hình JLPT. Contract shared/backend vẫn đọc được bài cũ để không làm hỏng dữ liệu đã tồn tại; chỉ phần tạo mới trên UI bị bỏ.

## Dữ liệu mẫu được cách ly

`createExamUiGateway(preview, live?)` chỉ chọn preview cho ID bắt đầu bằng `preview-`. ID số thật khi chưa có liveAdapter bị chặn bằng lỗi rõ ràng; liveAdapter lỗi cũng không được fallback sang preview. Khi chưa có liveAdapter, cấu hình luyện tập dùng preview với dòng **Bản mẫu giao diện · Không lưu bài lên máy chủ**. Khi nối liveAdapter, cấu hình luyện tập dùng nguồn thật; ID preview vẫn chỉ dùng để kiểm thử trực tiếp.

Dữ liệu preview: `previewAdapter.ts`, `previewCatalog.ts`, `previewSamples.ts`, `previewAssets.ts`. Catalog/samples/media lấy từ prototype của Việt. Tất cả chỉ trong bộ nhớ Renderer, reset khi F5/đổi tài khoản, không ghi DB, localStorage, lịch sử hoặc điểm thật. Inventory hiển thị là kho mẫu; phân bổ độ khó dùng để xem UI, không mô phỏng bộ chọn C. Không còn luồng tạo đề JLPT trên UI. Fixture nhiều phần chỉ giữ để kiểm tra khả năng đọc bài cũ. Custom total giới hạn 1–200 câu, by-type tối đa 100 đơn vị/dạng cho bản mẫu. Solutions chỉ nằm trong adapter mẫu; GET/section/public data không có đáp án đúng.

Đã bỏ trang và mọi liên kết Xem thử giao diện theo yêu cầu. Tester có thể mở hash route trực tiếp với ID `preview-practice`, `preview-all`, `preview-result`, `preview-result-timeout`, `preview-room`, `preview-closed-room`, `preview-waiting-room`, `preview-error`, `preview-empty`; các ID này chỉ dành cho kiểm thử/bàn giao, không có menu gallery trong sản phẩm. Trong preview, hết giờ chỉ mô phỏng chốt bài tại adapter; sản phẩm thật phải theo server.

## Kiểm thử và nghiệm thu

Chạy từ thư mục `client`:

```powershell
npm run test:exam:ui
npm run build
npm run test:exam:ui:electron
npm run test:contracts
```

`test:exam:ui` kiểm tra catalog, cấu hình, cách ly real ID/preview, không fallback khi adapter thật lỗi, pagination, snapshot không lộ solutions, khóa phần cũ, timeout, nộp riêng không đóng phòng và identity.

`test:exam:ui:electron` dùng preload riêng `tests/exam-ui.preload.cjs`, không phải preload phát hành. Chạy trên renderer build thật, auth giả theo fixture, không dùng DB/server: điền/chọn/bỏ/đánh dấu/nộp, dialog giữa màn hình và Escape, đủ 21 dạng, Japanese WAV phát được và ảnh tải được, kết quả, tìm kiếm/phân trang, kết quả chưa công bố, lỗi/trống, real ID bị chặn, đổi user xóa bài cũ và layout 1024×768. Test kiểm tra không có lời gọi exam IPC thật và không có console error. Ảnh kiểm tra ở `client/out/*ui-preview.png`, không commit output.

Để nghiệm thu API thật sau bàn giao, cần thêm test UI → Preload → Main → C TLS: START_PRACTICE và thiếu kho; vào thi từ phòng; restore/F5/reconnect; revision đổi trong lúc đọc/ghi; đổi phần/timeout/đóng phòng; ảnh/audio theo quyền; submit mất response; kết quả riêng/toàn phòng và phân trang. Các bộ test backend cũ tiếp tục được giữ nguyên.

### Kết quả kiểm tra bản bàn giao

- `npm run build`: đạt, gồm TypeScript và bundle Electron/Renderer.
- `npm run test:contracts`: đạt, 42 action / 30 errors / 8 events giữ nguyên.
- `node --test tests/exam-ui.test.cjs tests/rooms.test.cjs tests/history-ui.test.cjs tests/bank.test.cjs`: 74 test đạt, gồm 10 ca mới cho UI/gateway và regression validator không tạo JLPT.
- `npm run test:exam:ui:electron`: đạt; xác nhận không còn Hình thức/JLPT ở luyện tập và không có gallery link; đủ 21 dạng và các luồng tương tác.
- `npm run test:rooms:electron`: đạt qua C TLS fixture tạm; dropdown chỉ còn Theo độ khó/Theo dạng câu hỏi, tạo custom và các chức năng phòng hiện có vẫn hoạt động.
- Đã xem lại ảnh cấu hình luyện tập, player, kết quả cá nhân/phòng ở `client/out`; không commit ảnh/log output.

Phần UI nói trên đã vào PR #40. Đợt server practice kế tiếp có thay đổi server riêng, ghi ở practice-server-handover.md; dữ liệu runtime, schema/wire và Main/Preload phát hành vẫn giữ nguyên.
