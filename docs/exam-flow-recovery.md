# Bàn giao sửa lỗi khôi phục luyện tập và làm bài

Nhánh `fix/practice-exam-recovery` tiếp nối PR #47. Giữ nguyên cập nhật trạng thái “Đã nộp”, sự kiện cho chủ phòng và khôi phục kết quả phòng. Không đổi schema, action, payload mạng hoặc DesktopAPI; không thêm nghiệp vụ server.

## Tạo luyện tập chưa rõ kết quả

- `PracticeStartRecovery` đọc một dòng mới nhất của `LIST_MY_EXAMS` (ID giảm dần) trước `START_PRACTICE`, dùng ID làm mốc thay vì tải toàn bộ lịch sử. Dấu đối chiếu được giữ trong adapter theo host/cổng/tài khoản, qua các lần đổi trang và khôi phục đăng nhập trong cùng phiên ứng dụng.
- Khi phản hồi bị mất hoặc IPC không xác định kết quả, không gửi lại thao tác tạo. Các lỗi không chứng minh được giao dịch đã rollback, gồm `INTERNAL_ERROR` có thể xảy ra khi dựng phản hồi sau COMMIT, cũng phải được đối chiếu.
- Main đóng socket cũ khi `START_PRACTICE` đã gửi nhưng mất phản hồi, như UPDATE/CLEAR/SUBMIT. Đọc đối chiếu diễn ra sau khi kết nối và phiên đăng nhập mới sẵn sàng.
- Form khóa nút bắt đầu và hiện **Kiểm tra bài đã tạo**. Đọc toàn bộ `LIST_MY_EXAMS`, gồm bài vừa hết giờ; chỉ mở lại nút tạo khi đọc thành công và tài khoản/máy chủ vẫn đúng. Lỗi đọc giữ khóa và cho kiểm tra lại.
- Các bài mới được hiển thị để tiếp tục hoặc xem kết quả. Nếu có nhiều bài mới, không tự nhận một bài là kết quả của request bị mất. Người dùng có thể mở bài hoặc chủ động tạo bài khác sau khi đã kiểm tra.
- Không lưu dấu đối chiếu vào DB hay lưu đáp án ở trình duyệt. Nếu đóng/tải lại toàn bộ ứng dụng, dùng **Tiếp tục bài đang làm** ở trang chủ và lịch sử để tìm bài đã được server ghi nhận.

## Media khi chuyển câu nhanh

`AssetDownloadQueue` dùng chung trong live adapter, tối đa hai lượt IPC tải tệp đang chạy. `useExamMedia` hủy AbortSignal khi đổi nhóm/rời trang. Lượt còn chờ bị bỏ khỏi hàng đợi; lượt đã gửi Main vẫn chiếm suất cho đến khi kết thúc, nên không tạo lượt thứ ba vượt giới hạn Main. Kết quả của lượt đã hủy không tạo Blob URL; URL đang dùng được thu hồi khi cleanup. Không tăng giới hạn hay bỏ kiểm tra byte/hash hiện có.

## Thử lại trạng thái ban đầu

Trong `useExam` và `useRoomResults`, khi chưa đủ trạng thái kết nối/đăng nhập, nút tải lại sẽ yêu cầu đọc lại hai snapshot IPC. Không cần chờ một event kết nối mới. Vẫn bỏ snapshot cũ khi có event mới hơn, khóa thao tác lúc offline và dọn listener khi rời trang.

## Kiểm thử

Trong thư mục `client`:

```powershell
npm run build
npm run test:contracts
npm run test:exam:ui
node --test tests/rooms.test.cjs tests/history.test.cjs tests/history-ui.test.cjs tests/ipc.test.cjs tests/network.test.cjs
npm run test:exam:ui:electron
npm run test:exam:recovery:electron
```

- Regression Node: mất phản hồi sau khi tạo, IPC lỗi, lỗi dựng phản hồi sau COMMIT, không phát lại START, phân trang và bài mới đã kết thúc, lỗi đọc giữ khóa, đổi tài khoản/máy chủ, đổi tài khoản trong preflight; hàng đợi/hủy tải/cleanup URL; thử lại snapshot ban đầu của màn thi và kết quả phòng; Main đóng socket cũ trước khi đối chiếu.
- Regression Electron mới: chạy renderer build và live adapter với IPC fixture có kiểm soát; khóa tạo lại, tìm và mở bài đã tạo mà không gọi START lần hai, thử lại snapshot lỗi không cần event, chuyển nhanh bốn câu, bỏ lượt media chờ đã cũ và phát WAV của câu hiện tại.
- Suite Electron cũ tiếp tục kiểm 21 dạng câu, chọn/lưu/xóa đáp án, nộp bài, kết quả, phân trang và cách ly dữ liệu mẫu. Fixture không thay thế kiểm TLS/LAN với máy chủ thật.

Đã chạy đạt: build/TypeScript, contract 42 action/30 lỗi/8 event, 123 ca Node liên quan (gồm 13 ca mới) và cả hai suite Electron nêu trên. `git diff --check` sạch. Không sửa dữ liệu runtime hoặc file server.

## Độ trễ chuẩn bị đề trên WSL và ổ Windows

Server đặt `PRAGMA cache_size=-32768` (ngân sách page cache 32 MiB) và `PRAGMA temp_store=MEMORY` cho connection SQLite sau khi kiểm tra schema. Các view JSON dùng bảng/index tạm và đọc lại nhiều trang kho; giữ dữ liệu làm việc trong RAM giảm I/O qua `/mnt/c`. Không đổi journal, synchronous, schema hay quy tắc kiểm tra snapshot. Bảng tạm có thể dùng thêm RAM ngoài page cache; đây không phải giới hạn tổng bộ nhớ tiến trình.

Phép đo local dùng cùng binary, hai bản backup của DB 9.961 nhóm, cấu hình N5/10 câu mức 1; không sửa DB người dùng. Trước cấu hình bộ nhớ, `START_PRACTICE` trên ổ Windows mất 12,988 giây (filesystem Linux 1,754 giây). Sau cấu hình bộ nhớ, bản sao trên ổ Windows: `START_PRACTICE` 1,929 giây, `CREATE_ROOM` 0,431 giây, `START_ROOM` 1,256 giây. Đây là số đo từng lượt, không phải cam kết độ trễ p95; chưa đo nhiều client đồng thời trong lượt này. Cần restart server và mở lại client sau build để áp dụng.

## Phục hồi khi giao diện không render được

Root React có `RenderErrorBoundary` để lỗi render hoặc lỗi tải lazy module không làm trắng toàn bộ cửa sổ. Hiển thị nút tải lại giữ nguyên route; dữ liệu đã lưu được đọc lại từ server, lựa chọn chưa lưu có thể mất. Một trường hợp đã tái hiện là module `examPage-*.js` không còn tải được sau rebuild khi client cũ vẫn mở. Chưa có console của cửa sổ người dùng để khẳng định đó là nguyên nhân của mọi màn trắng.

`npm run test:render:recovery:electron` chặn module màn thi trong Electron, xác minh màn lỗi hiện ra, bỏ chặn rồi bấm tải lại và xác minh đúng trang luyện tập render câu hỏi. Cần mở lại client để nạp root boundary mới; server không cần restart cho thay đổi giao diện này.
