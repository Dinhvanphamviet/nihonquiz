# Môi trường phát triển T00

## Upload media trong bộ soạn tự gắn vào nội dung

Trong hộp chọn media của bộ soạn, upload thành công gọi ngay callback chọn với metadata vừa nhận, gắn tệp vào đúng vị trí đang thêm (ảnh/audio của câu, lựa chọn hoặc ngữ liệu) và đóng hộp chọn theo luồng sẵn có. Không cần tải lại danh sách rồi chọn tệp thêm lần nữa. Tệp chỉ được gắn sau khi upload hoàn tất; lỗi/hủy/không đọc được tệp không gắn nội dung và không báo thành công. Tại trang Kho media độc lập, upload vẫn cập nhật danh sách như trước. Không đổi DB, protocol, Main/IPC hoặc server.

Regression `client/tests/bank-upload.test.cjs` chạy handler file-change thật của `AssetsPanel` với hooks/IPC fixture: ảnh/audio tự chọn đúng metadata, chờ hoàn tất và chỉ gọi một lần, lỗi/hủy, sai loại/tệp trống/lỗi đọc, giữ hành vi kho độc lập và chọn tệp đã có. Chạy bằng `npm run test:bank`; kiểm tra build bằng `npm run build`. Đây là regression component/Node, không thay thế nghiệm thu Electron/TLS trên máy thật.

Kết quả: `npm run test:bank` PASS 37 test (gồm 8 regression mới); `npm run build` và TypeScript PASS. Ba ca tự gắn/chờ upload thất bại trên code trước sửa và đạt sau sửa.

## Chính sách mật khẩu đăng ký

Đăng ký yêu cầu ít nhất 9 ký tự Unicode, có số `0–9` và ký hiệu ASCII như `!`, `@`, `#`, `_`; tối đa 128 byte UTF-8, không trim. Form hiển thị hướng dẫn cạnh ô mật khẩu và lỗi theo điều kiện còn thiếu. `shared/passwordPolicy.ts` dùng chung cho Renderer và Main/IPC; server kiểm tra tại protocol và trực tiếp tại `auth_register` trước khi băm hoặc mở transaction. API băm/xác minh và kiểm tra `LOGIN` giữ quy tắc cũ 8–128 byte để tài khoản đã có tiếp tục đăng nhập; không sửa DB runtime, schema hoặc cấu trúc wire.

Hai phía dùng chung `server/tests/registration_password_cases.json` để kiểm tra biên 8/9 ký tự, Unicode nhiều byte/non-BMP, thiếu số/ký hiệu, khoảng trắng, NUL. Test bổ sung biên 128/129 byte, IPC bỏ qua UI, service từ chối không ghi DB và đăng nhập bằng hash tài khoản cũ. Chạy `npm run build`, `npm run test:contracts`, `npm run test:auth`, `npm run test:auth:ui`, `npm run test:protocol`, `npm run test:ipc`; WSL chạy `make -C server test-auth test-network`; sau build chạy `npm run test:auth:ui:electron`, `npm run test:auth:electron`, `npm run test:rooms:electron`. Các fixture đăng ký trước đây chưa có ký hiệu đã được cập nhật. Test dùng DB/userData tạm; tài khoản demo đang chạy không tự đổi mật khẩu.

Đã xác nhận build/TypeScript, contract, protocol và 98 test Node auth/UI/IPC/network PASS. Build server riêng bằng `make -C server BUILD_DIR=build/password-policy -j2 all test-auth test-network`: 16 nhóm test auth C và 25 ca TCP/TLS PASS, bao gồm chính sách đăng ký mới, không ghi DB khi mật khẩu yếu và đăng nhập tài khoản cũ. Electron `test:auth:electron` (IPC/Main/Preload, fake network) PASS.

Đã sửa hai giả định cũ của Electron fixture: chỉ đếm log `kind=request` để không tính trùng sự kiện phiên thành request; chờ hộp cài đặt tự đóng sau kết nối thay vì bấm nút đóng đã biến mất. `test:auth:ui:electron` và `test:rooms:electron` hỗ trợ biến `NIHONQUIZ_TEST_SERVER` là đường dẫn native/đường dẫn tương đối từ gốc repo, mặc định giữ binary cũ. Để dùng build riêng trên PowerShell tại `client`: `$env:NIHONQUIZ_TEST_SERVER='server/build/password-policy/nihonquiz-server'`, rồi chạy hai suite. Lượt chạy lại sau sửa fixture bị hết thời gian duyệt quyền ngoài sandbox, nên hai suite này vẫn cần xác nhận trước khi nghiệm thu Electron/TLS toàn luồng. Không ghi đè binary server demo hoặc dùng DB runtime.

## Skeleton khi tải giao diện và dữ liệu

`PageSkeleton` dùng chung cho các bố cục danh sách, form, làm bài, xem lại, kết quả, lịch sử và sảnh phòng. Khởi động/khôi phục đăng nhập dùng `AppShellSkeleton`; lazy route và dữ liệu lần đầu dùng skeleton tương ứng. Không có thời gian chờ tối thiểu hoặc timer trì hoãn hiển thị: nguồn tải xong thì hiển thị ngay. Skeleton tắt animation khi người dùng chọn giảm chuyển động.

Danh sách phòng và kết quả đã tải được giữ khi cập nhật; lỗi tải lại không che kết quả đã xác thực. Khi đổi tài khoản hoặc ngữ cảnh kết quả, dữ liệu cũ vẫn được xóa theo guard hiện có. Chuyển câu đã có dữ liệu không hiện loading toàn trang; ảnh/audio đang tải có skeleton riêng trong vùng media. Bỏ timer 150 ms và lớp phủ loading của danh sách phòng. Không đổi DB/protocol hoặc nghiệp vụ server.

Kiểm tra: `npm run build`, `npm run test:contracts`; Node suites `exam-ui`, `exam-recovery`, `room-results`, `rooms`, `history-ui`; Electron `test:skeleton:electron`, `test:exam:ui:electron`, `test:exam:recovery:electron`, `test:rooms:electron`, `test:history:ui:electron`. Test skeleton giữ module chưa sẵn sàng để kiểm tra fallback, sau đó giải phóng và xác nhận dữ liệu hiện ngay, chuyển câu đã tải không hiện skeleton, bố cục vừa màn 1024/1440 px. Test dùng userData/DB tạm, không đổi DB runtime.

## Seed kho gọn: mặc định 50 câu mỗi dạng

`python3 -B server/sql/seed_mock_bank.py server/data/nihonquiz.sqlite --media-root server/data/media` chỉ bù phần thiếu để mỗi dạng có 50 câu, tính cả câu cũ/tự nhập/đang tắt. DB rỗng có 1.050 câu thuộc 21 dạng; DB đã đủ 50 không tăng khi chạy lại dù nhãn seed bị khuyết sau khi giảm kho. Không xóa dạng đã vượt giới hạn, không sửa tài khoản/lịch sử/snapshot. `--groups-per-cell 24` vẫn có cho test tải chủ động; các số 9.960 nhóm/13.140 câu ở những mục nghiệm thu cũ bên dưới là quy mô test lớn, không còn là mặc định seed. Xem [hướng dẫn SQL](../server/sql/README.md#seed-kho-mock-rộng-vào-db-đang-dùng) và test `python3 -B -m unittest discover -s server/sql -p 'test_seed_mock_bank.py' -v`.

## Sửa lỗi khôi phục luyện tập/làm bài sau PR #47

Xem [bàn giao đối chiếu lượt tạo, hàng đợi media và thử lại snapshot IPC](exam-flow-recovery.md) cho nhánh `fix/practice-exam-recovery`, các test hồi quy và giới hạn khôi phục khi đóng ứng dụng. Luồng thật đã nối Main/IPC/Preload/liveAdapter; các mục bàn giao UI cũ bên dưới mô tả thời điểm trước khi tích hợp.

## Server practice T11 dùng chung lõi phòng/thi

START_PRACTICE đã có repository/service/handler và route trên nhánh `feat/practice-server`. Xem [bàn giao server, helper tái sử dụng và kiểm thử](practice-server-handover.md). Main/IPC/Preload/liveAdapter của player chưa nối. Không sửa schema/wire hoặc viết lại selector/chấm điểm của Quân.


## UI luyện tập, làm bài và kết quả — bàn giao frontend

Nhánh `feat/practice-exam-results-ui` chuyển các màn còn thiếu từ `NihonQuiz-FE-Prototype`. **Đã nối thật: tạo/vào/sảnh/bắt đầu/đóng phòng. Chưa nối: player, lưu/nộp, kết quả cá nhân/phòng và luyện tập; START_PRACTICE phía C đã được triển khai trên feat/practice-server.** Checklist triển khai theo thứ tự ở đầu tài liệu bàn giao. Xem [bàn giao UI và đầu nối adapter](exam-ui-handover.md) để biết routes, bản mẫu, lệnh kiểm thử và phần Main/IPC/TLS cần người tích hợp nối tiếp. Bản mẫu có nhãn rõ, không gọi API bài thi thật, không ghi DB. Các mục T11/T14/T15.2 end-to-end chưa được đánh dấu hoàn tất theo thay đổi UI này.


## Kiểm tra toàn nhánh trước commit/push

Đã sửa hai lỗi test phát hiện khi chạy lại toàn nhánh: `interfaces_test.c` cập nhật 42 action/13 bank handler sau khi bỏ hai API ghi chủ đề, giữ nguyên 29 core handler và 19 handler Quân; test khởi tạo DB dùng `contextlib.closing` để đóng SQLite trước khi dọn thư mục tạm trên Windows. Không đổi hành vi runtime trong hai sửa này.

Kết quả: contract client 42 action PASS; 17 test IPC/protocol PASS; 29 test SQL/catalog/seed trên Windows PASS; `make -C server -j2 all test test-bank-admin-network` PASS (toàn bộ unit C và 6 admin network cases); `make -C server test-network` PASS (21 ca TCP/TLS). Các kiểm tra UI/build/70 model/render và Electron đã ghi ở mục bàn giao tương ứng. `git diff --check` sạch. DB/media runtime, log và khóa không nằm trong danh sách file mới chờ commit. Các thay đổi vẫn ở working tree trên `feat/t09-bank-admin-integration`; cần commit cả source/test/docs/assets mẫu trước khi push.

Đã bỏ nhắc thường trực “Đã dùng trong đề thi/Chỉnh sửa sẽ tạo bản mới” ở danh sách và trang soạn; cơ chế lưu phiên bản và snapshot giữ nguyên.

## Bàn giao đọc ngắn trực tiếp và hàng phân loại bốn cột

Đọc ngắn dùng cùng thứ tự form đơn: **Trình độ – Chủ đề – Dạng – Độ khó ở đầu → Đoạn đọc → Câu hỏi → Lựa chọn/đáp án**. Bỏ hoàn toàn khối Đoạn đọc dùng chung và các nút thêm đoạn/ảnh tài liệu chung ở form đọc ngắn một câu; ô đoạn đọc được hiển thị ngay, không yêu cầu thêm ngữ liệu trước khi gõ. Không thêm câu hỏi dùng chung cho đoạn ngắn mới.

`ShortReadingPassage` giữ payload stimulus hiện có để tương thích DB/protocol. Ô rỗng chỉ là trạng thái hiển thị, không tự ghi dữ liệu khi mở form. Lần nhập đầu tạo stimulus đầu; sửa tiếp giữ label, vị trí, media và toàn bộ stimulus cũ khác. Câu ngắn cũ có nhiều ngữ liệu vẫn được giữ đầy đủ với nhãn Đoạn đọc 1/2; không flatten/chia/xóa tài liệu. Nhóm cũ nhiều câu tiếp tục được bảo toàn.

Tất cả dạng đọc ưu tiên văn bản: ô chữ đứng trước ảnh ở đoạn đọc, câu hỏi và lựa chọn. Ảnh chưa gắn chỉ hiện nút tùy chọn nhỏ bên dưới ô chữ; ảnh đã có giữ đầy đủ xem/thay/bỏ. Bài đọc nhóm đặt Thêm đoạn đọc trước Thêm ảnh và dùng nút chính cho thao tác thêm chữ. Tìm thông tin giữ bảng chỉnh trực tiếp. Audio và tranh nghe giữ thứ tự đúng chính sách cũ.

Phân loại luôn ở phía trên ngữ liệu. Form nhóm đồng nhất có **Trình độ – Chủ đề – Dạng – Độ khó nhóm** cùng một grid bốn cột ở màn desktop; không đặt độ khó nhóm ở hàng riêng. Nhóm cũ khác phân loại hiển thị bộ chọn của câu hiện tại cùng độ khó nhóm ở cột thứ tư. Độ khó từng câu của nhóm vẫn nằm trong câu tương ứng. Tablet/điện thoại được phép xuống hai/một cột để tránh tràn ngang.

Đã thêm regression Electron `test:bank:reading:electron`: form đọc ngắn không còn shared controls, thứ tự metadata/đoạn/câu/đáp án, ưu tiên chữ trước ảnh, focus thiếu đoạn, sửa chữ giữ ảnh/target/ruby/label/dữ liệu cũ, save/F5 và màn hẹp. Suite `test:bank:authoring` đo vị trí bốn dropdown trên đủ 21 dạng bằng bounding box; các control phải cùng hàng ở viewport desktop. Test đổi dạng cũng dùng ô đoạn đọc trực tiếp. Chỉ Renderer/tests/docs/scripts, giữ schema/protocol/Main/net/server/phần Quân và không seed DB người dùng.

Kết quả lượt sửa này: build/typecheck và **70 test model/render/Main/media PASS**; ba suite Electron `test:bank:reading:electron`, `test:bank:authoring`, `test:bank:new-type:electron` đều PASS. Đã xác nhận trực quan form đọc ngắn và đo bốn dropdown cùng hàng trên cả 21 dạng ở viewport desktop. Ca đọc giữ đủ đoạn cũ/ảnh/ruby/ID/target/đáp án/độ khó qua sửa/lưu/F5; màn hẹp không tràn ngang. Không đổi dữ liệu runtime của người dùng.

## Bàn giao một nút tạo và tự chọn form theo dạng

Trang kho chỉ còn **Thêm câu hỏi**. Trước khi chọn dạng, tiêu đề là Thêm câu hỏi; sau Trình độ → Chủ đề → Dạng, tự hiện form câu đơn hoặc nhóm. Quy tắc 21 dạng đầy đủ tại [bank-authoring-units.md](bank-authoring-units.md); mục này thay thế các ghi chú mặc định sáu dạng nghe đơn hoặc mọi bài đọc nhóm phía dưới.

Theo yêu cầu chốt: **đọc ngắn là đơn; đọc vừa, đọc dài và tra cứu thông tin là nhóm**. Đọc dài có sẵn tại N3/N1 trong catalog nên không hiện ở N5; không sửa tập cấp hợp lệ. Ngữ pháp văn bản và nghe tổng hợp dùng nhóm. Các dạng khác mặc định đơn; đọc tổng hợp A/B và hiểu chủ đề có nút thêm câu dùng chung nếu cần, khi đó chuyển sang nhóm. Nhóm cũ nhiều câu giữ nguyên, kể cả loại hiện mặc định đơn; không bổ sung câu mới cho các loại độc lập.

Đọc một câu vẫn có khối ngữ liệu cần thiết; A/B vẫn đủ hai văn bản. Năm dạng nghe độc lập có audio/tranh riêng, không có audio chung/thêm câu/độ khó nhóm. Form nhóm có metadata chung, độ khó nhóm, ngữ liệu/audio chung và các câu. Một nhóm có thể có một câu; lựa chọn form theo loại không áp đặt tối thiểu hai câu.

`authoringMode.ts` tách bố cục soạn khỏi selection_unit của bộ ghép đề. Không đổi DB/schema/protocol/Main/net/server hoặc phần Quân. Các record đọc/nghe đơn giữ payload aggregate một câu; đồng bộ độ khó khi người soạn đổi, bảo toàn dữ liệu/độ khó/media cũ khi chỉ mở/lưu lại. Legacy URL tạo nhóm vẫn được giữ để tương thích, màn danh sách chỉ có một điểm tạo mới.

Regression: `npm run build`, các suite unit ngân hàng/model/render; sau build chạy `test:bank:mode:electron`, `test:bank:listening:electron`, `test:bank:authoring`, `test:bank:electron`. Có kiểm một nút, tự chuyển đơn/nhóm, đọc ngắn không thêm câu chung, đoạn dài chỉ N3/N1, đọc A/B một câu, nghe tổng hợp hai câu/một audio, nháp/sử dụng/F5 và nhóm cũ. SQLite/media/userData kiểm thử dùng thư mục tạm; không seed dữ liệu người dùng.

Kết quả bản cuối: build/typecheck và **70 test model/render/Main/media PASS**. Năm suite Electron `test:bank:mode:electron`, `test:bank:listening:electron`, `test:bank:authoring`, `test:bank:electron`, `test:bank:groups:electron` đều PASS. Suite mode kiểm trực tiếp menu N5 không có Đoạn dài, N3/N1 chọn được Đoạn dài và mở nhóm; Đoạn vừa/Tra cứu nhóm; Đoạn ngắn đơn không có nút thêm câu chung. Có hồi quy đủ 21 dạng, dữ liệu cũ, nháp/sử dụng/F5, media, quyền/IPC và phân trang. Test không sửa DB/media người dùng.

## Bàn giao soạn nghe từng câu

Theo lựa chọn mới nhất, cả sáu dạng nghe được soạn riêng từng câu. Form một câu nghe chỉ có Trình độ → Chủ đề → Dạng, độ khó câu, audio, tranh/ảnh khi dạng hỗ trợ, lựa chọn và đáp án. Không có khối phân loại nhóm/độ khó nhóm, audio chung hoặc nút thêm câu trong form nghe mới. Áp dụng cả khi vào từ Thêm câu đơn và Thêm nhóm câu hỏi; lưu/F5 vẫn giữ bố cục Câu nghe. Hướng dẫn và lời thoại vẫn là mục tùy chọn, preview mở modal.

Audio mới gắn vào prompt của câu. Phương án số/chữ/ảnh và số lượng 3/4 lựa chọn vẫn theo catalog/policy. Lưu nháp cho phép thiếu audio; Lưu và sử dụng báo thiếu audio/tranh tại chính phần câu hỏi và đưa focus tới đó, không mở nhầm mục hướng dẫn.

Giữ nguyên schema/protocol và selection_unit trong catalog: mỗi nội dung nghe mới là aggregate hiện có chứa đúng một câu. Khi chưa có độ khó aggregate, model lấy từ độ khó câu để tương thích readiness/chọn đề. Khi người soạn sửa độ khó câu nghe đơn, hai giá trị đồng bộ. Giá trị aggregate khác độ khó câu trong bản ghi cũ không bị đổi chỉ vì mở hoặc lưu lại.

Nhóm nghe cũ nhiều câu vẫn mở/sửa đủ mọi câu và audio chung; không tự tách bản ghi, cắt/ghép audio, chuyển vị trí media hoặc xóa câu. Bản ghi nghe một câu có ngữ liệu cũ giữ mục Ngữ liệu đang gắn riêng. Danh sách và bộ lọc entry_kind tiếp tục theo catalog; nhãn Câu nghe là bố cục soạn, không đổi phân loại server. Các phần bàn giao audio chung cho form mới ở dưới được thay thế bởi mục này.

Regression: `npm run build`, `npm run test:bank:groups` (thêm hai ca bảo toàn aggregate/độ khó), `npm run test:bank:listening:electron` (đủ 6 dạng, hai đường tạo, nháp/sử dụng/F5, focus thiếu audio/tranh, độ khó, nhóm cũ) và `npm run test:bank:authoring` (21 dạng/media/bảng). Dữ liệu test dùng DB/media/userData tạm. Chỉ Renderer/model/tests/docs và scripts test; không đổi Main/net/server, DB/protocol hoặc phần Quân, không seed DB người dùng.

## Bàn giao bốn mẫu nhóm còn lại

Đã hoàn thiện đợt UX tối giản cho **ngữ pháp trong văn bản, đọc hiểu, nghe có chữ/ảnh và nghe chọn số**, nối tiếp mẫu text và ★. Mục này là trạng thái hiện tại; các phần định dạng/nâng cao và luồng lưu cũ phía dưới là lịch sử bàn giao.

Nhóm đồng nhất chọn Trình độ → Chủ đề → Dạng một lần ở đầu form; các câu con chỉ nhập độ khó, câu hỏi, lựa chọn và đáp án. Câu mới kế thừa phân loại. Nhóm cũ khác phân loại vẫn có metadata từng câu, không tự sửa dữ liệu khi mở. Không xóa được câu cuối khiến form mất chỗ chọn phân loại. Đổi dạng của **nhóm mới dùng phân loại chung** có nội dung cần xác nhận và bắt đầu nhóm trống một câu; bản ghi đã có ID tiếp tục giữ nội dung/luồng version. Nhóm cũ không đồng nhất vẫn đổi từng câu.

- Ngữ pháp trong văn bản: **Chèn ô trống** ngay trong đoạn. Tự liên kết câu chưa có target hoặc tạo câu mới đúng mẫu catalog, không sao chép đáp án của câu trước. Bấm Ô trống N chọn câu tương ứng. Xóa ô/đoạn bỏ đúng target liên quan, giữ câu và các lựa chọn để lưu nháp/sửa tiếp.
- Đọc: đoạn dài dùng hết chiều ngang; tổng hợp nhiều văn bản có A/B; tìm thông tin có bảng nhập trực tiếp từng ô. Ảnh tài liệu chọn/tải tại chỗ. Không có preview cạnh form.
- Nghe: audio chung/riêng, ảnh câu/ảnh lựa chọn/tranh tình huống có nút trực tiếp. Phần chữ kèm audio dùng chung có thể thu gọn nếu trống. Nghe chọn số hiển thị radio 3/4 số theo catalog; nghe tổng hợp vẫn hỗ trợ câu có nội dung và câu chỉ số trong cùng nhóm, xác nhận trước khi bỏ chữ/ảnh.

Mọi mẫu dùng **Lưu nháp / Lưu và sử dụng** ở cuối trang, thay switch và nút lưu chung trên header. Nháp cho phép thiếu nội dung nhưng phải hợp lệ về cấu trúc/phân loại/tham chiếu. Sử dụng kiểm tra ngữ liệu thật, câu hỏi đọc, lựa chọn có nội dung/số lượng, audio/tranh/ô trống và độ khó nhóm khi selection_unit=group. Lỗi nằm cạnh trường và đưa focus đến đúng câu/trường; không gửi write khi thiếu.

Không thêm furigana hay cây định dạng vào luồng nhập mới. `ManagedTextInput` chỉ chỉnh đoạn text liên tục, giữ nguyên node ảnh/audio/bảng, vị trí và cấu trúc bao quanh. Nội dung cũ phức tạp có **Sửa nội dung cũ** thu gọn; không flatten hoặc tự cắt lựa chọn dư. Câu đơn/nghe có media cũ vẫn sửa và lưu được.

Phạm vi lượt này: Renderer/model/tests/docs và scripts test trong package.json; **không thay DB/schema/protocol/Main/net/server hay phần Quân**, không sửa/seed DB/media người dùng. Các thay đổi backend/protocol đã có trên nhánh thuộc những lượt trước.

Kiểm tra trong `client`: `npm run build`, `npm run test:bank:groups` (8 ca model mới); `npm run test:bank:groups:electron`, `npm run test:bank:authoring` sau build. Các suite model/render/media liên quan có 67 ca. Suite Electron dùng C server TLS, SQLite/media và userData tạm. F5 client dev để nạp Renderer; không cần migrate/seed/rebuild server cho phần UI này. Kế hoạch hiện tại tại [bank-authoring-ux-plan.md](bank-authoring-ux-plan.md).

Kết quả xác nhận: build/typecheck và 67 ca model/render/Main/media liên quan đều PASS. Sáu suite Electron `test:bank:groups:electron`, `test:bank:authoring` (đủ 21 dạng), `test:bank:classification`, `test:bank:new-type:electron`, `test:bank:instructions`, `test:bank:electron` đều PASS. Suite nhóm còn kiểm nhóm cũ khác phân loại không bị hợp nhất, hủy/chấp nhận reset nhóm mới và không ghi ngầm. Suite tổng thể dùng rõ Lưu nháp cho fixture nháp, giữ các kiểm tra phiên bản/snapshot, phân trang, quyền và IPC sender. Đáp án nghe chỉ số dùng radio + số gọn, giữ nhãn truy cập và đáp án đúng; kiểm render 3/4 số đã qua.

## Bàn giao nội dung tối giản, không furigana

Yêu cầu mới nhất thay thế phần định dạng của các phiên bản trước: form text/câu đơn ★ **không còn Định dạng và sắp xếp**, tab định dạng hay công cụ thêm/sửa cách đọc. Người soạn nhập câu hỏi/đầu-cuối câu, các lựa chọn và chọn đáp án đúng; giữ nút đánh dấu từ/chèn ô trống/chọn vị trí ★ khi dạng cần. Hướng dẫn tùy chọn cũng là ô nhập ngắn, không có nút định dạng. Các mục bàn giao định dạng ở dưới là mô tả phiên bản cũ, không còn là UI hiện tại.

Không tạo mới ruby/furigana trong kho: bỏ nút Thêm cách đọc, mục Chú thích cách đọc trong menu node và hai component QuestionFormatting/DocumentFormatting. ContentView hiển thị ruby cũ bằng chữ gốc như văn bản thường, không render ruby/rt. Khi sửa chữ gốc, giữ reading đã lưu và các ID/target/markup xung quanh; không migrate/flatten/xóa dữ liệu ruby trong DB hoặc protocol.

`SimpleContentInput` dùng textarea cho cấu trúc đơn giản. Chỉ tài liệu cũ phức tạp (bảng/media/nhiều paragraph…) có mục nhỏ **Sửa nội dung cũ**; editor này chỉ mount khi mở, không phải panel nâng cao thường trực. Node ruby cũ chỉ có ô sửa chữ gốc; không có ô cách đọc hoặc menu tạo ruby. Lựa chọn dư/cách hiển thị cũ giữ nguyên; nút dùng đúng số lựa chọn chỉ hiện khi lệch mẫu, xác nhận trước khi bỏ nội dung dư. Luồng lưu nháp/sử dụng, đổi dạng mới có xác nhận, target và phiên bản/snapshot không đổi.

Đọc/nghe giữ các nút ảnh/audio/bảng đúng vị trí; chỉ bỏ furigana khỏi công cụ nhập chung. Không thay DB/schema/protocol/Main/net/server/phần Quân và không seed DB người dùng.

Kiểm tra trong `client`: `npm run build`, `npm run test:bank`, `npm run test:bank:formatting` (bây giờ kiểm UI không có furigana, chữ gốc/reading cũ được bảo toàn và preview ★ liền dòng), các test simple-text/composition/new-type/preview. Suite Electron `test:bank:composition:electron`, `test:bank:simple-text:electron`, `test:bank:instructions`, `test:bank:authoring`, `test:bank:electron` được cập nhật để kiểm form không có control định dạng, không tạo cách đọc mới, vẫn giữ bảng/media/nội dung cũ khi sửa/lưu/F5. Test picker hướng dẫn dùng fixture ảnh cũ, không phụ thuộc menu định dạng đã bỏ. F5 client dev để nạp renderer.

Kết quả lượt này: build/typecheck, 59 test model/render/Main/media (29 bank + 8 simple-text + 9 composition + 4 new-type + 5 minimal render + 4 preview) và năm suite Electron composition/simple-text/instructions/authoring đủ 21 dạng/ngân hàng tổng thể đều PASS. DB/media/userData của test là dữ liệu tạm.

## Bàn giao đổi dạng khi tạo mới

Trong form **chưa lưu lần đầu** (`groupId` chưa có), chọn dạng khác sẽ bắt đầu lại nội dung theo mẫu mới. Nếu đã nhập câu/lựa chọn/hướng dẫn/ngữ liệu, UI hỏi **Đổi dạng câu hỏi?** với **Ở lại** và **Đổi dạng và xóa nội dung**. Hủy hoặc Escape giữ nguyên dạng, nội dung và đáp án; không dùng hộp native. Form trống đổi ngay, không hỏi. Thao tác này không gửi write tới server.

Sau xác nhận: xóa prompt/ảnh/audio/mark/slot/target và nội dung lựa chọn, đặt đáp án về lựa chọn 1, tạo đúng số/cách hiển thị lựa chọn theo catalog/policy của dạng mới. Với aggregate mới chỉ có một câu, đồng thời xóa hướng dẫn/stimuli/transcript/độ khó nhóm và đưa nhóm về nháp; giữ trình độ/chủ đề/độ khó câu đang chọn. Với nhóm mới nhiều câu, chỉ reset câu hiện tại, giữ các câu khác và tài liệu chung. Mẫu ★ tự tạo slot mới sau reset; tab định dạng và hướng dẫn cũng được đóng để không mang trạng thái từ mẫu trước.

Đây là thay đổi cho form tạo mới, không tự xóa nội dung của bản ghi đã lưu. Sửa dạng của bản ghi có ID vẫn đi theo luồng edit không phá nội dung và Save/version/snapshot hiện có. Đổi cấp/chủ đề riêng chưa xóa nội dung; việc reset xảy ra khi người dùng chọn dạng ở dropdown, bao gồm chọn dạng sau khi cấp/chủ đề làm mã dạng cũ mất hiệu lực. Các quy tắc giữ nội dung khi đổi dạng trong mục bàn giao trước chỉ còn áp dụng cho bản ghi đã lưu.

`newQuestionType.ts` quản lý phát hiện nội dung/reset thuần; `GroupEditorPage` quản lý confirm, kiểm snapshot trang/câu để bỏ kết quả xác nhận đến muộn sau chuyển trang, và remount bộ soạn. Chỉ renderer/tests/docs, giữ DB/schema/protocol/Main/net/server/phần Quân; không xóa file media đã upload khỏi kho.

Kiểm tra: `npm run test:bank:new-type` (typecheck + 4 test model); sau `npm run build`, chạy `test:bank:new-type:electron`, `test:bank:classification`, `test:bank:instructions`. Suite mới kiểm cancel/Escape, xóa và khởi tạo mẫu trống, metadata giữ, reset bộ soạn cùng family, xóa đoạn đọc dùng chung của aggregate một câu, không ghi ngầm, bản ghi đã lưu giữ nguyên trong DB/F5. Suite phân loại/hướng dẫn được cập nhật để xác nhận theo hành vi mới. F5 client dev để nạp renderer.

Kết quả lượt này: build/typecheck, 4 test mới + 29 test ngân hàng/Main và ba suite Electron new-type/classification/instructions đều PASS; các suite dùng DB/media/userData tạm.

## Bàn giao định dạng và preview câu hỏi

Nhãn giao diện mẫu ★ dùng **Các lựa chọn**, **Lựa chọn 1–4** và **Chọn lựa chọn đúng tại ★**, đồng bộ placeholder/tab/thông báo lỗi/xác nhận phương án dư. Tên dạng trong catalog tiếp tục theo README; không đổi dữ liệu hay protocol.

Theo yêu cầu mới nhất, **Định dạng và sắp xếp** thay nhãn “Nâng cao” ở mẫu text/★. Bộ chọn tab ngắn (Câu hỏi hoặc Đầu câu/Cuối câu, Phương án A…/Mảnh 1…) chỉ mở một phần nội dung tại một thời điểm. Mảnh/phương án đang chọn có Đưa lên/Đưa xuống; đáp án đúng vẫn đi theo nội dung. Không bung tất cả editor cây và menu dài lặp dưới từng phương án.

`QuestionFormatting` điều phối tab, hỗ trợ phím trái/phải/Home/End. `DocumentFormatting` có textarea thường, chọn chữ → Thêm cách đọc → nhập kana → Áp dụng; sửa/bỏ cách đọc đã có trực tiếp. Ruby mới không đè lên blank/mark/ruby cũ; giữ ID/target và các nội dung xung quanh. Text custom vẫn có nút thêm ảnh/audio phù hợp; không đổi khả năng của các dạng đọc/nghe. Editor cây giữ trong disclosure **Chỉnh sửa bố cục nội dung cũ**, chỉ mount khi mở; phục vụ bảng/media/cấu trúc cũ mà không flatten. Menu của editor này hiển thị nhãn ngắn **Loại nội dung**, aria-label vẫn phân biệt từng trường.

Preview `sentence_composition` render paragraph chỉ chứa bốn slot thành span inline: đầu câu – bốn slot – cuối câu cùng một dòng nếu đủ chỗ, không đổi JSON để sửa hiển thị. Ngắt dòng do người soạn nhập và paragraph thật vẫn giữ nguyên; bảng/media và render các dạng khác không bị ép về một dòng. `GroupPreview` chỉ áp chế độ này cho prompt của sentence_composition, không cho ngữ liệu hay lựa chọn.

Đã bỏ nút chuyển nhóm/đơn ở cuối trang. Câu đơn mới vẫn chỉ có hướng dẫn tùy chọn; ngữ liệu/transcript cũ giữ mục riêng. Giữ DB/schema/protocol/Main/net/server và phần Quân, không seed DB người dùng.

Regression: `npm run test:bank:formatting` (5 test ruby/render), cùng `test:bank:simple-text`, `test:bank:composition`, `test:bank:preview` và `test:bank`. Sau `npm run build`, chạy các suite Electron `test:bank:composition:electron`, `test:bank:simple-text:electron`, `test:bank:instructions`, `test:bank:electron`. Ca Electron ★ đo tọa độ text đầu/cuối trong modal để xác nhận cùng dòng, kiểm ngắt dòng thật, thêm reading qua UI/lưu/F5, tab chỉ mở một editor, reorder giữ đáp án và các dữ liệu cũ. Artifact: `client/out/bank-formatting.png`, `client/out/bank-composition-inline-preview.png`. F5 client dev để nạp renderer.

Kết quả kiểm tra bản này: build/typecheck, 55 test model/render/Main/media (29 ngân hàng + 8 simple-text + 9 composition + 5 formatting + 4 preview) và năm suite Electron composition, simple-text, instructions, authoring đủ 21 dạng, ngân hàng tổng thể đều PASS. Dữ liệu test nằm trong DB/media/userData tạm; không sửa DB người dùng.

## Bàn giao hướng dẫn, ngữ liệu và chuyển nhóm

Câu đơn mới chỉ có mục **Hướng dẫn làm bài (tùy chọn)** thu gọn, với một textarea khi mở. Không còn khối “Thông tin bổ sung và tuỳ chọn nâng cao”, menu thêm node/ô trống hoặc ngữ liệu chung rỗng nằm trong mục này. Nút **Định dạng hướng dẫn** mở editor đầy đủ khi cần; nội dung cũ có ruby/đánh dấu/bảng/ảnh/audio được giữ nguyên và có thể sửa qua đây. Có nhãn “Đã có nội dung” trên hướng dẫn đã nhập.

Ngữ liệu mới được thêm khi soạn nhóm. Nếu câu đơn theo catalog đã có `stimuli`, UI hiển thị mục riêng **Ngữ liệu đang gắn (N)** để xem/sửa dữ liệu cũ; không tự xóa hoặc chuyển ngữ liệu vào prompt/hướng dẫn. Mục này không có nút tạo thêm ngữ liệu chung; chuyển sang form nhóm để thêm. `SharedMaterialsEditor` giữ hành vi mặc định đầy đủ ở form nhóm. Lời thoại tách thành mục riêng **Lời thoại (chỉ admin thấy)** cho bài nghe hoặc dữ liệu cũ có transcript; preview vẫn không hiển thị transcript.

Đã bỏ hoàn toàn thanh/nút **Chuyển thành nhóm câu hỏi / Dùng form câu đơn** theo yêu cầu mới nhất. Tạo câu đơn/nhóm từ danh sách hoặc chọn đúng dạng trong catalog; không có chuyển form thủ công ở cuối trang. Không đổi selection_unit, cấu trúc dữ liệu hoặc cách phân loại nhóm một câu. Các hướng dẫn chuyển form ở mục bàn giao cũ bên dưới chỉ mô tả phiên bản trước.

`QuestionInstructions` dùng `SimpleContentInput` cho đường nhập ngắn, `ContentEditor` chỉ mở khi yêu cầu định dạng. Nội dung cũ không bị flatten khi mở/đóng hoặc chuyển form. Với câu đơn chưa có stimuli, mục hướng dẫn vẫn giữ đích focus cho lỗi tham chiếu/ID toàn nhóm (`shared`), tránh mất vị trí điều hướng lỗi sau khi bỏ khối ngữ liệu rỗng.

Phạm vi lượt này: renderer/components, regression tests và tài liệu. Không đổi DB/schema, protocol, Main/Preload/IPC/net/server, không seed DB người dùng và không sửa phần của Quân.

Chạy trong `client`:

```bash
npm run test:bank
npm run test:bank:composition
npm run test:bank:simple-text
npm run build
npm run test:bank:instructions
npm run test:bank:authoring
npm run test:bank:electron
```

Suite mới `bank-instructions.cjs` kiểm UI → Preload/IPC/Main → C TLS/DB tạm: mặc định gọn, hướng dẫn nhập/lưu/F5, không còn nút chuyển form, focus khi trùng ID, ruby/mark/bảng/ảnh/audio cũ, stimuli/transcript/group difficulty và đáp án được giữ qua sửa/lưu/F5; preview không lộ transcript. Suite tổng thể được cập nhật đường mở định dạng hướng dẫn và vẫn kiểm media picker/hash, phiên bản/snapshot, phân trang và quyền. Helper click đợi trạng thái `:disabled` thực tế, kể cả khóa từ fieldset cha.

Nạp lại renderer bằng **F5** trong client đang chạy dev; không cần migrate/seed hoặc đổi cách chạy server. Artifact sau test: `client/out/bank-instructions-single.png`.

## Bàn giao mẫu sắp xếp câu ★

Phạm vi lượt này là renderer/model/tests/docs của `sentence_composition`. Giữ DB/schema, protocol, Main/Preload/IPC, net/server và phần Quân; không seed hoặc sửa DB người dùng. Không bổ sung bộ chọn/ghép/chấm đề hay thứ tự lời giải đầy đủ. UI lưu đúng bốn phương án và đáp án tại ★ theo hợp đồng hiện tại.

- Chọn Trình độ → Ngữ pháp → Sắp xếp câu, chọn mảnh tại ★. Form tự chuẩn bị một star/ba blank cho câu chưa có slot, bù các ô mảnh còn thiếu. Nhập **Đầu câu**, **Cuối câu** nếu có; bấm một trong bốn vị trí để chuyển sao; radio cạnh mỗi mảnh chọn đáp án tại ★. Hai phần đầu/cuối đều có thể rỗng.
- Mã slot/target do UI xử lý. Di chuyển sao giữ ID và các nội dung khác, cập nhật target. Nhãn dành riêng “★” bị bỏ khỏi blank để dữ liệu seed/cũ không hiện nhiều sao; nhãn tùy chỉnh khác được giữ. Không thay slot đã tồn tại, kể cả bố cục sai mẫu hoặc thiếu slot.
- `compositionParts` ghép lại đúng cấu trúc root/paragraph cũ sau khi sửa đầu/cuối. Dữ liệu có ruby/marked text giữ reading/ID. Table/media/nhiều đoạn được giữ và hiển thị tại chỗ; nội dung/bố cục không thể sửa an toàn bằng textarea mở qua **Nâng cao**. Cây prompt, nội dung giàu định dạng của các mảnh, đổi thứ tự và nút cắt mảnh dư nằm ở đây. Reorder đi theo mảnh đúng; không tự cắt phương án có sẵn; cắt có nội dung hoặc làm mất đáp án hiện tại phải xác nhận.
- Câu đơn ★ có **Lưu nháp / Lưu và sử dụng** cuối trang, thay switch/nút lưu chung trên header. Nháp cho phép mảnh chưa đủ và cấu trúc chưa sẵn sàng, nhưng vẫn phải đúng phân loại/chủ đề/tham chiếu/thứ tự. Sử dụng kiểm đúng bốn vị trí, một star, target, bốn mảnh có nội dung; lỗi hiển thị tại trường và focus tới chỗ cần sửa. Bố cục/header cuộn theo trang; xem trước vẫn chỉ mở modal.
- `SimpleContentInput` dùng chung cho mẫu text và ★, không đổi cách sửa text/ruby/mark hoặc fallback rich content của mẫu text. Các mẫu ngữ pháp đoạn văn/đọc/nghe giữ luồng hiện có.
- Xem trước dùng cùng bước chuẩn bị mẫu như khi lưu, nên câu ★ chưa nhập/chưa lưu cũng hiện đủ bốn vị trí, không lệch với form. Modal đóng mới trả focus về nút mở; test xác nhận chờ cả animation và phục hồi focus trước khi thực hiện thao tác kế tiếp.

Chạy trong `client`, với server test qua WSL và DB/media/userData tạm:

```bash
npm run test:bank:composition
npm run test:bank:simple-text
npm run test:bank
npm run build
npm run test:bank:composition:electron
npm run test:bank:simple-text:electron
npm run test:bank:authoring
```

Regression mới: 9 test model cho cấu trúc slot/root/paragraph, ruby/ID/label, nội dung giàu định dạng, câu sai mẫu, mảnh dư/chỉ hiện số, nháp/sử dụng và target. Suite Electron mới kiểm form tự tạo slot, đầu/cuối, F5, nháp/sử dụng, thiếu mảnh không gửi write và focus lỗi, bàn phím chọn ★, reorder/đổi dạng giữ dữ liệu, màn hình hẹp, lưu câu đã được dùng tạo phiên bản và giữ snapshot, dữ liệu seed/ruby/table/mảnh dư, hủy cắt nội dung và giữ bản nháp sai mẫu. Suite 21 dạng được cập nhật phần ★ theo form mới, giữ kiểm tra các family khác.

Chỉ cần **F5** client đang chạy `npm run dev` để nạp renderer mới; không cần migrate/seed lại DB hay khởi động lại server cho thay đổi UI này. Artifact sau test: `client/out/bank-composition.png`, `client/out/bank-composition-narrow.png`. Kế hoạch phần còn lại: [bank-authoring-ux-plan.md](bank-authoring-ux-plan.md).

Kết quả kiểm tra: build/typecheck, 9 test composition + 8 test simple-text + 29 test ngân hàng/Main đều PASS. Ba suite Electron composition (kể cả preview trước khi nhập/lưu), simple-text và authoring đủ 21 dạng đều PASS. Test chạy với DB/media/userData tạm; snapshot đề đã bắt đầu giữ nguyên sau khi sửa câu ★ tạo phiên bản mới.

## Bàn giao mẫu câu chữ thông thường

Phạm vi lượt này: `TextChoiceEditor` cho 7 dạng text trong catalog (đọc kanji, cách viết, cấu tạo từ, từ theo ngữ cảnh, diễn đạt tương đương, cách dùng từ, mẫu ngữ pháp), kèm fallback custom. Năm family khác giữ giao diện và luồng lưu đang có. Không sửa DB/schema, protocol, Main/IPC/net/server hoặc phần của Quân trong lượt này. Những thay đổi nền trên nhánh thuộc các lượt trước.

- Nhập câu hỏi và phương án A–D trực tiếp; radio nằm cạnh phương án. Tự thêm ô còn thiếu theo catalog; custom giữ số lượng linh hoạt. Không cắt lựa chọn cũ hoặc tự đổi lựa chọn chỉ hiện số thành chữ.
- Chọn chữ rồi bấm **Đánh dấu từ**, hoặc đặt con trỏ và bấm **Chèn ô trống** theo dạng. Tạo ID/target tự động; chọn/bỏ dấu bằng nhãn dễ đọc. Sau thao tác vẫn là textarea, không mở cây node.
- **Nâng cao** chứa định dạng, ruby, media cũ, liên kết và sắp xếp đáp án. Hủy thao tác cắt phương án dư giữ nguyên dữ liệu. Reorder đi theo đáp án đúng. Table/media/nhiều paragraph cũ được hiển thị tại chỗ, chỉ sửa cấu trúc khi mở Nâng cao; không flatten khi lưu.
- Câu đơn mẫu này dùng **Lưu nháp** / **Lưu và sử dụng** ở cuối form, thay switch và nút lưu chung. Nháp cho phép prompt/đáp án chưa đủ; sử dụng yêu cầu nội dung đầy đủ và số phương án theo catalog. Chủ đề/phân loại/thứ tự/ID và tham chiếu vẫn kiểm cả khi lưu nháp. Lỗi có thông báo tại trường, tóm tắt và focus tới trường lỗi.
- `simpleText.ts` xử lý roundtrip text, marked_text, ruby, blank, star, line_break và một paragraph; giữ ID/reading/wrapper, phần sửa bên ngoài dấu không làm giãn vùng đánh dấu. Cấu trúc không thể roundtrip an toàn dùng editor nâng cao. Header cuộn theo trang, preview chỉ mở modal.

Chạy trong `client` (server test dùng WSL như các suite ngân hàng):

```bash
npm run test:bank:simple-text
npm run test:bank
npm run build
npm run test:bank:simple-text:electron
npm run test:bank:authoring
npm run test:bank:electron
npm run test:bank:classification
```

Regression mới: 8 test model kiểm mọi khoảng sửa text qua mark/ruby, Unicode, token ô trống, giữ nội dung phức tạp/đáp án cũ, nháp và sử dụng. Suite Electron mới kiểm nhập/đánh dấu/chèn/bỏ dấu không mở cây, lưu/F5 qua C TLS, trạng thái nháp/sử dụng, thiếu phương án không gửi write, focus lỗi, reorder đáp án đúng, bảng/paragraph/target/ruby và phương án dư không bị mất, hủy cắt dữ liệu, màn hình hẹp. Dùng DB/media/userData tạm. SQLite CLI của harness đợi khóa tối đa 5 giây để tránh tranh chấp với read nền của renderer; không sửa cấu hình DB/server người dùng.

Sau cập nhật chỉ cần nạp lại renderer (`F5` trong client đang chạy `npm run dev`). Kế hoạch phần còn lại tại [bank-authoring-ux-plan.md](bank-authoring-ux-plan.md).

Kết quả kiểm tra lượt này: build/typecheck, 8 test model mẫu text, 29 test ngân hàng/Main và các suite Electron `simple-text`, `authoring` (đủ 21 dạng), `classification`, ngân hàng tổng thể đều PASS. Suite tổng thể vẫn kiểm phiên bản/snapshot, phân trang/bộ lọc, media, quyền và từ chối IPC sender lạ. Ảnh form tham khảo sau chạy test: `client/out/bank-simple-text.png` (artifact sinh tự động, không commit).

Dùng **Ubuntu WSL2 cho server C/SQLite** và **Node.js trên Windows cho client Electron**. Không dùng chung `node_modules` giữa Windows và WSL.

## 1. Cài thư viện server một lần

Trong terminal Ubuntu:

```bash
sudo apt update
sudo apt install build-essential pkg-config python3 sqlite3 libsqlite3-dev libjansson-dev libssl-dev libsodium-dev
```

Các thư viện đã chốt:

| Thư viện | Mục đích | Phiên bản tối thiểu |
| --- | --- | --- |
| SQLite | Đọc/ghi file DB | 3.38 |
| Jansson | Xử lý JSON trong C | 2.14 |
| OpenSSL | TLS client–server | 3.0 |
| libsodium | Băm mật khẩu Argon2id, tạo/hash token | 1.0.18 |

Makefile lấy cờ compile/link qua `pkg-config` và báo lỗi nếu thiếu thư viện. Wrapper JSON, password và TLS được viết trong các task tương ứng; T00 chỉ chuẩn bị dependency.

## 2. Tạo DB và chạy server

Chuyển tới thư mục gốc repo trong WSL, rồi chạy:

```bash
# Chỉ chạy lần đầu, khi chưa có file DB.
python3 server/sql/init_db.py

make -C server
make -C server run
```

DB nằm tại `server/data/nihonquiz.sqlite`. Script tạo DB từ chối ghi đè file cũ. Nếu đang có DB v5, nâng cấp theo [SQL README](../server/sql/README.md).

Server khởi tạo cấu hình, logger và kết nối DB v6. Khi kiểm tra khởi động thành công, chương trình hiện `NihonQuiz database ready` rồi thoát. [Cấu hình server và cách đọc log](../server/README.md#cấu-hình-server)

Muốn dùng file DB khác, truyền đường dẫn trực tiếp từ gốc repo:

```bash
./server/build/nihonquiz-server --db server/data/demo.sqlite
```

Kiểm tra DB khi cần:

```bash
python3 -B -m unittest discover -s server/sql -v
```

### Kiểm tra mạng TLS T04

Cần lệnh `openssl` và Python 3 trong WSL. Chạy từ thư mục gốc repo.

```sh
make -C server test-network
```

Bộ test tự tạo DB/chứng chỉ tạm, kiểm HELLO/PING, các lỗi protocol, xác minh chứng chỉ, frame bị chia/ghép, client rớt giữa frame, timeout và dừng server. Để chạy server qua TLS thủ công, xem [README server](../server/README.md#chạy-t04-qua-tls-trên-máy-phát-triển).

## 3. Chạy client trên Windows

Trong PowerShell, chuyển tới `client/`:

```powershell
npm ci
npm run build
npm run dev
```

Cần Node.js >= 22.12; Electron và các dependency được lấy theo `package-lock.json`. `npm ci` dùng khi cài lần đầu hoặc lockfile thay đổi; thường ngày chỉ cần `npm run dev`.

## Phạm vi T00

T00 giữ việc cài thư viện, xác nhận DB v6 và build/chạy hai phía. Cấu hình host/port được làm ở T02/T05; tạo/nạp chứng chỉ và kết nối TLS được làm ở T04/T05 theo protocol. Những phần đó không cần để mở SQLite.

T00 đã được kiểm tra trên máy phát triển hiện tại: build C trong WSL, 16 test DB và client typecheck/build đều pass. Mỗi thành viên tự chạy các bước trên máy mình.

## 4. Kiểm tra T01 và T02

Từ gốc repo trong WSL:

```bash
make -C server test
make -C server sanitize
```

Target đầu compile/link header và helper C với cảnh báo nghiêm ngặt, rồi kiểm tra chữ ký 44 handler (29 gốc + 15 admin), phủ đủ action chung, tên action/lỗi, giới hạn số, phân trang, giải phóng kết quả lồng nhau và transaction. Handler chỉ được kiểm tra chữ ký, chưa có nghiệp vụ chạy thật. Test transaction dùng DB trong bộ nhớ và file tạm riêng ở `/tmp`, xóa sau kiểm tra; không đụng DB dự án. Có kiểm tra BEGIN lồng nhau, rollback, commit lỗi và tranh khóa giữa hai kết nối. Target sau chạy thêm AddressSanitizer/UndefinedBehaviorSanitizer và kiểm tra rò bộ nhớ. Executable test nằm trong `server/build/` đã được Git bỏ qua. Khi sửa helper, chạy lại `test`. Bộ test C cũng kiểm tra config, ghi một dòng JSON cho mỗi log, đồng hồ đơn điệu, khởi động và cleanup của T02. Dùng `sanitize` để kiểm tra bộ nhớ.

Trong PowerShell tại `client/`:

```powershell
npm run test:contracts
npm run build
```

`test:contracts` kiểm tra kiểu request/response/IPC, bao gồm các trường hợp bắt buộc phải bị TypeScript từ chối, và chạy kiểm tra helper số/phân trang. Chưa có kết nối TCP, auth runtime hoặc API Preload mới trong T01; các chữ ký đó là hợp đồng để triển khai các task sau.

Bộ kiểm tra cũng đối chiếu 42 action chung (29 gốc + 15 admin) giữa protocol/header C/shared TypeScript, 30 mã lỗi, 8 event, tên kênh IPC và mặc định upload 100 MiB/file giữa C/TypeScript. RequestMessage/ResponseMessage dùng chung cho cả admin và thi/luyện tập; có kiểm tra kiểu để payload admin sai action và lời gọi chunk từ Renderer bị từ chối. Có contract và helper nhận diện tên không có nghĩa action đã được đăng ký hoặc có handler nghiệp vụ chạy thật.

## 5. Kiểm tra và sử dụng codec T03

Từ gốc repo trong WSL:

```sh
make -C server
make -C server test
make -C server sanitize
```

Test C T03 chạy thêm binary `server/build/protocol-test`, gồm frame/JSON/request/response/event và quyền sở hữu output. Fixture request ở `server/tests/protocol_cases.json` được C và TypeScript dùng chung. Các file dữ liệu và test chỉ phục vụ kiểm tra, không được nạp vào server khi chạy bình thường.

Test hồi quy bao gồm object có trường bổ sung cho PING/LOGOUT/BANK_UPLOAD_ABORT/ROOM_LIST_UPDATED, đồng thời từ chối payload không phải object. Kiểm tra số nguyên dùng token JSON gốc: từ chối số thập phân bị làm tròn, số mũ/underflow và số vượt miền an toàn tại timestamp, ID/revision và trường lồng nhau. Số nguyên biên hợp lệ vẫn được nhận; số ở trường mở rộng chưa biết không bị ép theo schema và không bị thay đổi bởi bước kiểm tra.

Trong PowerShell ở `client/`:

```powershell
npm run test:protocol
npm run build
```

T05 đã nối codec Main vào TLS: mỗi kết nối có FrameDecoder riêng, `feed(chunk, onFrame)` gọi callback đồng bộ cho từng payload hoàn chỉnh theo thứ tự; parseServerMessage kiểm tra ngay từng payload, null là event mở rộng được bỏ qua. Response hợp lệ trước frame lỗi được giao broker trước khi đóng kết nối; cách chia chunk TCP không làm mất response này. Callback ném lỗi thì dừng và khóa decoder đến khi reset; trả false để dừng đọc phần chunk còn lại khi kết nối đã bị đóng/thay thế. Không gọi feed đệ quy trên cùng decoder. Dạng `feed(chunk)` không có callback vẫn trả mảng để giữ tương thích API codec cũ; transport dùng callback. finish kiểm tra EOF giữa frame và reset dọn decoder. Request broker T05 ghép request_id/action, quản lý timeout và nhận diện response đến muộn.

Kiểm tra chéo response/event do C encode và request do TypeScript encode, chạy từ gốc repo trong WSL với Node/dependency client sẵn có:

```sh
./server/build/protocol-test --emit-messages > /tmp/nihonquiz-t03-messages.jsonl
node client/tests/protocol.test.cjs /tmp/nihonquiz-t03-messages.jsonl /tmp/nihonquiz-t03-requests.bin
./server/build/protocol-test --read-frames /tmp/nihonquiz-t03-requests.bin
```

Nếu Node nằm trên Windows, sinh file JSONL ở thư mục tạm Windows được WSL truy cập, rồi truyền đường dẫn Windows đó cho lệnh node. Không đặt fixture sinh ra vào Git. Timer frame 15 giây, hàng đợi gửi 4 MiB và đóng socket sau response lỗi do T04/T05 quản lý; codec không tự mở mạng hoặc đọc đồng hồ.

## 6. Client network T05

T05 chạy trong Electron Main, dùng TLS và codec T03 để gọi server T04. Main đọc `client/.env` khi phát triển; biến môi trường của tiến trình được ưu tiên hơn giá trị trong file. `.env` là cấu hình cục bộ đã được Git bỏ qua; `.env.example` là mẫu được commit. Không đọc cấu hình qua Renderer hoặc đưa các giá trị này vào `import.meta.env` của giao diện. T06 đã bổ sung UI/nút kết nối ở mục 7. Nếu không có cấu hình mạng ở cả file lẫn biến môi trường, ứng dụng vẫn mở và hiển thị hướng dẫn cấu hình.

| Biến môi trường | Ý nghĩa |
| --- | --- |
| `NIHONQUIZ_HOST` | Địa chỉ server, mặc định `localhost` |
| `NIHONQUIZ_PORT` | Cổng 1–65535, mặc định `8443` |
| `NIHONQUIZ_CA_PATH` | Đường dẫn tới CA/chứng chỉ PEM được tin cậy; bắt buộc để kết nối; đường dẫn tương đối tính từ thư mục chứa `.env` |
| `NIHONQUIZ_SERVER_NAME` | Danh tính chứng chỉ cần xác minh, mặc định theo host; dùng tên DNS trong chứng chỉ khi host là IP |

Main dùng `util.parseEnv` có sẵn trong Node.js để đọc file, không cần dependency dotenv. Bản đóng gói đọc `.env` trong thư mục userData của Electron; bản phát triển đọc ở gốc `client/`. Dùng dấu `/` hoặc đặt đường dẫn có khoảng trắng trong dấu nháy. Không đặt mật khẩu/token trong file này.

### Chạy với server C trong WSL

Chạy từ gốc repo trong WSL. Các file dưới đây là dữ liệu phát triển, được Git bỏ qua. Lệnh tạo DB chỉ chạy khi chưa có DB; không ghi đè dữ liệu cũ.

```bash
mkdir -p server/data/tls
openssl req -x509 -newkey rsa:2048 -nodes -days 7 \
  -subj /CN=localhost -addext 'subjectAltName=DNS:localhost' \
  -keyout server/data/tls/server-key.pem -out server/data/tls/server-cert.pem

# Nếu chưa có DB:
python3 server/sql/init_db.py

make -C server
./server/build/nihonquiz-server --host 127.0.0.1 --port 8443 \
  --db server/data/nihonquiz.sqlite \
  --tls-cert server/data/tls/server-cert.pem --tls-key server/data/tls/server-key.pem
```

Giữ terminal server chạy. Trong PowerShell tại `client/`, tạo cấu hình cục bộ lần đầu rồi chạy app:

```powershell
if (!(Test-Path .env)) { Copy-Item .env.example .env }
npm run dev
```

Mẫu `.env.example` đã cấu hình `127.0.0.1:8443`, xác minh tên `localhost` và dùng chứng chỉ `../server/data/tls/server-cert.pem`. Khi chưa lưu địa chỉ qua UI, biến môi trường ghi đè `.env` như T05. Sau khi dùng `Cài đặt → Lưu và kết nối`, IP/cổng đã lưu trong userData được ưu tiên hơn cả hai nguồn này; CA và tên xác minh TLS vẫn đọc từ biến môi trường/`.env`. Đổi IP/cổng qua UI có hiệu lực ngay, không phải khởi động lại app.

Main khởi tạo transport nhưng không tự kết nối khi mở app. Người dùng mở Cài đặt, kiểm tra/nhập địa chỉ và cổng rồi bấm `Lưu và kết nối` để bắt đầu TLS/HELLO. Có cài đặt hoặc token lưu sẵn cũng không tự mở socket. Heartbeat PING của T05 chỉ chạy khi đã kết nối, sau 20 giây không gửi request. Lỗi cấu hình/kết nối không ghi payload hoặc lỗi thư viện chứa dữ liệu đầu vào; reconnect/resume sau thao tác kết nối chủ động dùng cơ chế T08.

Chứng chỉ mẫu chỉ dành cho phát triển và có tên `localhost`. Khi nối qua LAN, dùng host và CA/tên chứng chỉ phù hợp server đó; không tắt xác minh TLS. Biến `NIHONQUIZ_SERVER_NAME` chọn danh tính phải khớp chứng chỉ, không bỏ qua kiểm tra CA.

### Kiểm thử

Trong PowerShell tại `client/`:

```powershell
# Test độc lập, không cần server/chứng chỉ; có fake socket và đồng hồ điều khiển được.
npm run test:network

# Hai lệnh sau cần server đang chạy và file .env/cấu hình như trên.
npm run test:network:integration
npm run test:network:electron

npm run test:protocol
npm run test:contracts
npm run build
```

Test integration gửi HELLO và nhiều PING tới server C thật, kiểm tra AUTH_REQUIRED, đóng/mở kết nối mới và từ chối sai CA/tên chứng chỉ. Test Electron chạy trong Main thật, không mở BrowserWindow. Nếu shell đã đặt `ELECTRON_RUN_AS_NODE`, bỏ biến đó trước test Electron: `$env:ELECTRON_RUN_AS_NODE = $null`.

Test độc lập kiểm tra timeout request và frame, response muộn/sai ID/action, callback generation cũ, hàng đợi/backpressure, request chưa gửi đã hết hạn, heartbeat và cleanup. `write()` trả false không có nghĩa gửi thất bại: Node đã nhận frame, client chỉ chờ drain để gửi tiếp. Quy tắc này theo [Node.js net.Socket.write](https://nodejs.org/docs/latest-v22.x/api/net.html#socketwritedata-encoding-callback).

`RequestError` của Main có `code`, `outcomeUnknown`, metadata request khi có và details cho lỗi server. Mã lỗi cục bộ như `TLS_ERROR`, `REQUEST_TIMEOUT`, `CONNECTION_CLOSED`, `QUEUE_OVERFLOW`, `REQUEST_LIMIT` không bổ sung vào danh sách lỗi wire V1. Khi `outcomeUnknown = true`, dùng API đọc để đối chiếu ở task chức năng; không tự phát lại request. Chỉ metadata ID/action/generation được lưu để đối chiếu, không lưu mật khẩu/token/payload trong lịch sử request. T06 chỉ ánh xạ lỗi mở/đóng kết nối sang DTO cố định; chưa expose IPC nghiệp vụ hoặc danh sách đối soát. Task nghiệp vụ sau phải bảo toàn ý nghĩa outcomeUnknown khi thiết kế DTO lỗi cho thao tác ghi.

`TcpClient.getUncertainRequests()` trả snapshot các mục chưa được xác nhận đối soát. Sau khi task chức năng đã dùng API đọc để xác định trạng thái thực tế, gọi `acknowledgeUncertainRequests(records)` với những metadata đã xử lý; hàm khớp đủ requestId/action/generation, không xóa nhầm request khác và gọi lặp an toàn. Xác nhận chỉ dọn danh sách đối soát, không giải quyết lại Promise đã timeout và không gửi lại request.

Lịch sử từ các kết nối đã đóng chỉ giữ 256 mục gần nhất (`MAX_UNCERTAIN_HISTORY`), bỏ mục cũ nhất khi vượt trần; đây là bộ nhớ hỗ trợ đối soát, không phải lịch sử bền vững. Bảng nhận diện response muộn trên kết nối hiện tại được giữ riêng: xác nhận một timeout không xóa khóa ghép response muộn. Khóa này được dọn khi response tới hoặc kết nối đóng; mục đã xác nhận không được đưa lại vào lịch sử kết nối cũ. Các API xác nhận này chỉ dùng nội bộ Main; T06 cung cấp IPC/UI kết nối, T08 và task nghiệp vụ gọi API đọc để khôi phục/đối soát sau.

Trên mỗi kết nối đang mở, tổng số ID trong pending và bảng response muộn không vượt 256 (`MAX_TRACKED_REQUESTS`). Tập acknowledged chỉ chứa ID thuộc bảng response muộn nên cũng không vượt trần này. Request đã timeout vẫn chiếm chỗ kể cả khi đã xác nhận đối soát, vì response muộn còn có thể tới. Khi hết chỗ, broker trả lỗi cục bộ `REQUEST_LIMIT` trước khi cấp ID hoặc gửi frame; request mới có `outcomeUnknown = false`. Giữ nguyên ID/action cũ để nhận diện phản hồi; không âm thầm loại ID cũ rồi coi response hợp lệ là ID lạ. Chỗ được giải phóng khi nhận response, khi request chưa gửi hết hạn hoặc khi đóng kết nối.

Bên gọi có thể chờ response muộn giải phóng chỗ, hoặc chủ động đóng rồi mở kết nối mới và đồng bộ bằng API đọc. Nếu heartbeat không gửi được PING vì hết chỗ theo dõi, transport đóng theo luồng xử lý lỗi hiện có, giải phóng broker và lưu các mục chưa đối soát trong lịch sử có giới hạn. T05 không tự reconnect/resume hoặc phát lại request; các bước đó vẫn theo T08 và quy tắc khôi phục của feature.

## 7. IPC/Preload và UI kết nối T06

T06 nối Renderer → Preload → IPC Main → transport T05, không thay đổi giao thức mạng hoặc server. Chạy server/cấu hình `.env` theo mục 6 rồi `npm run dev` trong PowerShell tại `client/`. Main tự thử kết nối khi khởi động; khi chưa cấu hình hoặc server chưa chạy, app vẫn mở và hiển thị lỗi để thử lại.

### Thử trên giao diện

1. Khi server hoạt động và chứng chỉ hợp lệ, UI chuyển từ Đang kết nối sang Đã kết nối. Dòng Bạn chưa đăng nhập là đúng: HELLO chỉ thiết lập giao thức, chưa xác thực tài khoản.
2. Bấm Ngắt kết nối: UI chuyển Chưa kết nối, không gửi LOGOUT. Bấm Kết nối để mở lại. Trong lúc chờ, nút Ngắt kết nối dùng để hủy; thao tác cũ không được đổi trạng thái của lần thử mới.
3. Dừng server: ở bản chỉ có T06, UI báo mất kết nối và phải bấm Kết nối để thử lại. Main hiện đã có logic T08 nên tự thử lại lỗi mạng theo backoff; Ngắt kết nối hủy vòng thử lại. Lỗi TLS/cấu hình/phiên bản không được tự retry. Xem mục 9.
4. Thử sai `NIHONQUIZ_SERVER_NAME` trong `.env`, ngắt và mở kết nối mới: UI báo lỗi bảo mật và không hạ xuống TCP thuần. Sửa lại giá trị rồi thử lại. Mỗi lần mở kết nối mới Main đọc lại file; biến môi trường tiến trình vẫn có độ ưu tiên cao hơn.
5. Tải lại Renderer: trạng thái ban đầu được đọc từ Main, không mở thêm transport và không làm tăng listener sau mỗi lần reload. Thoát app sẽ dọn IPC, observer và transport.

App.tsx giữ cấu trúc div tối thiểu, chỉ thêm trạng thái, lỗi và hai button HTML kết nối/ngắt kết nối; chưa thiết kế giao diện nghiệp vụ. UI này dùng `getAppInfo`, `connect`, `disconnect`, `getConnectionStatus`, `onConnectionStatus`; các API tài khoản được nối thêm ở logic T08, chưa có UI auth. Hai thao tác kết nối trả `{ok, data/error}`; lỗi dùng code/message cố định và details rỗng, không đưa message/stack/details của thư viện vào Renderer. `onConnectionStatus` trả unsubscribe và không truyền event Electron. Main chỉ chấp nhận IPC từ cửa sổ app, mainFrame, URL Renderer đã cấu hình; API kết nối không nhận đối số cấu hình/token.

Hook `useConnectionStatus` đăng ký listener trước khi lấy snapshot. Khi connect/disconnect trả thành công, hook dùng result.data làm trạng thái dự phòng nếu thao tác còn hiện hành và chưa nhận event mới trong lúc chờ IPC. Bộ đếm cập nhật ưu tiên event mới hơn; lỗi/kết quả IPC cũ, snapshot ban đầu về sau event hoặc fallback thành công, và callback sau unmount/lần thao tác khác đều bị bỏ qua. Vì vậy đọc trạng thái đầu bị lỗi vẫn có thể khôi phục bằng nút Kết nối khi Main đã connected và không phát event mới. `ConnectionController` dùng chung Promise trong một lần mở kết nối; chỉ có một instance transport trong Main. `ConnectionStatus.reconnecting` được giữ trong contract cho T08, chưa có vòng reconnect trong T06.

### Kiểm thử T06

Phân loại lỗi kết nối theo mã lỗi Node/OpenSSL, không dựa riêng vào thời điểm xảy ra trước/sau secureConnect:

| Trường hợp | Mã lỗi cục bộ | UI |
| --- | --- | --- |
| Server chưa chạy/từ chối kết nối, DNS lỗi, không tới được mạng hoặc socket bị reset | CONNECTION_ERROR | Không thể kết nối máy chủ. Vui lòng kiểm tra mạng và thử lại. |
| Chứng chỉ hết hạn/chưa có hiệu lực, sai CA/tên chứng chỉ, lỗi bắt tay TLS/OpenSSL | TLS_ERROR | Không thể xác minh máy chủ. Vui lòng kiểm tra cài đặt kết nối. |
| ETIMEDOUT trước khi TLS được xác minh hoặc hết timer mở kết nối 15 giây | CONNECT_TIMEOUT | Kết nối quá thời gian chờ |
| Lỗi socket sau xác minh TLS không có mã TLS/X509, gồm ETIMEDOUT | CONNECTION_ERROR | Không thể kết nối máy chủ. Vui lòng kiểm tra mạng và thử lại. |

Lỗi không nhận diện được mã dùng CONNECTION_ERROR; không phân loại bằng message thư viện. Timer chờ HELLO vẫn là REQUEST_TIMEOUT. Cùng một cách phân loại áp dụng cho lỗi ném đồng bộ khi tạo socket và sự kiện error. Không đưa mã lỗi gốc/message/đường dẫn/chứng chỉ vào IPC hoặc log; vẫn đóng transport khi lỗi, không bỏ xác minh TLS hoặc tự retry. Tham khảo [mã lỗi hệ thống Node.js](https://nodejs.org/docs/latest-v22.x/api/errors.html#common-system-errors) và [mã lỗi chứng chỉ X509](https://nodejs.org/docs/latest-v22.x/api/tls.html#x509-certificate-error-codes).

Trong PowerShell tại `client/`:

```powershell
# Không cần server: controller, bảo vệ IPC, Preload và race/cleanup của hook.
npm run test:ipc
npm run test:network
npm run test:contracts
npm run test:protocol
npm run build

# Cần server C đang chạy và cấu hình .env như mục 6; dùng output production vừa build.
$env:ELECTRON_RUN_AS_NODE = $null
npm run test:ipc:electron
```

Test Electron mở cửa sổ ẩn, chạy Renderer production và Preload sandbox thật. Test kiểm tra API qua contextBridge, nút kết nối/ngắt, TLS/HELLO và PING tới server C, event không kèm đối tượng IPC, unsubscribe, reload rồi khôi phục UI sau lỗi đọc trạng thái đầu bằng kết quả connect thành công không có event mới, cửa sổ khác bị từ chối IPC, cổng không có server báo lỗi kết nối (không báo lỗi chứng chỉ), sai tên chứng chỉ báo lỗi TLS rồi thử lại, và UI khi transport bị ngắt. Các dòng Simulated initial status read failure và Invalid IPC sender trong test là kết quả mong đợi của ca giả lập lỗi đọc đầu và cửa sổ không được phép. Test không thay đổi `.env`, không cần dữ liệu tài khoản và không ghi nghiệp vụ vào DB. Có thể đặt `NIHONQUIZ_IPC_SCREENSHOT` là đường dẫn PNG trong thư mục tạm để lưu ảnh giao diện đang kết nối.

Bàn giao và ranh giới T06/T08 nằm tại [implementation-plan.md](implementation-plan.md#bàn-giao-t06--ipcpreload-và-màn-hình-kết-nối-của-việt). API tài khoản/phòng/bài/media/admin vẫn triển khai theo task tương ứng; không có handler thành công giả và không expose `sendRequest(action, payload)` cho Renderer.

## 8. Auth, phiên và quyền server T07

T07 của Việt nằm ở `server/src/auth/`: password, repository user, service tài khoản, registry/session, permissions và sáu handler. Dùng schema v6 hiện có, không cần migration hoặc thêm dữ liệu demo. Chạy trong WSL tại gốc repo:

```bash
make -C server
make -C server test-auth
make -C server test
make -C server sanitize
python3 -B -m unittest discover -s server/sql -v
```

`test-auth` chạy `auth_test.c` với schema.sql v6 thật trong SQLite RAM; chỉ ca DB bị khóa dùng file tạm riêng trong /tmp rồi tự xóa. Không mở `server/data/nihonquiz.sqlite`, không cần mở server hoặc client. Regression marker nạp nguyên demo.sql vào DB RAM riêng để kiểm tra ba tài khoản demo bị từ chối, không tạo phiên/binding. Test cả service và handler qua request parser/response encoder: mật khẩu Argon2id/salt/UTF-8, username lower và trim tên Unicode, trùng tài khoản, role, token BLOB/TTL, phiên độc lập, resume/đăng xuất, hết hạn/thu hồi, commit lỗi, DB busy, transaction lồng, khôi phục sau tạo lại registry và quyền chủ/thành viên. Sanitizer dùng ASan/UBSan và kiểm tra leak, gồm cả test T01/T02/T03 cũ.

Mật khẩu dùng libsodium Argon2id13 với mức interactive (64 MiB, opslimit 2 với libsodium đang dùng); salt và tham số nằm trong hash encoded. Không trim mật khẩu. Khi username không có, dùng dummy hash để thực hiện xác minh rồi vẫn trả INVALID_CREDENTIALS; không phân biệt sai username với sai mật khẩu bằng mã lỗi. Tầng auth nhận đúng marker `disabled-demo-account` của dữ liệu mẫu: dùng dummy hash rồi luôn trả INVALID_CREDENTIALS, không tạo phiên/binding. Chỉ marker khớp hoàn toàn theo byte có ý nghĩa vô hiệu hóa; chuỗi gần giống hoặc hash Argon2id thật bị hỏng vẫn trả INTERNAL_ERROR. password_verify giữ nguyên kiểm tra hash encoded; không sửa dữ liệu demo, không cấp mật khẩu mặc định và không bỏ qua xác minh. Tài khoản có username bắt đầu demo_ nhưng hash hợp lệ vẫn đăng nhập bình thường.

Token dùng randombytes_buf của libsodium, 32 byte ngẫu nhiên → 64 hex thường. Hàm CSPRNG mặc định tự dừng tiến trình nếu không lấy được nguồn ngẫu nhiên an toàn; không có fallback rand()/timestamp. DB chỉ giữ SHA-256 của chính chuỗi ASCII token dưới dạng BLOB 32 byte. LOGIN tạo token mới hạn tuyệt đối 24 giờ; resume giữ nguyên token/hạn. Caller xóa output credentials/hash bằng hàm clear đã có. Không ghi password/hash/token hoặc lỗi thư viện/SQL chứa đầu vào vào log. Tham khảo [libsodium password hashing](https://doc.libsodium.org/password_hashing/default_phf) và [random data](https://doc.libsodium.org/generating_random_data).

Service tự quản lý transaction; repository/helper _tx dùng transaction caller. Băm/xác minh ngoài transaction ghi. Cấp phát slot registry/event trước commit để sau commit chuyển binding không có bước cấp phát mới. Commit lỗi giữ map cũ, rollback thay đổi DB và không trả event. SESSION_REPLACED/EXPIRED/REVOKED chỉ là event batch theo key, module auth không trực tiếp gửi frame hoặc đóng socket. Role luôn đọc lại từ DB; admin không vượt quyền chủ/thành viên/sở hữu bài.

Trước REGISTER/LOGIN/RESUME, nếu key còn binding, service mở snapshot đọc để xác minh phiên trong DB. Chỉ phiên còn hiệu lực mới trả ALREADY_AUTHENTICATED; hết hạn/thu hồi trả INVALID_SESSION ngay cả khi net chưa sweep hoặc has_session trong context bị cũ. LOGIN/RESUME dùng now truyền vào; REGISTER không đổi chữ ký T01, dùng clock_unix_seconds khi cần kiểm tra binding. Guard không tự gỡ map, tạo phiên thay thế hoặc phát event; lỗi DB được trả đúng mã và không rollback transaction đã có của caller. Net vẫn chịu trách nhiệm trả INVALID_SESSION rồi đóng/gỡ key và chạy sweep định kỳ.

Regression trong test-auth gồm cả bound hết hạn/thu hồi trước sweep, has_session=true/false, key mất binding nhưng snapshot còn has_session, lỗi đọc DB và không rollback transaction caller. Kiểm tra output/batch rỗng, DB/map không đổi và phiên độc lập không bị chuyển; ca phiên hợp lệ vẫn trả ALREADY_AUTHENTICATED. Hiện có 15 nhóm test T07 trên schema v6, gồm cả regression marker demo và hash bị hỏng.

Chạy `make -C server test-network` để thử sáu action tài khoản qua TLS loopback với chứng chỉ và DB v6 tạm. Bộ test kiểm tra resume giữ nguyên hạn và thay socket cũ, logout chỉ thu hồi phiên hiện tại, sweep gửi SESSION_ENDED rồi đóng socket, và cập nhật tên chủ phòng xếp response trước ROOM_LIST_UPDATED. Tài khoản và token trong test chỉ dùng cho DB tạm. UI auth thuộc bước tiếp theo của T08.

Registry và handler auth chạy trên cùng luồng select. T16 đo ảnh hưởng của xác minh và băm Argon2id lên độ trễ của vòng I/O. Nếu dùng worker, không gọi SQLite/registry/service đồng thời với vòng select; phải trả kết quả về vòng I/O, kiểm tra lại key/generation rồi mới lưu/bind.

## 9. Logic xác thực client T08

Phạm vi đợt này là Main/IPC/Preload, kho token và reconnect/resume; chưa có page/component/hook auth. App.tsx và UI kết nối T06 giữ nguyên. Không coi dòng trạng thái tài khoản tĩnh ở UI T06 là kết quả xác thực thật; logic tài khoản đọc bằng getAuthState/onAuthState, để UI sau sử dụng.

Từ thư mục client trong PowerShell, chạy:

```powershell
npm run test:auth
npm run test:contracts
npm run test:protocol
npm run test:network
npm run test:ipc
npm run build
npm run test:auth:electron
```

test:auth không cần mở server hoặc có .env. Test dùng schema wire/codec, TcpClient, ConnectionController, AuthController và cầu nối IPC/Preload thật trong bộ nạp test, thay socket/đồng hồ/safeStorage bằng giả lập. Bao gồm token theo server, backend không an toàn, file hỏng, đăng ký không tự login, User không lộ token, lỗi đã làm sạch, retry/resume, expired/revoked/replaced, logout online/offline, logout trước kết nối đầu tiên, callback cũ và race khi mã hóa/giải mã.

Regression bổ sung: đổi cấu hình rồi kết nối thất bại vẫn logout đúng server; cấu hình sửa tiếp trong lúc HELLO chờ không đổi server của lần thử; logout online không xóa token của server khác chỉ vì .env đã sửa. Token hết hạn khi mạng chưa phục hồi hoặc sau Ngắt kết nối vẫn được xóa và không tiếp tục retry/resume. Timer của server cũ không được đóng socket/HELLO mới hoặc xóa token của server mới.

Regression logout online kiểm tra đúng một LOGOUT trên socket đã được server xác nhận, gồm cả lúc LOGIN đã trả thành công nhưng safeStorage còn đang mã hóa nên AuthState chưa authenticated. Marker phiên được gắn với identity/generation, xóa khi socket mất/thay thế; logout sau resume dùng socket mới. Test cũ chấp nhận logout thất bại trong lúc mã hóa đã được sửa: nay phải thu hồi từ xa thành công, login đang chờ không được khôi phục token sau logout. Ca chưa nhận response LOGIN hoặc đã mất generation không được coi là có phiên online đã xác nhận.

Xóa cục bộ và LOGOUT từ xa chạy độc lập: không chờ mã hóa/xóa file xong mới gửi yêu cầu thu hồi. Nếu xóa bản mã bị EACCES, Main vẫn chặn token trong RAM và yêu cầu server thu hồi trên socket hiện hành. Kết quả vẫn báo SESSION_STORAGE_ERROR để không khẳng định đã xóa bản mã; nếu cả hai bước thất bại thì lỗi lưu trữ được ưu tiên. Chỉ trả ok khi cả xóa cục bộ và server xác nhận LOGOUT đều thành công. Test xác nhận lỗi file không khiến LOGOUT bị bỏ qua và generation thay thế không nhận LOGOUT hoặc bị đóng bởi lần logout cũ.

test:auth:electron cần build trước, mở cửa sổ ẩn và dùng IPC, sandbox Preload cùng safeStorage thật của Electron/Windows. Mạng trong test này là giả; không cần server C và không chứng minh auth TCP/TLS end-to-end. Thư mục hồ sơ thử nằm trong Temp, không dùng kho token ứng dụng đang chạy. Windows có thể giữ lại file cache Chromium của hồ sơ thử sau khi app thoát; test xóa token thử khi logout.

**Điểm tích hợp UI:** `AuthProvider`/`useAuth` dùng các phương thức cụ thể trên window.desktop: register/login/logout/getProfile/updateProfile, getAuthState và onAuthState. Login/register trả User; profile trả {user}; listener nhận {status,user} và trả unsubscribe. Listener được đăng ký trước khi đọc snapshot, bỏ snapshot/kết quả cũ và dọn listener khi unmount. Connected chỉ nói TLS/HELLO đã xong; cần AuthState.authenticated để mở chức năng cần đăng nhập. Không lấy token, gọi RESUME_SESSION hoặc mở socket từ Renderer.

Kho phiên là userData/sessions/<server-identity>.bin, với server-identity băm host/port/serverName và nội dung CA. Dùng isAsyncEncryptionAvailable/encryptStringAsync/decryptStringAsync theo Electron 45, không gọi API đồng bộ đã deprecated. Nếu backend không an toàn/không xác minh được hoặc không mã hóa/lưu được, chỉ giữ token trong RAM; nếu không thể xóa bản mã cũ thì báo SESSION_STORAGE_ERROR và chặn nạp lại trong tiến trình hiện tại. Lỗi quyền filesystem phải được khắc phục trước khi có thể bảo đảm token đã xóa khỏi đĩa. Không lưu mật khẩu hoặc token vào .env/localStorage/repo/log. API tham chiếu: [Electron safeStorage](https://www.electronjs.org/docs/latest/api/safe-storage).

Main dùng server_time đã kiểm tra và đồng hồ đơn điệu để kiểm tra token hết hạn; đổi đồng hồ Windows không tự làm phiên hết hạn sớm. Mất mạng giữ token, reconnect dùng TLS/HELLO rồi resume cùng token; không chuyển pending request sang socket mới. Mất phản hồi resume phải đóng socket cũ. Lỗi chứng chỉ/phiên bản không retry; INVALID_SESSION và SESSION_ENDED expired/revoked xóa token, replaced dừng retry và giữ token. Ngắt kết nối chủ động dừng retry nhưng không logout. Logout offline xóa cục bộ và trả CONNECTION_CLOSED, chưa xác nhận thu hồi ở server. Request đã gửi nhưng không rõ kết quả trả OUTCOME_UNKNOWN, không tự phát lại.

Sau khi đã có server_time tin cậy trong tiến trình, Main giữ deadline hết hạn ngay cả khi socket đóng hoặc đang thử kết nối lại; hết hạn xóa token và dừng phục hồi phiên đó. Chuyển sang token/server khác hủy deadline cũ; thoát app dọn timer. Khi mới mở app và chưa có thời gian server đã xác minh, không dùng đồng hồ Windows để kết luận token lưu sẵn hết hạn; đối chiếu sau TLS/HELLO. Logout online chọn server đã xác minh; offline chọn server của lần thử đang chờ/đã thất bại, hoặc cấu hình hiện tại nếu chưa từng thử, rồi xóa đúng kho phiên đó.

Main có registerRecoveryHook để T13/T14 gắn logic đọc lại phòng/bài sau resume. Đợt T08 này chưa gọi LIST_MY_EXAMS/GET_EXAM/GET_EXAM_ANSWERS/GET_ROOM và không tạo lại tài nguyên. Sáu API tài khoản hiện đã có route TLS trên server C, xem mục 8.

### Giao diện auth và tích hợp server C (T08)

Giao diện auth/trang chủ được lấy từ `NihonQuiz-FE-Prototype`; dự án không phụ thuộc đường dẫn prototype khi chạy. Màu sắc, bố cục và minh họa theo bản mẫu; Main/Preload/kho phiên của dự án hiện tại tiếp tục quản lý dữ liệu thật. Không dùng mock đăng nhập hoặc lưu token ở Renderer.

Thông báo nhập liệu dùng ngôn ngữ dành cho người dùng: ví dụ `Vui lòng nhập mật khẩu.`, `Mật khẩu quá ngắn. Vui lòng nhập mật khẩu dài hơn.` hoặc `Tên hiển thị quá dài. Vui lòng rút gọn.` Giới hạn byte/Unicode vẫn kiểm nội bộ theo protocol, không hiển thị byte/UTF-8 và không thay bằng giới hạn số ký tự. Lỗi đăng nhập/đăng ký/hồ sơ chỉ hiển thị tại form/dialog tương ứng; lỗi đọc trạng thái và đăng xuất giữ ở banner chung để không bị mất khi trang thay đổi.

Riêng trường hợp bấm đăng nhập/đăng ký khi chưa kết nối: hiện toast Sonner ở góc dưới phải với nút `Kết nối` để mở dialog, không chèn khung cảnh báo vào form. Toast dùng chung ID để bấm nhiều lần không xếp chồng; lỗi nhập liệu vẫn nằm cạnh trường tương ứng.

Chạy server TLS và cấu hình `client/.env` như phần T05/T06, rồi trong PowerShell tại `client`:

```powershell
npm install
npm run dev
```

App mới mở luôn ở trạng thái chưa kết nối. Lần đầu, hai ô `Địa chỉ máy chủ` và `Cổng` trống, kể cả khi `.env` có giá trị; placeholder chỉ minh họa, không phải dữ liệu được gửi. Main lưu IP/cổng do người dùng xác nhận vào `userData/connection-settings.json`; các lần sau chỉ điền lại để người dùng kiểm tra/sửa, không tự kết nối. Chỉ bấm `Lưu và kết nối` mới bắt đầu kết nối. Sau thao tác chủ động đó, nếu server chưa chạy, địa chỉ vẫn được lưu và client thử lại; nút ngắt/hủy dừng vòng retry.

Sau khi kết nối, mở Đăng ký để tạo tài khoản mới rồi đăng nhập. Có thể xem/sửa tên tại menu tài khoản góc phải. Tài khoản demo trong demo.sql bị vô hiệu hóa, không dùng để thử đăng nhập. Trang chào không có banner kết nối khi chưa thực hiện thao tác; trạng thái/lỗi kết nối nằm trong dialog và toast khi thao tác auth cần kết nối.

Đổi đích kết nối dừng transport cũ trước khi mở đích mới bằng AuthController hiện có; Main xác minh TLS/HELLO rồi chỉ resume token thuộc đúng host/port/serverName/CA. Lưu lại đúng cấu hình của kết nối đang mở không buộc ngắt phiên hiện tại. Hai API IPC cụ thể `getConnectionSettings()` và `saveAndConnect({host, port})` không nhận hoặc trả CA, đường dẫn tệp, serverName, mật khẩu hoặc token. Payload sai, lưu file lỗi và đọc file hỏng có lỗi cục bộ đã làm sạch; lưu file lỗi không đóng kết nối hiện tại. CA/chứng chỉ và tên xác minh TLS vẫn phải được chuẩn bị qua cấu hình Main, chưa có UI chọn CA và không bỏ kiểm tra chứng chỉ để nối LAN.

F5 không đăng nhập lại bằng mật khẩu: Renderer đọc trạng thái Main. Đóng/mở app chỉ khôi phục qua token sau khi người dùng chủ động xác nhận kết nối, nếu hệ điều hành cho phép safeStorage; khi chỉ dùng RAM thì cần đăng nhập lại sau khi thoát. Mất mạng trong quá trình sử dụng vẫn dùng reconnect/resume của T08; đang restoring có thể hủy và đăng xuất. Logout offline/lỗi storage không được trình bày là đã thu hồi phiên từ xa.

Kiểm tra hook, ràng buộc UTF-8 và lỗi race không cần server:

```powershell
npm run test:auth:ui
npm run test:connection-settings
node --test tests/auth.test.cjs tests/auth-ui.test.cjs tests/connection-settings.test.cjs tests/ipc.test.cjs tests/network.test.cjs
```

Nghiệm thu UI thật với server C (Windows + WSL Ubuntu, có sqlite3 và openssl):

```powershell
# Tại thư mục gốc, build server hiện có trước:
wsl -d Ubuntu -- bash -lc 'cd /mnt/c/Users/ADMIN/Desktop/LTM/NihonQuiz && make -C server'
cd client
npm run build
npm run test:startup:electron
npm run test:auth:ui:electron
```

Test tự tạo chứng chỉ CA tin cậy cho localhost, DB v6 rỗng, tài khoản thử, cổng riêng và userData tạm, rồi dừng server/dọn dữ liệu. Không dùng `.env`, tài khoản hoặc DB đang chạy của bạn. Có thể đặt `NIHONQUIZ_TEST_WSL` nếu distro khác Ubuntu; trên Linux cần build server cùng repo và có Electron chạy được trong desktop/Xvfb. Bản này đã chạy nghiệm thu trên Windows với server C trong WSL.

`test:startup:electron` chạy production Main thật bằng hai hồ sơ tạm: lần đầu có env hợp lệ và lần mở lại có IP/cổng đã lưu. Test xác nhận không gọi TLS, không tự resume/retry; form đầu tiên để trống và submit trống không lấy placeholder, form mở lại chỉ điền giá trị đã lưu. Cửa sổ được giữ ẩn trong test.

Phạm vi test gồm: route cần đăng nhập, toast offline không gửi LOGIN/REGISTER, byte UTF-8 và thông báo dễ hiểu, form IP/cổng từ chối dữ liệu sai, lưu/đọc lại cài đặt qua IPC, REGISTER không tự LOGIN, sai/đúng mật khẩu có khoảng trắng, GET/UPDATE_PROFILE thật, F5 không LOGIN lại, đổi sang cổng không có server rồi trở lại đích cũ khôi phục đúng phiên mà không LOGIN lại, đứt mạng rồi TLS/HELLO/RESUME_SESSION, Renderer không có token hoặc storage phiên, từ chối cửa sổ lạ, logout thu hồi DB/xóa token và phiên bị thu hồi đưa UI về login. Kiểm tra form không tràn ngang ở 900×650. Các dòng `Invalid IPC sender` từ cửa sổ lạ là lỗi mong đợi của test. Ảnh và log thử nằm trong `client/out` đã được Git bỏ qua.

`test:auth:electron` vẫn dùng mạng giả để kiểm safeStorage/IPC bản địa; `test:auth:ui:electron` mới nghiệm thu giao diện tới server C thật. Test T06 `test:ipc:electron` dùng dialog kết nối hiện tại thay cho hai nút HTML cũ và vẫn cần server TLS/.env đã cấu hình. Phòng thi/luyện tập/lịch sử chưa nối API trong đợt UI auth này. Chi tiết tại [bàn giao T08](implementation-plan.md#bàn-giao-t08--giao-diện-client-auth-và-tích-hợp).

## 10. Danh mục admin ngân hàng

T09.2.2 triển khai bốn action BANK_LIST_TOPICS, BANK_CREATE_TOPIC, BANK_UPDATE_TOPIC và BANK_GET_TYPE_CATALOG ở repository/service/handler C. Quân đã nối các route TLS sau khi tích hợp T07. `make -C server test-network` kiểm tra đủ bốn lệnh, gồm từ chối kết nối chưa đăng nhập, từ chối user thường và đọc lại role khi role trong DB thay đổi. IPC/Preload và giao diện admin thuộc T09.2.7.

Từ thư mục gốc dự án trong WSL Ubuntu:

```bash
make -C server
make -C server test-bank-catalog
make -C server test
make -C server sanitize
python3 -B -m unittest discover -s server/sql -v
```

Không cần khởi động server, seed admin hoặc sửa DB thật để chạy test-bank-catalog. Fixture nạp schema.sql v6 vào SQLite RAM, tạo tài khoản/phiên thử bằng API session của T07; không dùng mật khẩu thử để đăng nhập TCP. Test khóa DB dùng file /tmp riêng, đóng/unlink sau khi chạy. Makefile test/sanitize chạy thêm bank-catalog-test và kiểm tra ASan/UBSan/leak như các module trước.

T09.2.2 có 15 nhóm test, bao gồm admin/user/anonymous, role đổi trong DB, hết hạn/thu hồi/key cũ, trang đầu/cuối/rỗng, dữ liệu độc lập bộ nhớ, trim Unicode, tên sai/trùng, ID thiếu, catalog đầy đủ dù kho chưa có câu, request/response codec và giữ FK khi đổi tên. Commit veto/BUSY/transaction lồng kiểm tra rollback hoặc bảo toàn transaction caller; response tạo/sửa vượt frame bị chặn trước commit. Kiểm tra escape gần giới hạn dùng codec Jansson thật, không chỉ đếm số ký tự.

Regression PR #18 tạo chủ đề sát trần bằng BANK_CREATE_TOPIC rồi đọc lại BANK_LIST_TOPICS với limit=1, gồm tên thường/tên cần escape và request ID dài tối đa. Danh sách được kiểm tra theo envelope thật của request hiện tại: service chặn payload tự nó đã vượt 1 MiB, handler dùng protocol_response_encode đo toàn response và giải phóng kết quả dở khi vượt trần. Test dữ liệu import phân biệt rõ payload vừa nhưng cộng envelope vượt: vẫn phải trả PAYLOAD_TOO_LARGE, output/batch rỗng và không sửa DB. Tạo/sửa tiếp tục dùng kiểm tra envelope tối đa trước COMMIT; không giảm giới hạn tên hoặc thay giao thức để né lỗi.

Chủ đề admin dùng id DESC và pagination limit mặc định 20, miền 1..100, offset mặc định 0. LIST_TOPICS phục vụ thi của Quân vẫn giữ hành vi riêng. Danh mục admin đọc cả dạng chưa có kho từ jlpt_question_types/jlpt_level_question_types, trả code/category/position/option_count/selection_unit/levels; không cho sửa quy tắc catalog. Thêm/đổi tên chủ đề dùng UNIQUE hiện có, không lower-case tên và không thêm cột/status; giữ nguyên ID và tham chiếu của questions/exams.

Service dùng require_admin_tx hiện có để kiểm tra phiên và role trong cùng transaction. Repository _tx không tự BEGIN/COMMIT/ROLLBACK; lỗi DB không lộ SQL/đường dẫn. Bốn handler không sửa socket hoặc event bus, không phát event mới; response thành công và lỗi tiếp tục theo envelope V1. API client, quản lý nhóm/câu, media/upload và UI nằm ngoài đợt này. Xem [bàn giao T09.2.2](implementation-plan.md#bàn-giao-t0922--danh-mục-admin-phía-server) để xem chi tiết danh mục và phần tích hợp route.

## 11. Đọc nhóm ngân hàng admin T09.2.3

T09.2.3 triển khai `bank_list_groups`/`bank_get_group` và hai handler `BANK_LIST_GROUPS`/`BANK_GET_GROUP` của Việt. Đây là API đọc toàn bộ ngân hàng dành cho admin: có nhóm tắt, nhóm rỗng, câu tắt, đáp án đúng và transcript. Không dùng DTO này thay dữ liệu bài thi của người học. Bốn helper repository `_tx` dùng snapshot của caller; service tự mở snapshot và gọi `require_admin_tx` để đọc lại quyền từ DB.

Từ thư mục gốc trong WSL Ubuntu:

```bash
make -C server test-bank-groups
make -C server test
make -C server sanitize
python3 -B -m unittest discover -s server/sql -v
```

Không cần mở server hoặc sửa DB thật. `bank_groups_test.c` nạp schema v6 trong RAM, tạo fixture riêng; test khóa DB/snapshot dùng file `/tmp` tự dọn. Test chung và ASan/UBSan bao gồm bộ đọc nhóm mới. Bộ này có 15 nhóm test: bộ lọc cùng một câu, null/omit, pagination, trạng thái readiness, nhóm tắt/rỗng, thứ tự position, metadata media không trùng/không có đường dẫn, tham chiếu đề đang chờ, quyền/phiên/role, handler/codec, frame, ownership/tăng mảng lồng nhau và lỗi transaction/DB.

Regression PR #20 kiểm tra `topic_id=999` không tồn tại trả `INVALID_PAYLOAD`, khác với chủ đề tồn tại nhưng không có nhóm khớp trả trang rỗng thành công. Tra chủ đề nằm trong cùng snapshot với kiểm tra admin và đọc trang; không mở kết nối/transaction riêng. Test thêm thứ tự lỗi quyền, response lỗi V1, offset ngoài kết quả và WAL khi kết nối khác tạo chủ đề sau khi snapshot đã bắt đầu.

`BANK_LIST_GROUPS` trả summary theo id giảm dần, limit mặc định 20 trong miền 1..100 và `has_more`. Bộ lọc cấp câu dùng cùng một EXISTS. `BANK_GET_GROUP` trả nguyên nhóm, gồm metadata media theo id; không đọc byte ảnh/audio, không thay đổi ngân hàng hoặc snapshot đề. Kết quả quá 1 MiB bị từ chối theo toàn bộ envelope thật; document lưu có whitespace được compact trước khi đo. Không thêm giới hạn số câu riêng hoặc phân trang cắt ngang nhóm.

Hai route đọc nhóm đã được nối vào router ở T09.2.7. Chạy `make -C server test-network` để kiểm thử qua TLS với DB tạm, gồm quyền admin, nhóm đã tắt, chi tiết câu và lựa chọn, cùng mã lỗi cho ID không tồn tại. Phần ghi nhóm C ở T09.2.4 được mô tả bên dưới; bật/tắt riêng, upload và UI nằm ở các task kế tiếp. Chi tiết đọc nằm trong [bàn giao T09.2.3](implementation-plan.md#bàn-giao-t0923--đọc-nhóm-ngân-hàng-phía-server).

## Ghi nhóm ngân hàng admin (T09.2.4)

Chạy trong WSL/Linux từ thư mục gốc repo:

```bash
make -C server test-bank-write
make -C server sanitize-bank-write
```

`bank_write_test.c` dùng DB v6 trong RAM, schema/demo thật và phiên admin riêng; ca DB bận dùng file /tmp tự dọn. Không sửa DB đang dùng hoặc cần mở server. Test/sanitize chung đã bao gồm bộ ghi mới. Chạy kiểm tra hồi quy với:

```bash
make -C server test
make -C server test-network
python3 -B -m unittest discover -s server/sql -v
```

Có 17 nhóm test cho validator, links chủ đề/cấp/dạng/media, quyền/phiên/role, thêm/sửa nguyên tử, tạo phiên bản khi nhóm đã được đề dùng, bảo toàn snapshot/kết quả, FK hoãn tại COMMIT, lỗi ghi/commit, DB bận, bản nháp/readiness, tương thích trường mở rộng V1, nhóm 501 câu, lỗi cấp phát, nhóm nháp lồng sâu và ngữ liệu v6 bị hổng vị trí. Test biên tìm kích thước lưu tối đa, đọc lại qua handler/codec với response đúng 1048576 byte và kiểm tra thêm một byte bị từ chối mà dữ liệu đã lưu giữ nguyên.

Regression cấp phát quét các điểm malloc JSON của validator/service và ba calloc bitmap vị trí bằng fault injection chỉ trong executable test. Input hợp lệ khi hết bộ nhớ trả INTERNAL_ERROR với issues rỗng; dữ liệu sai vẫn trả INVALID_PAYLOAD. Test còn gây lỗi sau khi nhóm mới đã được tạo và nhóm cũ đã bị tắt để xác nhận rollback cả hai thay đổi, sau đó khôi phục allocator và ghi thành công. Jansson có nhánh báo lỗi syntax khi malloc lỗi nên parser document kiểm tra thêm ENOMEM; không sửa schema, socket, router hoặc phần Quân.

Regression PR #25 kiểm tra nhóm nháp DB v6 có document lồng 129, 256 và 480 tầng paragraph: đọc qua bank_get_group, chuyển nguyên DTO đã đọc thành BankGroupInput, lưu và đọc lại để so sánh instructions, stimuli, prompt/target, option/media và đáp án. Validator ghi không còn trần 128 tầng riêng; giới hạn parse Jansson, CHECK JSON của SQLite và frame áp dụng như luồng dữ liệu hiện có. Kiểm tra target/liên kết vẫn hoạt động với node ở sâu.

Regression vị trí ngữ liệu đọc nhóm v6 có position=2 hoặc 2/7 rồi dùng bank_group_prepare_edit để chuẩn bị BankGroupEdit trước khi lưu. Helper chỉ cấp phát mảng, mượn chuỗi/document nguồn; giữ DTO nguồn sống đến khi ghi xong và dọn mảng bằng bank_group_edit_free. Ngữ liệu được sắp theo position cũ rồi đánh lại 1..n trên bản sao; giữ nguyên câu/options, ID node/target và nội dung. Test kiểm tra sửa transcript của nhóm 30 tạo bản mới mà snapshot/kết quả cũ giữ nguyên, nhóm chưa tham chiếu giữ ID khi lưu, OOM/nguồn sai và free lặp. Request wire có vị trí hổng/trùng vẫn bị từ chối; UI T09.2.7 cần áp dụng cùng quy tắc chuẩn bị input, chưa được triển khai ở lượt này.

`bank_create_group`/`bank_update_group` trả BankWriteResult sau COMMIT; caller tải lại group_id thực tế để có ID câu mới. Repository `_tx` không quản lý transaction hoặc quyền; caller phải rollback nếu một bước ghi lỗi. Bản đã tham chiếu được sao thành nhóm mới và tắt nhóm cũ trong cùng transaction, không đổi đề/điểm cũ. Không tự retry khi mất response vì chưa có revision/idempotency key cho thao tác ghi.

Lượt T09.2.4 chỉ triển khai validator/repository/service C và helper đo kích thước dùng lại serializer đọc. Hai handler ghi, đăng ký router và Main/Preload/UI thuộc tích hợp T09.2.7; phần bật/tắt server T09.2.5 được mô tả bên dưới, upload thuộc T09.2.6. Bàn giao chi tiết nằm trong [implementation-plan.md](implementation-plan.md#bàn-giao-t0924--thêmsửa-nhóm-phía-server).

## Bật/tắt nhóm ngân hàng admin (T09.2.5)

Chạy từ thư mục gốc trên Linux/WSL, không cần mở server hoặc sửa DB thật:

```bash
make -C server test-bank-status
make -C server sanitize-bank-status
```

`bank_status_test.c` nạp schema/demo v6 trong RAM và tạo phiên admin riêng. Có 12 nhóm test, gồm 21 trường hợp readiness, quyền/phiên/role, bật/tắt lặp, summary nullable, difficulty nhóm NULL, custom/JLPT, bảo toàn nội dung/snapshot/bài làm/kết quả, dữ liệu v6 có transcript lớn hoặc stimuli.position hổng và rollback khi DB/COMMIT lỗi. Regression kiểm tra instructions/ngữ liệu/prompt/lựa chọn vượt frame công khai bị từ chối bật, nhóm khác cùng quota vẫn ghép được, biên frame vừa đủ và thêm một byte, transcript lớn vẫn hợp lệ dù raw snapshot quá cỡ, lỗi đọc payload rollback và nhóm quá cỡ vẫn tắt được. Ca BEGIN/COMMIT bị khóa dùng file /tmp tự dọn; dữ liệu thiếu đáp án được nhập sai FK có chủ ý chỉ trong DB test để kiểm tra view chặn bật. Bộ này đã được thêm vào test/sanitize chung.

`bank_group_set_active_tx` chỉ cập nhật cờ trong transaction caller. `bank_set_group_active` xác minh admin, UPDATE trước rồi kiểm tra bank_ready_groups và frame công khai bằng exam_plan_group_fits, COMMIT thành công mới trả summary. Phép đo dự phòng metadata tối đa V1, không tính transcript/đáp án đúng/storage_key vào dữ liệu thí sinh. Bật nhóm chưa đủ điều kiện rollback với INVALID_PAYLOAD; frame quá lớn rollback với PAYLOAD_TOO_LARGE. Tắt nhóm không đo frame, không đổi cờ từng câu hoặc tạo phiên bản nội dung mới. Summary không chứa document và không cần free. Cả hai API không phát event, không đổi đề/điểm cũ.

Đây là repository/service C của T09.2.5. Handler BANK_SET_GROUP_ACTIVE, route và Main/Preload/UI được tích hợp ở T09.2.7; hiện chưa gửi TCP action này để nghiệm thu. Bàn giao tại [implementation-plan.md](implementation-plan.md#bàn-giao-t0925--bậttắt-nhóm-phía-server).

## 12. Đo tải TCP/TLS với 50 client (T16)

Chạy trên Linux hoặc WSL từ thư mục gốc của repo.

```bash
make -C server test-tls-load
```

Công cụ khởi động server C trên `127.0.0.1`, xác minh chứng chỉ TLS cho `localhost` và dùng DB v6 tạm. Bước chuẩn bị tạo 50 tài khoản riêng qua REGISTER, nằm ngoài phần đo. Server, DB và chứng chỉ được dọn sau khi chạy.

1. Mở 50 kết nối TCP/TLS cùng lúc, sau đó gửi HELLO trên cả 50 kết nối.
2. Cho một client đăng nhập và đo 10 PING khi rảnh. Giữ client này để đo PING trong lúc 49 client còn lại gửi LOGIN cùng lúc.
3. Sau khi đợt LOGIN kết thúc, mỗi client gửi thêm 5 PING trên kết nối của mình, tổng cộng 250 PING.

Mỗi dòng báo số thành công, số lỗi và độ trễ p50, p95, lớn nhất tính theo mili giây. Độ trễ TCP/TLS gồm cả mở TCP lẫn bắt tay TLS. Độ trễ request tính từ lúc gửi đến khi nhận và kiểm tra response. P95 lấy theo thứ hạng gần nhất và chỉ tính mẫu thành công. Công cụ trả mã thoát khác 0 khi có lỗi và dùng timeout 20 giây cho mỗi thao tác socket. Dùng chênh lệch giữa hai dòng PING khi rảnh và trong đợt LOGIN để quan sát ảnh hưởng của đăng nhập lên vòng I/O. Số đo phụ thuộc máy chạy và được báo để so sánh, chưa đặt ngưỡng độ trễ cố định.

## 13. Đo tải phòng thi với 50 client (T16)

Chạy từ thư mục gốc trên Linux hoặc WSL.

```bash
make -C server test-room-load
```

Công cụ dùng server C trên loopback, TLS có xác minh chứng chỉ và DB v6 tạm. Phòng có một câu với đáp án đã biết và hạn làm bài 15 giây. Sau khi chủ phòng tạo phòng, 49 client gửi JOIN_ROOM đồng thời. Cả 50 client tải đề và lưu đáp án. Một đợt 40 client gửi SUBMIT_EXAM, 10 client còn lại chờ server tự chốt.

Kết quả hiển thị số thành công, lỗi và độ trễ p50, p95, lớn nhất theo từng thao tác. Dòng chờ EXAM_CLOSED gồm cả thời gian đợi hết hạn. Dòng cuối báo số giây từ hạn thi đến lúc server ghi đóng phòng. Công cụ xác minh 50 kết quả qua phân trang, điểm theo đáp án đã lưu, sự kiện riêng từng người và thời điểm tự nộp bằng hạn thi. Kịch bản trả mã thoát khác 0 nếu có lỗi.


## 14. Kiểm thử khởi động lại với phòng quá hạn (T16)

Chạy `make -C server test-network` để chạy ca `test_restart_with_overdue_room` cùng bộ TLS. Ca này tạo một phòng với hai người, lưu đáp án cho cả hai và cho một người nộp trước. Server dừng khi phòng vẫn đang thi, chờ qua hạn rồi khởi động lại với cùng DB v6 tạm.

Test đọc SQLite trước khi mở kết nối mới để xác nhận bộ hẹn giờ tự đóng phòng. Sau đó client đọc trạng thái và kết quả qua TLS để kiểm tra bài nộp trước giữ nguyên, bài chưa nộp được chấm từ đáp án đã lưu và có thời điểm nộp bằng hạn thi.

## 15. Kiểm thử socket và tài nguyên server (T16)

Chạy `make -C server test-network` trên Linux hoặc WSL. Hai ca kiểm thử dùng server TLS cục bộ và DB tạm.

- Một client để hai phản hồi đọc nhóm ngân hàng chưa đọc trong lúc một client khác gửi PING. Sau đó client đầu đọc đủ nội dung và kiểm tra đúng thứ tự cả ba phản hồi của mình.
- Server giới hạn hai kết nối. Một client giữ kết nối, trong khi client còn lại mở kết nối, gửi HELLO/PING rồi đóng TLS 32 lần. Sau mỗi lần đóng, client giữ kết nối vẫn nhận được PING và vòng kế tiếp dùng lại slot vừa giải phóng.

Để kiểm tra chính tiến trình server chạy các ca mạng bằng ASan/UBSan, build vào thư mục riêng và bật kiểm tra rò bộ nhớ.

```bash
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  make -C server BUILD_DIR=build/t16-socket-asan \
  CFLAGS='-std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie' \
  LDFLAGS='-fsanitize=address,undefined -no-pie' test-network
```

## 16. Đo PING theo mức đăng nhập đồng thời (T16)

Chạy trên Linux hoặc WSL từ thư mục gốc.

```bash
make -C server test-login-ping-levels
```

Công cụ dùng server C, DB và chứng chỉ TLS tạm trên loopback. Một client giữ phiên và đo 10 PING khi rảnh. Sau đó công cụ thử 4 mức tải gồm 1, 10, 25 và 49 client đăng nhập đồng thời, mỗi mức 5 đợt. Thứ tự các mức tải được luân phiên giữa các vòng. TCP/TLS và HELLO được chuẩn bị xong trước khi đo từng đợt.

Mỗi đợt gửi đúng một PING từ client quan sát, sau khi các client tải đã gửi LOGIN. Công cụ kiểm tra PING bắt đầu trước khi toàn bộ phản hồi LOGIN được nhận. Báo cáo theo mức tải gồm số mẫu, số lỗi, p50, p95 và độ trễ lớn nhất của LOGIN và PING. Với 5 mẫu PING mỗi mức, p95 theo thứ hạng gần nhất chính là mẫu lớn nhất. Số đo dùng để so sánh trên cùng máy và không đặt ngưỡng độ trễ cố định.

## Media và upload ngân hàng admin (T09.2.6)

Chạy tại thư mục gốc trên Linux/WSL, không cần mở server, tạo tài khoản hoặc sửa DB thật:

```bash
make -C server test-bank-media
make -C server sanitize-bank-media
```

Bộ `bank_media_test.c` tạo DB schema/demo v6 trong RAM và thư mục `/tmp/nihonquiz-bank-media-XXXXXX` riêng cho từng ca. Có 14 nhóm test: upload ảnh/audio thật, hash/size và ghép preview, phiên bản bất biến, phân trang theo id/giới hạn frame, quyền và chủ phiên, giới hạn dung lượng/slot/chunk, offset/EOF/idle timeout, MIME/header/alias, ghi một phần/EINTR và lỗi file/DB, BUSY tại BEGIN/COMMIT, symlink, shutdown/restart và crash sau tạo file trước INSERT. File test được dọn; ca crash xác nhận registry mới không tự xóa file mồ côi không sở hữu rồi fixture dọn chúng. ASan/UBSan và kiểm tra leak qua target sanitize-bank-media; bộ mới cũng được thêm vào test/sanitize chung.

Module có repository/service/registry C và đã nối vòng đời server. App tạo registry vào `ServiceContext.bank_uploads` bằng giới hạn mặc định, timer của vòng net gọi expire mỗi giây với Unix giây, shutdown giải phóng registry trước session/DB/config. Cleanup cũng chạy khi khởi tạo thất bại. Handler và client ở T09.2.7. Chưa có route upload/preview admin hoặc UI để thử bằng TCP. Các API `GET_ASSET` phục vụ bài thi và helper đọc file của Quân giữ nguyên.

Nơi lưu file dùng `ServerConfig.media_root` hiện có. Thư mục gốc phải tồn tại và có quyền ghi; module tự tạo hai thư mục con. Ví dụ chạy từ thư mục `server` với mặc định `media_root=sql`:

```text
server/sql/
  demo-assets/             # File mẫu hiện có, tiếp tục đọc được
  .bank-upload/<upload_id> # Tệp đang nhận, tên do server sinh
  bank-assets/<asset_id>   # Phiên bản hoàn tất, không ghi đè
```

Hai thư mục runtime mới đã được gitignore. SQLite chỉ lưu metadata và storage_key tương đối như `bank-assets/<asset_id>`, không lưu byte file. Không di chuyển file mẫu hoặc đổi mặc định config trong T09.2.6. Nếu triển khai với `--media-root` khác, thư mục đó cần chứa đủ media cũ theo storage_key đã có; tự đổi gốc không di chuyển file.

Mặc định upload 100 MiB/file, hai upload trên toàn registry, chunk tối đa 49152 byte và idle timeout 120 giây sau BEGIN/chunk hợp lệ gần nhất. Header nhận diện PNG/JPEG/GIF/WebP, WAV/MP3/Ogg audio/FLAC, lưu MIME chuẩn; danh sách alias và giới hạn kiểm tra header ở protocol mục 7.4.4. Đây không phải bộ giải mã hoàn chỉnh; UI xử lý lỗi phát/hiển thị khi làm preview.

FINISH kiểm hash/kích thước thực, fsync file mới rồi INSERT/COMMIT metadata; lỗi dọn đúng file mới của thao tác. Đổi media là upload phiên bản mới rồi dùng service sửa nhóm T09.2.4 để thay asset_version_id, không sửa file/metadata cũ. Destroy/expire không xóa asset hoàn tất. Registry không tồn tại qua crash; file mồ côi có thể còn lại nếu process chết giữa file/DB hoặc cleanup I/O lỗi. Cần đối soát với bảng assets trước khi dọn thủ công, không xóa hàng loạt trong media_root. Bàn giao chi tiết tại [implementation-plan.md](implementation-plan.md#bàn-giao-t0926--mediaupload-phía-server).

Regression FINISH kiểm tra riêng EIO/EOF bất ngờ ở header, lỗi đọc codec Ogg/MP3 và lượt băm: trả INTERNAL_ERROR, rollback và dọn file/slot, output rỗng. Định dạng/MIME sai vẫn INVALID_PAYLOAD; EINTR/đọc một phần vẫn hoàn tất được với hash đúng. Chạy lại bằng hai target media phía trên.

Regression độ bền thư mục bơm EIO riêng cho fsync(media_root), nhận diện descriptor bằng dev/inode để không nhầm với fsync file hoặc thư mục bank-assets. BEGIN đồng bộ media_root sau khi mở thành công cả .bank-upload và bank-assets, trước khi đóng descriptor gốc hoặc tạo tệp tạm. Lỗi đồng bộ trả INTERNAL_ERROR, không cấp upload_id/slot, không có tệp mới hoặc metadata asset. Thử lại vẫn đồng bộ cả khi hai thư mục đã tồn tại từ lần lỗi trước; bỏ lỗi thì upload/FINISH thành công bình thường. Việc fsync file và bank-assets tại FINISH được giữ nguyên. Test dùng DB RAM và thư mục /tmp riêng; không mô phỏng cắt điện phần cứng.

### Kiểm thử vòng đời upload trong app/loop

Chạy trong WSL tại gốc repo:

```sh
make -C server/tests ../build/interfaces-test
server/build/interfaces-test
make -C server/tests test-bank-media
make -C server test-network
```

`interfaces_test.c` dùng linker wrapper để quan sát lời gọi thật, kiểm tra tạo registry bằng giới hạn mặc định, timer chạy expire đúng nhịp với Unix giây, shutdown lặp an toàn, lỗi tạo registry và lỗi TLS sau khi registry đã tạo. `bank_media_test.c` kiểm tra nghiệp vụ dọn file tạm và giải phóng slot bằng registry thật. Các test dùng DB/thư mục tạm, không sửa dữ liệu local.

## Đọc lựa chọn cá nhân theo revision (T10)

Router đã đăng ký `GET_EXAM_ANSWERS` qua TLS. Bộ test answer-reader kiểm tra JSON envelope đi qua `protocol_parse_request` → handler → encoder, gồm response thành công và error builder cho `ANSWERS_CHANGED`. Các ca gọi trực tiếp handler kiểm riêng validator, giá trị mặc định và lỗi cấp phát. Client/UI phục hồi nằm ở T14.

Chạy từ thư mục gốc trên Linux/WSL, không cần mở server hoặc sửa DB thật:

```bash
make -C server test-answer-reader
make -C server sanitize-answer-reader
```

`answer_reader_test.c` có 15 nhóm test trên schema/demo v6 trong RAM: cursor/limit/revision, lựa chọn thưa và trang cuối, quyền sở hữu/phiên/role, room/practice trước và sau nộp, lựa chọn phần thi cũ, handler/default/kiểu dữ liệu/details/frame, JSON envelope qua parser/handler/encoder, rollback/timeout và sự kiện đã commit, lỗi cấp phát, WAL snapshot và DB BUSY. Có ca đọc khi kết nối khác giữ write lock để xác nhận luồng thông thường chỉ cần read transaction. File /tmp của ca cạnh tranh được fixture dọn, không dùng DB project.

Ca dữ liệu lớn tạo 25 nhóm x 1000 câu, lưu snapshot và bắt đầu bằng helper thật của Quân; sau đó phục hồi 25.000 lựa chọn qua 250 response, mỗi response 100 mục và nhỏ hơn 1 MiB, không mất/trùng vị trí. Để seed nhanh lựa chọn lịch sử/phần thi đã qua, fixture RAM tạm bỏ trigger answers_insert_open rồi khôi phục; trigger tăng revision vẫn hoạt động. Đây không phải thay đổi schema hoặc đường ghi production. Bộ test/sanitize chung đã bao gồm target answer-reader; sanitizer kiểm tra cả cleanup khi cấp phát JSON thất bại ở từng điểm.

Request cần revision lấy từ GET_EXAM; cursor mặc định 0, limit mặc định 100, miền 1..100. Trang trả tổng answer_count của cùng revision và chỉ các cặp position/selected_option_position. `ANSWERS_CHANGED` giữ revision mới trong error.details; handler không tự dựng trang thành công khi lỗi. Service kiểm quyền, hoàn tất quá hạn qua helper của Quân bằng transaction ghi riêng nếu cần, rồi đọc trang trong snapshot mới. Caller phải xử lý/free EventBatch ngay cả khi service/handler trả lỗi sau bước hoàn tất đã commit.

Regression PR #31 có bốn envelope JSON dạng text: trang đầu limit=2, request omit cursor/limit kèm extension V1/Unicode, trang cuối và revision cũ. Mỗi envelope phải parse được thành GET_EXAM_ANSWERS với must_close=false rồi truyền kết quả parser vào handler; nhánh lỗi đi qua protocol_build_error giống cách tầng net dựng lỗi. Test hủy request trước khi encode để kiểm ownership, đọc lại JSON response và đối chiếu version/type/request_id/action/server_time, items/cursor hoặc error.details.answers_revision.

Chạy `make -C server test-network` để kiểm tra xác thực, quyền đọc, phân trang, `ANSWERS_CHANGED` kèm revision hiện tại và đọc lại lựa chọn sau khi nộp qua TLS. Checklist nghiệm thu nằm trong [phần bàn giao T10](implementation-plan.md#bàn-giao-t10--answer-reader-của-việt).

### TLS: request đọc chốt quá hạn rồi trả lỗi

`test_get_exam_answers_timeout_error_keeps_committed_events` trong `server/tests/network_test.py` kiểm tra riêng đường timeout đã COMMIT rồi GET_EXAM_ANSWERS trả ANSWERS_CHANGED. Chạy trên Linux/WSL, có `/proc` và quyền đọc syscall của process con:

```sh
make -C server
(cd server/tests && python3 -B -m unittest network_test.NetworkTests.test_get_exam_answers_timeout_error_keeps_committed_events -v)
# Cũng nằm trong bộ mạng đầy đủ
make -C server test-network
```

Fixture mở server riêng với bốn kết nối: chủ phòng, thành viên, người đăng nhập ngoài phòng và người chưa đăng nhập. `paused_in_select` dùng SIGSTOP và đối chiếu `/proc/<pid>/syscall` trước/sau khi dừng để xác nhận process đang ở đúng lời gọi select. Nếu chạy đua sang vị trí khác thì thử lại có giới hạn; lỗi không được bỏ qua. Trong lúc giữ process, test tạo phòng ngắn, snapshot và một đáp án đúng bằng schema/trigger thật, chờ hết hạn rồi gửi request TLS mang revision cũ trước SIGCONT. Vì input đã chờ sẵn, vòng mạng xử lý request trước timer, không dựa vào tốc độ gửi request để thắng timer.

Test xác nhận ANSWERS_CHANGED kèm revision mới tới chủ phòng trước các event; mỗi người trong phòng chỉ nhận kết quả nộp của mình và EXAM_CLOSED, người ngoài chỉ nhận ROOM_LIST_UPDATED, người chưa đăng nhập không nhận event. Bảng/trigger audit chỉ trong DB tạm xác nhận một lần đóng phòng và một lần nộp mỗi bài, thời điểm nộp bằng deadline, điểm và revision đúng. Đọc lại với revision cũ/mới và chờ thêm timer không đổi dữ liệu hoặc phát lại event. Fixture luôn SIGCONT khi thoát, kể cả test lỗi. Không thêm hook vào server, đổi đồng hồ hoặc bỏ trigger nghiệp vụ; không dùng DB local.


## Client phòng thi T13

Chạy server TLS như hướng dẫn hiện có, mở client, chọn địa chỉ/cổng trong Cài đặt và kết nối thủ công rồi đăng nhập. Vào **Phòng thi** để xem danh sách thật. **Tạo phòng** mở trang cấu hình riêng; ba lựa chọn là tùy chỉnh theo độ khó, theo phần thi JLPT, và tùy chỉnh theo dạng câu hỏi. Danh mục chủ đề/dạng và lượng kho lấy từ server. Mã phòng do server cấp. Nếu DB chưa có kho phù hợp, giảm số lượng hoặc đổi bộ lọc; thông báo thiếu câu hỏi là kết quả kiểm tra nghiệp vụ, không dùng dữ liệu giả để thay thế.

Hai người có thể đăng nhập hai tài khoản trên hai máy cùng server: A mở danh sách, B tạo phòng; A thấy phòng mới mà không cần tải lại. A tham gia từ card hoặc nhập mã, B thấy thành viên cập nhật. A có thể rời khi phòng chờ; B bắt đầu/kết thúc phòng bằng nút xác nhận. Chủ phòng không rời/hủy phòng chờ bằng V1. Danh sách dùng `has_more`, không hiển thị tổng số trang suy đoán; thay đổi phòng tự đưa danh sách về trang đầu và giữ bộ lọc. Phòng đang chạy mới hiển thị trạng thái; màn hình câu hỏi/media thuộc T14, kết quả chi tiết thuộc task tiếp theo.

Lệnh từ `client/`:

```powershell
npm run test:rooms
npm run test:contracts
npm run build
npm run test:rooms:electron
```

`test:rooms` chạy regression độc lập server cho Main/IPC/Preload, ba cấu hình, phân trang danh mục, dirty/debounce, một request đang chờ, phản hồi cũ, đổi tài khoản, sự kiện và cảnh báo thao tác chưa rõ kết quả. `test:rooms:electron` cần binary `server/build/nihonquiz-server` đã build trên Linux/WSL cùng `openssl`, `sqlite3`; Windows mặc định dùng distro Ubuntu, có thể đổi bằng `NIHONQUIZ_TEST_WSL`. Test tự tạo chứng chỉ/DB schema+demo v6 và tài khoản riêng trong thư mục tạm, tự mở port ngẫu nhiên, dừng đúng tiến trình server và dọn fixture; không cần sửa `.env`, chạy server trước hoặc dùng DB thực. Fixture thêm 25 thành viên để kiểm tra trang thành viên tiếp theo. Screenshot kiểm tra nằm trong `client/out/rooms-*.png` (không commit).

F5 tại phòng sẽ đọc lại auth/chi tiết/thành viên. Khi transport bị ngắt trong phiên đã đăng nhập, cơ chế T08 resume trên kết nối mới rồi T13 chỉ đọc lại dữ liệu. Không tự gửi lại CREATE/JOIN/START/CLOSE/LEAVE. Nếu kết quả thao tác chưa xác định, hãy kiểm tra phòng hoặc danh sách trước khi thử lại; cảnh báo không khẳng định thao tác đã thất bại. Giới hạn và phạm vi bàn giao tại [T13](implementation-plan.md#bàn-giao-t13--client-danh-sách-và-phòng-chờ).

Nút trên card phân biệt chủ phòng, thành viên và người ngoài. Chủ phòng thấy `Mở phòng` khi đang chờ và `Vào phòng` khi đang thi; phòng đã kết thúc hiện `Xem phòng` cho cả chủ phòng và thành viên. Thành viên khác thấy `Vào phòng` khi phòng chưa kết thúc. Chỉ người ngoài ở phòng đang chờ thấy `Tham gia`; phòng đã bắt đầu/kết thúc khóa nút với người ngoài. `RoomSummary` không có trường thành viên hiện tại nên client dùng `GET_ROOM` vốn chỉ cho thành viên để kiểm tra các card đang hiển thị, tuần tự tối đa một request. Chỉ `FORBIDDEN` xác nhận chưa tham gia; lỗi mạng/IPC cho phép thử lại, không suy đoán thành viên. Không gọi JOIN_ROOM để dò trạng thái. Response của trang/phiên/tài khoản cũ bị bỏ; quay lại danh sách, F5 và resume đọc lại quyền từ server. Thành công join/leave không bị một lần đọc cũ ghi đè.

Regression gồm bảng nút cho mọi trạng thái, một lượt kiểm tra đang chờ, đổi trang/tài khoản, lỗi vận chuyển và join/leave xen với response cũ. Test Electron/TLS hai tài khoản xác nhận: đã tham gia → về danh sách → F5 vẫn `Vào phòng`, mở lại không gửi JOIN_ROOM; rời phòng trở lại `Tham gia`; người ngoài không mở được phòng đang thi/kết thúc, thành viên vẫn mở được phòng của mình.

Nếu lần đọc `getAuthState()` ban đầu của `RoomsStore` lỗi IPC, giao diện báo `Chưa thể kiểm tra phiên đăng nhập. Vui lòng thử lại.` thay vì giữ placeholder vô hạn. Nút `Thử lại` của thông báo, `Tải lại` danh sách hoặc phòng chờ đều có thể đọc lại phiên; mỗi lần chỉ một lượt đọc đang chờ, không polling hoặc đăng nhập lại tự động. Khi đọc thành công, màn hình đang mở được tải tiếp dù Main không phát thêm AuthState. Sự kiện phiên mới có ưu tiên hơn kết quả đọc cũ; kết quả từ lần mount cũ, trước logout hoặc từ tài khoản cũ không được áp lại. Chưa xác minh được phiên thì không gửi thao tác ghi phòng.

Main giữ nguyên `ROOM_NOT_WAITING` và `ROOM_NOT_STARTED` với thông báo tiếng Việt theo trạng thái phòng, không đổi thành `INTERNAL_ERROR` hoặc đưa chi tiết lỗi server ra UI. Khi một thao tác ghi trả hai mã này, store tải lại danh sách/chi tiết đang mở và trả lỗi cho nơi gọi; không gửi lại JOIN/LEAVE/START/CLOSE. Regression đơn vị bao phủ lỗi đọc phiên ban đầu rồi retry không có event mới, retry đồng thời, phòng chờ, đổi tài khoản/logout và cleanup/remount; bộ client liên quan có 127 test. Ca Electron/TLS giữ JOIN trước khi gửi, cho chủ phòng START rồi mới thả JOIN, xác nhận thông báo đúng, card bị khóa theo trạng thái mới và server chỉ nhận một JOIN. Các ca này không sửa auth/server/router/net của Quân; không mở rộng sang T14.

Khi đổi tab trạng thái, Renderer tạm giữ giao diện trang trước trong lúc chờ nhưng đặt nội dung `inert` và khóa phân trang; không coi đây là dữ liệu mới của bộ lọc. Loading dùng lớp phủ sau 150 ms và thông báo hỗ trợ đọc màn hình, không chèn/xóa dòng làm đổi vị trí khung. Vùng rỗng/loading giữ cùng chiều cao tối thiểu. Test Electron giữ response LIST_ROOMS lại để đo vị trí/chiều cao vùng kết quả và vị trí phân trang khi đổi tab từ danh sách rỗng; khung giữ nguyên trong lúc chờ, vị trí đầu khung/phân trang vẫn ổn định khi dữ liệu mới về. Có ca tải lại trang rỗng kiểm tra geometry trước/trong/sau và xác nhận dữ liệu cũ không thể tương tác khi đang tải. Cache/revision, một request đang chờ và kiểm tra phiên vẫn theo T13.

Trang tạo phòng đặt chỉ báo tải danh mục trong ô cố định cạnh tiêu đề cấu hình; không thêm/xóa dòng loading ở đáy fieldset. Chế độ theo dạng chừa sẵn chỗ cho thông báo kho rỗng. Khi gửi lại form đã có lỗi, giữ thông báo hiện có trong lúc chờ kết quả thay vì xóa rồi chèn lại; chỉnh input vẫn xóa lỗi cũ. Test Electron bấm liên kết Tạo phòng từ danh sách, giữ response danh mục rồi thả ra để đối chiếu cạnh dưới/chiều cao form và vị trí khối nút thao tác. Có ca gửi cấu hình thiếu kho hai lần, giữ response lần gửi lại để xác nhận lỗi không biến mất làm form co rồi giãn.

Chọn hình thức JLPT sẽ hiện ô Thời lượng chỉ đọc theo cấp đang chọn: N5 90, N4 115, N3 140, N2 155, N1 165 phút. Bảng xem trước nằm trong model/config.ts của tính năng rooms, khớp seed jlpt_test_sections schema v6; API danh mục hiện chưa trả thời lượng này. Khi tùy chỉnh dữ liệu thời lượng ngoài seed, cần đồng bộ bảng xem trước; response tạo/phòng chờ vẫn dùng thời lượng thật từ server. Request JLPT tiếp tục bỏ duration_seconds. Chuyển về tùy chỉnh cho phép sửa lại số phút đã nhập, không lấy thời lượng JLPT thay cho giá trị đó. Test UI đối chiếu cả năm cấp với DB fixture.

Card bên phải trang tạo phòng theo prototype: **Xem lại trước khi tạo**, tóm tắt cấp độ/thời lượng, tổng số câu và phân bố độ khó; theo dạng tách câu độc lập khỏi nhóm bài. Thay đổi input cập nhật card ngay; dữ liệu không hợp lệ chưa tính được hiển thị “—”. Chế độ JLPT hiện thời lượng từng phần, không điền số câu từng phần giả trước khi server ghép đề. Lỗi gửi form và nút **Tạo phòng thi** nằm ở footer của card. Nút này và nút tham gia bằng mã dùng submit thật; kiểm thử click nút qua Preload/IPC/server, không gọi requestSubmit thay thao tác người dùng.

Để có kho mock rộng trong DB hiện có, chạy `python3 -B server/sql/seed_mock_bank.py server/data/nihonquiz.sqlite --media-root server/data/media` từ gốc repo trong WSL. Mặc định có 4 chủ đề Từ vựng/Ngữ pháp/Đọc hiểu/Nghe hiểu, 9.960 nhóm/13.140 câu, đủ các cấp/dạng/mức khó; mỗi dạng chỉ thuộc đúng chủ đề/category tương ứng và có 24 nhóm mỗi cấp/dạng/độ khó; chạy lại không thêm trùng cùng bộ mẫu. Server đọc file mẫu bằng `--media-root server/data/media`, client mở lại trang Tạo phòng để tải catalog. Dữ liệu cũ được giữ nguyên; không thêm tài khoản/phòng giả. Xem [hướng dẫn seed](../server/sql/README.md#seed-kho-mock-rộng-vào-db-đang-dùng). Biến test `NIHONQUIZ_TEST_WIDE_BANK=1` bật cùng bộ seed trên DB tạm của test Electron và kiểm tra cả ảnh/audio qua TLS.

Client tải danh mục chủ đề một lần khi mở trang; chỉ đọc kho dạng khi chọn custom/by_type. Đổi cấp/chủ đề trong chế độ này giữ tối đa một LIST_QUESTION_TYPES đang chờ, bỏ bộ lọc trung gian và chỉ tải bộ lọc mới nhất sau đó. JLPT và custom/total không gọi truy vấn kho dạng để xem trước thời lượng.

Kho lớn từng làm START_ROOM vượt timeout 15 giây do lấy media qua view toàn kho và lặp lại phép kiểm readiness sau khi đã đối chiếu snapshot. `schema.sql` giới hạn duyệt media/nút câu ★ trong nhóm đang đọc; trigger bắt đầu vẫn đối chiếu snapshot với kho hiện tại trước, sau đó kiểm quota theo dạng và số lựa chọn/cách trình bày/thứ tự dạng trực tiếp trên snapshot đã xác minh cùng catalog JLPT. Tập đơn vị chọn theo dạng chỉ dựng một lần cho bài đang bắt đầu. Không đổi quota, nội dung snapshot, quy tắc chấm hay timeout. Seeder đồng bộ hai view `bank_ready_groups`, `bank_group_payloads` và trigger `exams_validate_start` vào DB v6 hiện có trong cùng transaction; không đổi user_version hoặc dữ liệu bài cũ. Regression kiểm payload nguyên byte trước/sau, đủ bốn nguồn media, cập nhật DB v6 cũ, từ chối quota/số loại đơn vị sai, lựa chọn JLPT/thứ tự dạng sai và chấp nhận đề hợp lệ, kể cả nhóm chưa chấm độ khó trong quota bất kỳ. Không tự replay thao tác ghi khi chưa rõ kết quả.

Nghiệm thu Electron/TLS với `NIHONQUIZ_TEST_WIDE_BANK=1` đã qua trên kho 9.960 nhóm/13.140 câu: JLPT N1–N5 mỗi đề 50 câu (START_ROOM khoảng 9–10,6 giây trong lượt đo cục bộ), custom 50 câu lọc chủ đề, by_type chọn hai nhóm thành ba câu và tải ảnh/audio đối chiếu kích thước/SHA-256. Đây là số đo từng thao tác trên máy thử, không phải cam kết độ trễ cho tải đồng thời. Bộ SQLite có 21 test, gồm seeder cộng thêm, chạy lại, rollback và cập nhật view/trigger của DB v6 cũ. Server phải dùng `--media-root server/data/media` để đọc đúng file đã seed khi chạy từ gốc repo.

## API đọc lượt và lịch sử cá nhân (T15.1)

`server/src/history/` có repository/service/handler thật cho LIST_MY_EXAMS và GET_HISTORY trên DB v6 hiện có; không có migration, seed lại hoặc sửa dữ liệu người dùng. `history.h` quy định ownership trang/response/EventBatch. Hai hàm free dùng lại implementation trong `models.c`.

- LIST_MY_EXAMS lọc status toàn đề và xếp exam_id DESC. Lượt đã nộp sớm có submitted_at nhưng vẫn status=running nếu phòng chưa đóng.
- GET_HISTORY đọc attempt_history của user có phiên, lọc room/practice và xếp submitted_at DESC, exam_id DESC. Số câu đúng dùng snapshot cũ qua view hiện có, không dùng đáp án ngân hàng mới.
- Phân trang limit mặc định 20, tối đa 100; offset mặc định 0. Chỉ omit mới dùng mặc định. Kết quả có items/limit/offset/has_more, giữ null cho mã phòng practice và timestamp chưa có giá trị.
- Service xác minh phiên/DB và chỉ đọc dữ liệu cá nhân, kể cả với admin. Luồng bình thường không lấy khóa ghi. Đề quá hạn thuộc các lượt của user được hoàn tất bằng helper public `exam_finalize_due_tx` của Quân trước khi đọc trang mới, không giới hạn theo trang/filter hiện tại. Timeout COMMIT riêng; event đã commit vẫn trả cho net khi bước đọc/encode sau đó lỗi. Không tự phát event hoặc điều khiển socket.

Chạy tại gốc repo trong WSL/Linux:

```bash
make -C server
make -C server test-history
make -C server sanitize-history
make -C server test
```

`test-history` có 14 nhóm, dùng DB schema+demo trong RAM hoặc file tạm: quyền giữa user/admin, phiên hết hạn/thu hồi, phân trang/filter/thứ tự/null, nộp sớm, snapshot sau sửa ngân hàng, hoàn tất quá hạn ngoài trang/filter, rollback và event đã commit khi đọc/encode lỗi. Kiểm tra thêm parser JSON envelope → handler → encoder thật, allocation sweep, DB busy/reader cùng writer, giới hạn toàn envelope 1 MiB. `sanitize-history` bật AddressSanitizer/UndefinedBehaviorSanitizer và phát hiện leak. Những test này không sửa DB runtime.

Trong thư mục client, chạy PowerShell:

```powershell
npm run test:history
npm run test:contracts
npm run build
npm run test:history:electron
```

Main/IPC/Preload đã có `listMyExams(input)` và `getHistory(input)`; dùng DTO chung, kiểm sender/payload/auth/generation, không đưa token hoặc lỗi SQL qua Renderer, không tự retry. Có 7 test history; bộ regression network/auth/IPC/connection-settings/rooms/history gồm 134 test. Smoke Electron dùng Preload/IPC/HistoryController thật và transport kiểm thử để kiểm sender lạ, payload lỗi, response cũ và cleanup. Dòng `Invalid IPC sender` trong ca âm là kết quả từ chối được mong đợi. Đây không phải test server qua TCP/TLS.

**Tích hợp router đã hoàn tất theo yêu cầu:** `ACTION_LIST_MY_EXAMS` → `handle_list_my_exams`, `ACTION_GET_HISTORY` → `handle_get_history`. Giữ guard HELLO/phiên, validator T03 và cơ chế xếp response trước event hiện có. Không sửa net/app, timer, ghi/chấm bài, GET_ROOM_RESULTS hoặc schema. `make -C server test-history-network` chạy 4 ca TLS trên DB/cổng/chứng chỉ tạm: guard và payload, phân trang/quyền cá nhân kể cả admin, null practice, nộp sớm/phòng running, snapshot sau sửa kho, timeout/event đúng một lần và trang vượt frame không làm hỏng kết nối. Ca timeout có thể do timer hoặc request đọc hoàn tất; test C riêng xác minh nhánh service giữ EventBatch sau COMMIT khi đọc/encode lỗi, chưa có fault injection tương đương qua TLS.


## Giao diện lịch sử và thống kê cá nhân (phần T15.2)

`/app/history` dùng bố cục từ FE Prototype: bộ lọc chế độ/thời gian, bốn thẻ thống kê, biểu đồ Chart.js theo ngày, thống kê theo chế độ, bảng 8 bài/trang dùng pagination shadcn và dialog kết quả. Source prototype không bị sửa. Giao diện dùng `window.desktop.getHistory`, không dùng mock trong runtime, không đọc DB hoặc token từ Renderer.

HistoryStore tải tuần tự GET_HISTORY với limit=100 đến hết has_more, hiển thị tiến độ tải toàn bộ và chỉ công bố thống kê khi đủ các trang. Nếu nhiều trang, đọc lại trang đầu để phát hiện dữ liệu thay đổi; trùng ID/trang sai hoặc trang đầu đổi thì yêu cầu tải lại, không âm thầm bỏ trùng và báo tổng thiếu. Lỗi ở trang sau không hiển thị thống kê một phần. Tỷ lệ đúng là tổng câu đúng / tổng số câu, chưa quy đổi điểm JLPT; thời gian là chênh lệch bắt đầu–nộp, không suy đoán thời gian tương tác thực tế.

Lọc thời gian theo thời điểm nộp, ngày của biểu đồ theo múi giờ máy người xem. Đổi tài khoản/kết nối hoặc đóng trang hủy nhận kết quả cũ; reconnect và EXAM_CLOSED đọc lại lịch sử. F5 tải lại từ server. Nút Tải lại/Thử lại đọc mới; không phát lại thao tác ghi. Mất kết nối/lỗi/không có kết quả đều có thông báo riêng, không lộ lỗi SQL/đường dẫn. Không lưu kết quả cá nhân vào localStorage.

Chạy app với DB hiện có: build lại server bằng `make -C server`, khởi động lại server bằng lệnh/cấu hình DB đang dùng, trong client chạy `npm install` rồi `npm run dev`, kết nối/đăng nhập và chọn **Lịch sử & thống kê**. Không chạy init_db hoặc seed lại DB đang dùng. Các bài đã nộp của tài khoản hiện tại sẽ xuất hiện; tài khoản chưa nộp bài có trạng thái rỗng.

Kiểm thử thêm:

```bash
# Gốc repo, WSL/Linux; chỉ DB tạm
make -C server test-history-network
make -C server test-network
```

```powershell
# Thư mục client
npm run test:history:ui
npm run build
npm run test:history:ui:electron
```

Có 10 regression cho store/thống kê/miền timestamp: tải hơn 100 bài, lỗi trang sau, đổi tài khoản/máy chủ, response cũ, cleanup, retry, trang bị dịch chuyển và tỷ lệ có trọng số. Test Electron dùng Renderer/Chart.js/Preload/IPC/Main và C TLS thật, tạo 105 kết quả trên DB tạm, kiểm bộ lọc, bảng/phân trang, dialog, F5, viewport 820px, lỗi/thử lại và đổi sang tài khoản rỗng. Ảnh kiểm tra tại `client/out/history-ui-desktop.png`. Test mạng riêng bao phủ LIST_MY_EXAMS; UI lịch sử chỉ gọi GET_HISTORY.

Hai regression timestamp mới dùng validator response hiện có để xác nhận các mốc 0, biên Date, biên+1 và MAX_SAFE_INTEGER vẫn đúng contract. Formatter trả “Không hiển thị được thời điểm” khi không tạo được ngày; không ném RangeError, không cắt/clamp timestamp hoặc bỏ bài khỏi tổng. Series chỉ nhận ngày biểu diễn được, biểu đồ ghi rõ số bài không vẽ; bảng/dialog và thống kê giữ các bài đó. Trường hợp toàn bộ ngày vượt miền vẫn có bảng và tổng đầy đủ.

Regression Electron kiểm mở kết quả từ trang bảng thứ hai rồi đóng bằng Escape và nút X, xác nhận document.activeElement trở về chính button mở. Chỉ khôi phục focus khi button còn gắn trong DOM và đang dùng được, tránh focus phần tử cũ sau khi đổi dữ liệu/trang. Kiểm tra thêm bảng, dialog và Chart.js với một/toàn bộ timestamp cực trị được tiêm ở seam transport; đây là kiểm UI qua IPC/Main, không phải seed timestamp cực trị vào DB TLS. Baseline 105 kết quả vẫn chạy xuyên C TLS thật. Hai bản sửa không đổi server/router, schema hoặc protocol của Quân.

Phần này hoàn tất màn lịch sử/thống kê cá nhân và dialog tóm tắt kết quả. Page kết quả phòng, getRoomResults client và chuyển từ player tới kết quả vẫn thuộc phần T15.2/T14 còn lại; không đánh dấu hoàn tất toàn bộ T15.2.


## Admin ngân hàng end-to-end T09.2.7/T09.2.8

Phần quản lý kho đã nối đủ 13 action BANK_* từ UI qua Preload/IPC/Main tới C TLS, DB và tệp media. Đăng nhập bằng tài khoản admin hiện có rồi mở **Quản lý kho** ở sidebar. User thường không có menu; gọi IPC hoặc gửi request trực tiếp vẫn bị kiểm quyền. Role được kiểm lại từ DB ở mỗi request; không có cơ chế tự cấp admin hoặc tài khoản demo mặc định.

Chạy server đã build từ gốc repo trong WSL/Linux, dùng **DB và media_root hiện hữu của bạn**. Giữ nguyên đường dẫn DB, chứng chỉ và media_root đang dùng; storage_key trong DB là đường dẫn tương đối bên dưới root này. Không đổi root sang thư mục rỗng, không tạo lại DB, không chạy seed để dùng UI. Nếu chỉ thêm code, dừng server cũ, build lại bằng `make -C server`, rồi chạy lại lệnh cũ với các đường dẫn đó. Client: `cd client`, `npm run dev`, mở cài đặt máy chủ, nhập địa chỉ/cổng và chủ động kết nối như trước.

- **Nhóm câu hỏi:** lọc/phân trang; thêm/sửa nhóm nháp hoặc active; instructions, transcript, tư liệu, câu hỏi, lựa chọn và đáp án. Có editor nội dung V1 và xem trước. Khi sửa nhóm đã được đề tham chiếu, server tạo phiên bản mới và UI chuyển đúng ID trả về; snapshot/đáp án/kết quả đề cũ không đổi. Phòng chờ sử dụng kho hiện tại khi bắt đầu theo dịch vụ ghép có sẵn.
- **Chủ đề:** thêm và đổi tên; giữ ID, không có xóa chủ đề.
- **Media:** upload tạo asset mới, chọn asset cũ hoặc xem trước ảnh/âm thanh. Bytes được lưu thành tệp nhị phân trên server; base64 chỉ dùng cho chunk TCP, không lưu tệp thành JSON. Main và UI giới hạn upload/preview 100 MiB, kiểm offset/size/hash. MIME/header được server kiểm; tệp có header hợp lệ nhưng nội dung không giải mã được sẽ được UI báo lỗi xem trước. Không có xóa/ghi đè tệp cũ.
- Khi kết quả ghi chưa xác định, UI yêu cầu kiểm tra kho trước khi thao tác lại; không tự gửi lại CREATE/UPDATE/FINISH. Hủy upload và rời trang chỉ cleanup best-effort đúng phiên/kết nối. FINISH đã gửi có thể hoàn tất trên server; tải lại media để đối soát.

Kiểm thử dùng DB, tài khoản, chứng chỉ và media_root **tạm**, không đụng dữ liệu đang chạy:

```bash
# Gốc repo trong WSL/Linux
make -C server all test
python3 -B server/sql/test_schema.py
make -C server test-bank-admin-network
make -C server test-network
```

```powershell
# Thư mục client, Node/Electron đã cài theo hướng dẫn chung
npm run test:contracts
npm run test:bank
npm run build
npm run test:bank:electron
```

`bank_admin_network_test.py` có sáu ca TLS: guard/quyền hiện tại cho 15 action, transaction/version/snapshot/kết quả, PNG/WAV upload/preview/hủy và quyền sở hữu upload, phòng chờ ghép lại/draft bật thất bại rollback. Các trường hợp schema/readiness/content/media bất biến tiếp tục nằm trong các suite C và SQLite sẵn có. `bank.test.cjs` có 16 regression: payload/quyền, stale/uncertain, auth lỗi, chunk/hash, hủy, mất FINISH, trang metadata ngắn, kích thước, position v6 và save sau khi unmount.

Electron kiểm UI thật → Preload/IPC/Main → C TLS/DB/tệp: user thường và hạ role, tạo/đổi tên chủ đề, tạo nhóm và phiên bản tham chiếu, preview nội dung, upload ảnh PNG/âm thanh WAV và decode thực, picker, thu hồi Blob URL, phân trang/lọc/F5, viewport 900px, sender lạ và chuyển trang khi save đang chờ. Ảnh kiểm tra: `client/out/bank-admin-ui.png`. Test sửa nhóm đang thi còn xác nhận chấm theo đáp án snapshot cũ và đọc lịch sử đúng; đây không phải triển khai màn hình player T14.

Có thể chạy cùng sáu ca TLS dưới ASan/UBSan trong build riêng:

```bash
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
make -C server -j2 BUILD_DIR=build/t09-admin-asan \
  CFLAGS="-std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie" \
  LDFLAGS="-fsanitize=address,undefined -no-pie" test-bank-admin-network
```

Phạm vi tích hợp ở app/router/net chỉ là route admin và vòng đời upload registry/expire; không sửa planner, scorer, schema, giao thức thi hoặc thuật toán timer của Quân. Chưa có optimistic locking cho nhiều admin cùng sửa (contract V1); không thêm bảo đảm đồng bộ ngoài contract. GET_EXAM_ANSWERS/player/phục hồi bài, START_PRACTICE và kết quả player thuộc các task tương ứng, không đánh dấu hoàn thành theo admin.


### Tránh tải readiness toàn kho khi mở trang admin

Kho mock 9.960 nhóm làm truy vấn LEFT JOIN bank_ready_groups cũ materialize readiness của toàn kho trước LIMIT. Danh sách admin hiện lấy nhóm theo bộ lọc/thứ tự/phân trang trước, rồi bind group_id cụ thể khi đọc readiness từng nhóm trong trang; summary/chi tiết cũng bind ID hằng, không dùng outer correlated ID để lọc view. Các phép đọc vẫn ở cùng transaction/snapshot và dùng nguyên view/readiness chuẩn, không cache cờ hoặc đổi quy tắc bộ ghép.

`bank_groups_test.c` có thêm regression kho 1.000 nhóm với ngân sách SQLite VM (không phụ thuộc tốc độ máy), kiểm trang 12 nhóm và helper summary/readiness. Suite admin TLS thêm kho tạm 9.960 nhóm/13.140 câu, đọc trang đầu/trang sau/trang cuối và chi tiết với timeout socket 3 giây. Sau khi cập nhật code, phải dừng rồi build/chạy lại server để binary đang phục vụ có truy vấn mới; chỉ F5 client không thay server cũ. DB/media hiện hữu được giữ nguyên, không cần seed lại.


### UI câu đơn và nhóm câu hỏi

Tab **Câu hỏi** dùng cùng danh sách admin, phân trang và bộ lọc server. Item nhiều câu hoặc nhóm nháp rỗng hiển thị **Nhóm #ID**. Với một câu có dạng JLPT, phải đối chiếu selection_unit từ catalog: group vẫn hiển thị **Nhóm #ID · 1 câu**, question mới là **Câu đơn #ID**; không suy loại từ số câu hoặc tên chủ đề. Câu custom chưa gắn dạng chỉ dùng form câu đơn khi đúng một câu và không có stimuli chung. Không lọc loại bằng cách chỉ lọc trang đang có, vì như vậy sẽ làm sai phân trang server. Có hai lối thêm rõ ràng: **Thêm câu đơn** (`/app/bank/questions/new`) và **Thêm nhóm câu hỏi** (`/app/bank/groups/new`). URL chỉnh sửa hiện hữu `/app/bank/groups/:groupId` vẫn hoạt động; form chọn chế độ theo cùng classifier catalog/structure với danh sách. Nhóm một câu dạng text_grammar, đọc hoặc nghe chọn theo group vẫn mở form nhóm sau lưu và F5.

Form câu đơn chỉ có một câu, không có nút thêm/xóa/sắp thứ tự câu; nút bật/tắt áp dụng đồng thời trạng thái aggregate và câu đó khi người dùng đổi nó. Nội dung/đáp án văn bản đơn giản dùng textarea trực tiếp. Nút **Định dạng, ảnh và âm thanh** mở editor V1 đầy đủ. Document nhiều node hoặc định dạng phức tạp mở editor đầy đủ ngay, không chuyển thành văn bản thuần.

Hướng dẫn, transcript, ngữ liệu và độ khó nhóm nằm trong phần nâng cao của câu đơn; phần này tự mở khi dữ liệu đã có các nội dung đó. Không xóa hoặc bỏ các trường ẩn khỏi payload. Dạng JLPT chọn theo nhóm vẫn có thông báo đặt độ khó nhóm trong phần nâng cao. **Chuyển thành nhóm câu hỏi** mở quản lý nhiều câu mà giữ nguyên dữ liệu đang nhập; chỉ có thể dùng lại form câu đơn khi classifier xác nhận là câu đơn; một câu thuộc dạng chọn theo nhóm không có nút chuyển sang form câu đơn. Đổi dạng từ question sang group sẽ mở form nhóm, giữ nội dung đang nhập; không tự xóa câu để chuyển chế độ. Form nhóm giữ ngữ liệu chung và thêm/bớt/sắp thứ tự câu như trước.

Đây chỉ là cách trình bày UI: câu đơn vẫn gửi BANK_CREATE_GROUP/BANK_UPDATE_GROUP với aggregate có một câu. Không thêm kind/flag/bảng/cột hoặc action mới, không migrate/seed DB, không đổi API Main/Preload, versioning hoặc readiness. Test Electron bổ sung tạo/lưu/mở lại câu đơn qua TLS, form gọn, chuyển chế độ không mất nội dung/media, tạo nhóm hai câu có ngữ liệu và nhãn danh sách. Regression model xác nhận nhận diện một/nhiều/không câu, mở phần nâng cao với dữ liệu cũ và không làm phẳng rich document. Ảnh kiểm tra: `client/out/bank-single-form.png`, `client/out/bank-group-form.png`.


### Chuẩn hoá chủ đề kho mock theo bốn category JLPT

Seeder hiện dùng bốn tên Từ vựng, Ngữ pháp, Đọc hiểu, Nghe hiểu và ánh xạ từ category trong catalog DB v6. Độ phủ giữ 83 tổ hợp cấp–dạng × 5 mức khó × 24 mẫu = 9.960 nhóm/13.140 câu; chạy lại không tạo trùng. Mặc định vẫn chỉ thêm dữ liệu, không sửa kho có sẵn. Với kho cũ 12 chủ đề, `--normalize-legacy-topics` tạo backup SQLite vào server/data/backups rồi chuẩn hoá topic và nhãn mock trong transaction. Giữ group/question IDs, đáp án/nội dung, flags, asset bytes/metadata, tài khoản/phiên, exams/sections/snapshot và attempts/answers. ID topic mà bài đã bắt đầu tham chiếu được giữ để đặt tên chuẩn; tên chủ đề tra cứu của bài cũ do đó có thể đổi, nhưng hàng bài/snapshot/kết quả không bị sửa. Không cập nhật schema/protocol hoặc planner.

Sáu test seed bao phủ category đúng, idempotency, media thật, rollback, refresh view v6, backup/phân loại lại mock có bài đã bắt đầu và từ chối chủ đề có nội dung riêng hoặc bài chờ. Chế độ test kho rộng T13 dùng Từ vựng cho custom, Đọc hiểu/Nghe hiểu cho dạng media phù hợp; quota theo nhóm kiểm số câu thực từ các nhóm được chọn, không giả định hai nhóm luôn có đúng ba câu. Xem server/sql/README.md để chạy và các điều kiện từ chối chuẩn hoá.


### Regression phân loại theo catalog, kể cả nhóm một câu

Nguồn phân loại chung nằm tại client/src/renderer/features/bank/model/classification.ts. Khi xem Tất cả, BankGroupSummary chưa có question_type/selection_unit, nên Renderer đọc chi tiết bằng getBankGroup hiện có **chỉ cho các item một câu trong trang hiện tại**, tối đa ba yêu cầu cùng lúc, rồi đối chiếu catalog từ getBankTypeCatalog. Item nhiều câu/rỗng là nhóm mà không cần đọc bổ sung. Khi request có entry_kind, server đã phân loại theo catalog trước phân trang nên UI dùng loại đã được server lọc, không đọc lại chi tiết từng item. Không thêm trường vào summary/wire hoặc lọc item tại client; offset/limit/has_more/thứ tự/số item của trang được giữ nguyên.

Nếu chi tiết quá frame hoặc nhóm vừa bị xoá, item vẫn nằm trên trang với nhãn trung tính Nội dung #ID và thông báo chưa xác định loại, không gán bừa Câu đơn. Không cache suy đoán qua lần tải lại, tài khoản hoặc kết nối. Lỗi phiên/quyền/mạng tiếp tục theo luồng lỗi đọc hiện có; cleanup của useBankRead abort hàng chờ đọc chi tiết khi đổi trang/bộ lọc hoặc rời workspace. Không sửa DB, seeder, backend hoặc protocol trong lượt sửa phân loại UI này.

29 test bank có regression cho group một câu text_grammar/reading/listening, question một câu, catalog thay selection_unit, thiếu catalog, custom/ngữ liệu, nhóm rỗng/nhiều câu, chi tiết thiếu/quá lớn/không khớp, concurrency, giữ trang và huỷ hàng chờ. Electron tạo nhóm text_grammar một câu qua API thật, kiểm nhãn/nút/form, F5 và lưu vẫn là nhóm; đổi dạng trong form câu đơn mở form nhóm mà không mất nội dung.


### Lọc câu đơn/nhóm trên server bằng entry_kind

Dropdown **Loại nội dung** gửi entry_kind=single/group qua API/IPC cố định hiện có; chọn Tất cả xoá trường khỏi request. Bộ lọc khác giữ nguyên, đổi loại sẽ reset offset về 0. BankFilter dùng thêm enum nội bộ ANY/SINGLE/GROUP ở C; validator TypeScript, parser C và handler trực tiếp kiểm omit so với null/sai enum. Schema DB, view, 42 action và response summary không đổi.

SQL phân loại toàn aggregate theo catalog trước LIMIT/OFFSET, không dựa vào số câu còn khớp bộ lọc chủ đề/độ khó và không chỉ dựa readiness. Các mục rỗng/nhiều câu là nhóm; một câu có dạng theo selection_unit; custom một câu có stimuli chung vẫn là nhóm. UI dùng loại của kết quả entry_kind do server lọc; chỉ trang Tất cả cần bổ sung detail/catalog, không tự bỏ item khỏi trang; has_more/offset/số lượng là kết quả server đã lọc.

Regression C đọc nhóm có thêm lọc single/group xuyên nhiều trang và cuối tập, kết hợp topic/cấp/dạng/độ khó/trạng thái, custom có ngữ liệu và catalog question ưu tiên, omit giữ hành vi cũ, parser→handler→encoder và input sai. Budget VM trên 1.000 nhóm kiểm cả hai loại để tránh tính readiness toàn kho trước LIMIT. Sáu ca TLS bao gồm nhóm một câu, tập xen kẽ và kho tạm 9.960 nhóm với trang đầu/sau/cuối/hết dữ liệu của từng loại. Main/codec/typecheck kiểm trường truyền nguyên vẹn, giá trị sai bị từ chối trước transport. Electron kiểm đổi loại từ trang thứ hai về trang đầu, trang cuối/has_more, nhóm một câu và kết hợp trạng thái.

Sau khi cập nhật phải dừng server cũ, `make -C server` và chạy lại lệnh server cũ với DB/media_root hiện hữu, rồi F5 hoặc khởi động lại client. Không seed, migrate hay tạo lại DB cho tính năng này; server cũ chưa hiểu entry_kind có thể bỏ qua trường và trả tập chưa lọc.


### Thao tác menu Loại nội dung trong Electron

Bộ lọc loại dùng Select/SelectTrigger/SelectContent/SelectItem shadcn hiện có thay cho select HTML native. Ba item Tất cả loại nội dung/Câu đơn/Nhóm câu hỏi luôn có sẵn và enabled; menu render trong DOM qua portal, không phụ thuộc popup native của hệ điều hành. onValueChange giữ nguyên entry_kind và reset trang như trước; không đổi API, schema hoặc dữ liệu.

Regression Electron mở popup bằng trusted Chromium mouse input, kiểm đủ ba option, đóng Escape và trả focus về trigger; mở bằng ArrowDown, di chuyển focus rồi Enter chọn Câu đơn. Các lượt chọn nhóm/câu đơn/tất cả tiếp theo dùng mouse press/release vào option đang render, không dùng setter value/dispatch change trực tiếp cho dropdown này. Sau chọn tiếp tục kiểm dữ liệu/phân trang/bộ lọc trạng thái qua C TLS thật. Input debugger chỉ nằm trong test, không bật trong app sản phẩm. Ảnh kiểm tra menu mở: client/out/bank-kind-dropdown.png. Khi cập nhật UI, F5 hoặc mở lại client để nạp component mới.


### Độ khó theo loại nội dung và toàn bộ dropdown thanh lọc

Toàn bộ bảy trường trong thanh lọc ngân hàng dùng BankFilterSelect bọc Select shadcn (không zoom khi mở/đóng để vị trí option ổn định khi bấm): loại nội dung, trạng thái, chủ đề, trình độ, dạng câu, độ khó câu, độ khó nhóm. Trình độ/dạng/độ khó nhóm vẫn phân biệt Mọi (omit) với Chưa gắn (null), không đổi wire contract. Câu đơn chỉ hiển thị độ khó câu; Nhóm chỉ hiển thị độ khó nhóm; Tất cả hiển thị cả hai. Hai loại có sáu trường nên bố cục desktop là hai hàng ba cột.

updateBankFilter xoá field độ khó không phù hợp ngay khi đổi loại và chuẩn hoá lại trước khi gửi request. Giá trị đã ẩn không tiếp tục lọc ngầm và không tự khôi phục khi quay lại Tất cả. Các field khác giữ nguyên, offset luôn về 0 khi thay bộ lọc. API/raw clients vẫn có thể kết hợp bộ lọc theo protocol; đây là quy tắc UX của thanh lọc, không sửa server/schema hoặc dữ liệu.

Regression model kiểm không mutate input, xoá group_difficulty (kể cả null) khi single, xoá question_difficulty khi group và giữ đúng omit/null của field khác. Electron chọn bằng chuột trên cả bảy popup shadcn; kiểm visibility của hai độ khó, ghi nhận request Main/TLS để xác nhận field ẩn bị loại bỏ, giữ độ khó phù hợp, không khôi phục giá trị cũ, lọc kết hợp và Mọi/Chưa gắn. Escape/focus và phím mũi tên/Enter ở menu loại vẫn được kiểm. Khi cập nhật chỉ cần tải lại client.

### Đổi bộ lọc không hiển thị kết quả cũ trong lúc tải

useBankRead gắn kết quả với dependencies của truy vấn. Khi đổi bộ lọc, trang hoặc ID, dữ liệu/lỗi cũ bị ẩn ngay trong render, trước cả effect tải mới; cleanup bỏ qua response về muộn. Chỉ nút tải lại với cùng truy vấn giữ dữ liệu hiện tại. Danh sách ngân hàng dùng skeleton thay cho dòng Đang tải dữ liệu đứng trên card cũ; không hiện số lượng/phân trang cũ khi chưa có trang mới. Tải lại cùng bộ lọc có chỉ báo Đang cập nhật nhỏ bên cạnh nút.

Catalog chủ đề/dạng được đọc một lần trong vòng đời trang, vẫn có sẵn khi đổi bộ lọc. Trang single/group dùng kết quả entry_kind đã được server phân loại để bỏ các request BANK_GET_GROUP chỉ phục vụ gắn nhãn. Trang Tất cả vẫn đối chiếu catalog/detail như trên. Không thay DB, protocol hoặc server.

Regression model xác nhận trang server đã lọc không gọi detail, giữ nguyên item/offset/has_more và tôn trọng abort. Regression Electron giữ response TLS tại seam Main: chọn Câu đơn chỉ có skeleton, không card Nhóm/số trang cũ/dòng tải cũ; đổi Nhóm rồi Câu đơn khi response Nhóm còn bị giữ và xác nhận response cũ không ghi đè kết quả mới. Bộ đếm kiểm không có detail đọc thừa khi lọc single/group và không tải lại type catalog khi lọc/đổi trang.

### Readiness câu đơn và toast sau lưu

Trang Câu đơn có thể gặp nhiều sentence_composition liên tiếp; view readiness phải kiểm mã dấu sao/ngữ liệu JSON. Trước đây repository gọi view hai lần cho cùng ID để lấy eligible_now và jlpt_options_valid. Nay một scalar subquery lấy jlpt_options_valid: row có boolean 0/1 nghĩa là ready, SQL NULL nghĩa là không có row ready. ID không tồn tại vẫn trả QUESTION_NOT_FOUND; nhóm ready với jlpt_options_valid=false vẫn giữ eligible_now=true. Summary sau ghi cũng dùng cùng helper một lần, trong transaction cũ. Không sửa schema/view readiness, protocol hoặc phần ghép/chấm đề.

Đo chỉ đọc trên DB hiện hữu 9.960 nhóm/13.140 câu, trang 12 câu đơn #9880…#9869: lấy ID khoảng 2,4 ms; riêng readiness giảm từ khoảng 2.758 ms còn 1.380 ms trong một lượt đo trên máy phát triển. Đây là số đo SQL, không phải cam kết thời gian UI/mạng; phép kiểm JSON của view vẫn có chi phí. Regression C dùng kho 1.000 nhóm và câu sentence_composition có bốn blank/star để so ngân sách VM của readiness/summary với một lần đọc view chuẩn, cho phép overhead nhưng bắt được việc tính view hai lần. Các ca ready/không ready/thiếu ID và nullable flag hiện có vẫn áp dụng.

Thông báo lưu câu đơn, nhóm và tạo phiên bản dùng toast.success của Sonner hiện có sau khi Main trả thành công. Không còn banner bankNotice trong form hoặc lưu thông báo vào navigation state, nên F5/quay lại không phát lại thông báo. Điều hướng tới ID mới và cơ chế phiên bản/giữ đề cũ giữ nguyên. Regression Electron kiểm success toast, không có banner thành công và F5 không phát lại.

Sau cập nhật cần build lại và khởi động lại server với DB/media_root hiện hữu để dùng truy vấn mới, rồi F5 client. Không seed/migrate/tạo lại DB.

### Độ khó câu đơn trong danh sách ngân hàng

BankGroupSummary bổ sung question_difficulty: độ khó của câu duy nhất nếu question_count=1, null với aggregate rỗng/nhiều câu. Trường difficulty vẫn là độ khó nhóm, không đổi ý nghĩa. Hai SELECT summary/list lấy question_difficulty từ questions trong cùng snapshot, chỉ cho item trả về; không thêm request BANK_GET_GROUP, không đổi schema hay cách phân loại theo catalog. Nhóm một câu vẫn hiển thị difficulty nhóm; Câu đơn hiển thị question_difficulty cạnh tiêu đề.

Protocol và model TypeScript đánh dấu extension optional để đọc được summary từ server cũ. Server mới luôn gửi field trong BANK_LIST_GROUPS và BANK_SET_GROUP_ACTIVE. Validator kiểm miền 1..5 và quan hệ với question_count; null chỉ hợp lệ cho aggregate không có đúng một câu. Nếu server cũ omit field, UI báo Chưa tải được độ khó, không suy từ difficulty nhóm hay bộ lọc. Cần build/khởi động lại server và F5 client để nhận trường mới; không seed hoặc migrate DB.

Regression C (18 nhóm test bank-groups) kiểm độ khó câu=1 khác độ khó nhóm=5, singleton group và aggregate nhiều/rỗng, summary sau ghi và JSON handler/encoder. Regression protocol TS kiểm summary cũ/mới, null, sai kiểu/miền và metadata không nhất quán trên cả hai action. Electron kiểm một câu có group difficulty=5 nhưng hiển thị Độ khó 1, đồng thời giữ assertion không đọc chi tiết thừa khi lọc Câu đơn/Nhóm.

### Form biên soạn theo dạng bài (admin)

Form dùng toàn bộ chiều rộng; tiêu đề và các nút cuộn theo trang, không sticky/overlay lên nội dung. Theo phản hồi UI, bỏ cột preview và tab preview cạnh form; chỉ nút Xem trước nội dung mở Dialog riêng. Preview lấy ngữ liệu chung và câu đang chọn, không đưa transcript hoặc đáp án đúng vào nội dung thí sinh. Single hiển thị phân loại → nội dung → đáp án trước; không có độ khó nhóm. Hướng dẫn/ngữ liệu bổ sung và thao tác chuyển form nằm trong details cuối trang, thu gọn khi mở. Giá trị gốc trong details vẫn giữ nguyên khi lưu, không tự xoá transcript/hướng dẫn/difficulty cũ. Transcript hiển thị cho dạng nghe hoặc khi dữ liệu cũ đã có, để vẫn sửa được mà không mất dữ liệu.

Trình độ/dạng/chủ đề/độ khó và loại node dùng Select shadcn; công tắc dùng Switch hiện có. Catalog server quyết định levels, selection_unit và option_count. Đổi trình độ ưu tiên giữ dạng còn hợp lệ. Đổi dạng giữ prompt, lựa chọn có nội dung, target và đáp án đúng; chỉ options hoàn toàn rỗng của câu mới được tự chuyển sang mẫu 3/4. Khi lựa chọn cũ không đúng mẫu, hiển thị cảnh báo và nút áp mẫu có confirm trước khi cắt lựa chọn/chuyển number_only. Hủy confirm giữ nguyên draft. Không tự chuyển topic theo category vì topic và loại JLPT là hai trường độc lập của protocol.

sentence_composition có nút thêm bốn blank/star trong cùng paragraph và bộ chọn vị trí ★. Di chuyển sao giữ nguyên ID, các node/định dạng khác và cập nhật target_ref_id. Prompt cũ không đúng bốn vị trí cùng parent được giữ ở editor đầy đủ để kiểm tra, không bị thay âm thầm. Text grammar có nút chèn blank tại con trỏ trong đoạn văn, picker target chỉ lấy blank trong stimuli. Các dạng khác lấy marked/blank/star hợp lệ trong prompt của chính câu hoặc stimuli; không dùng ID từ instructions/options/câu khác. Chèn blank/marked/ruby dùng ID tự sinh, phần mã liên kết kỹ thuật thu gọn. Văn bản/ruby/bảng/ảnh/âm thanh hiện có vẫn được biên tập theo cây node, không flatten dữ liệu cũ.

Nhóm dùng các nút Câu 1, Câu 2… chọn một câu để biên tập, hỗ trợ thêm/xoá/đổi thứ tự; thêm câu giữ phân loại và mẫu lựa chọn của câu hiện tại nhưng không sao chép nội dung/ID node/target. Khu ngữ liệu đổi nhãn theo reading/text_grammar/listening; nghe có nút chọn audio trực tiếp, listening_utterance thêm ảnh, transcript chỉ admin. Hai dạng catalog 3 lựa chọn dùng number_only; các dạng khác gợi ý bốn lựa chọn. Reading_integrated hướng dẫn hai đoạn đọc. Chuẩn lưu nháp inactive và server readiness vẫn theo protocol, không siết số lựa chọn của custom thành JLPT.

authoringIssues trả field/message để hiển thị lỗi cạnh nội dung và bản tóm tắt có nút đi tới lỗi đầu tiên; nếu lỗi ở câu khác sẽ chuyển câu rồi focus đúng control. Kiểm tra liên kết/trùng ID cả với nháp; các yêu cầu sẵn sàng như audio/ảnh/hai đoạn đọc chỉ kiểm trước khi bật. Main/server vẫn xác minh toàn bộ input. Không sửa schema, protocol hoặc router/net/service của Quân trong lượt làm form.

Kiểm thử:

```bash
cd client
npm run test:bank
npm run build
npm run test:bank:authoring
npm run test:bank:electron
```

29 test model/Main có bốn nhóm authoring mới: đổi dạng giữ rich content, thao tác star giữ ID, target đúng nguồn, và yêu cầu theo dạng/nháp. Suite authoring Electron tạo draft thực cho đủ 21 dạng từ catalog, so loại single/group, số lựa chọn, transcript; kiểm star → save/F5, blank ngữ liệu → target → save, chuyển câu không mất draft, hủy/áp mẫu 3 lựa chọn, feedback/focus, đọc tổng hợp hai đoạn, picker audio/ảnh thật, preview không lộ transcript và viewport hẹp. Header được đo cuộn theo trang và không có sidebar preview. Test dùng DB/media/userData tạm; không seed/sửa DB người dùng. Harness giữ process sống qua cleanup để lỗi test trả exit code thất bại chính xác.

### Sáu bộ soạn và media trực tiếp theo catalog

Lượt tách editor tiếp theo thay phần nhập tổng quát bằng sáu component thực trong `client/src/renderer/features/bank/components/authoring/`: TextChoiceEditor (7 dạng), SentenceCompositionEditor (1), ClozePassageEditor (1), ReadingGroupEditor (6), ListeningChoiceEditor (3), ListeningNumberedEditor (3). QuestionAuthor chỉ chọn editor và nối QuestionMetadataFields. Bảng ánh xạ đầy đủ, vị trí media và nguồn đối chiếu tại [bank-authoring-design.md](bank-authoring-design.md). Câu custom dùng nhánh riêng của TextChoiceEditor, không tính thành dạng catalog thứ 22.

`authoringPolicy.ts` ánh xạ mã dạng → family/variant/capability/presentation mặc định; không đoán theo label hoặc số lựa chọn. Catalog server vẫn là nguồn cấp độ, option_count và selection_unit. Outline mặc định bốn số; utterance/quick ba số; integrated chọn content hoặc number_only cho từng câu. Chuyển trình độ/dạng chỉ tự áp mẫu khi choices mới hoàn toàn rỗng; dữ liệu cũ/rich giữ nguyên và chỉ chuyển mẫu có xác nhận. Thay đổi cách hiển thị đáp án không sửa DB/protocol hoặc thêm audio_url bên ngoài ContentDocument.

`MediaAttachmentField` thao tác trên document đúng đích: audio/ảnh dùng chung ở stimuli, media riêng từng câu ở prompt, ảnh đáp án ở content option. Có nút thêm trực tiếp, xem/nghe thử, thay, bỏ và mô tả ảnh. Xóa khỏi nội dung chỉ bỏ tham chiếu, không xóa asset/file phiên bản. `documentMedia.ts` tìm path lồng nhau và cập nhật đúng node, giữ text/ruby/marked/ID/bảng/thuộc tính và thứ tự, kể cả một file được tham chiếu nhiều lần. Bỏ ảnh cuối trong choice vẫn tạo input content hợp lệ để có thể lưu nháp. Các node ảnh/audio cũ ngoài mẫu vẫn được giữ và có thể chỉnh sửa.

Ngữ liệu do SharedMaterialsEditor điều phối theo dạng. Reading comparison giữ ngữ liệu A/B; reading information có nút thêm ảnh tài liệu/bảng và TableEditor nhập từng ô/thêm-xóa hàng/cột. PassageEditor/ContentEditor chỉnh text mà giữ nguyên bảng và media trong cùng document, không chép riêng phần văn bản rồi ghi đè các block còn lại. Cấu trúc bảng cũ không đúng hàng/ô chuẩn đi qua editor cây để không làm mất dữ liệu. Các loại node nâng cao vẫn có sẵn khi cần; khả năng nhập chính truyền qua props tools/rows/mediaManaged/tablesManaged.

authoringIssues giữ ngữ nghĩa readiness hiện hữu: audio/ảnh chính có thể ở bất kỳ prompt hoặc stimulus nào của nhóm (hỗ trợ nhóm cũ đặt audio chung ở prompt câu đầu), không tính media nằm trong option/instructions để thỏa điều kiện bài nghe. Nháp inactive được lưu một lựa chọn hợp lệ; nhóm bật vẫn cần đủ readiness phía server. Target sao chỉ lấy star trong prompt chính câu, không lấy sao từ stimulus; text grammar chỉ lấy blank từ stimulus. Mọi thao tác lưu, phiên bản, toast, quyền và snapshot dùng luồng Main/server cũ.

Kiểm tra lượt này: 29 test model/Main; build/typecheck; Electron authoring đủ sáu family/21 dạng và roundtrip media từng đích, ảnh+bảng, outline 4 số, integrated nhiều câu/content-number_only hỗn hợp; Electron admin E2E hiện hữu cho version/snapshot/quyền/filter/F5. Không cần rebuild server, seed hoặc migrate DB cho lượt tách Renderer này; tải lại client để nạp UI mới.


### Chủ đề chỉ đọc và xác nhận trong giao diện kho

Theo phạm vi cập nhật, kho chỉ dùng bốn chủ đề Từ vựng, Ngữ pháp, Đọc hiểu và Nghe hiểu. Bỏ tab/màn CRUD Chủ đề; URL `/app/bank/topics` chuyển về danh sách câu hỏi. Gỡ BANK_CREATE_TOPIC/BANK_UPDATE_TOPIC khỏi wire, validation, handler đăng ký route, Main/IPC/Preload và DesktopAPI. Tên action cũ trả UNKNOWN_ACTION; giữ hai API đọc BANK_LIST_TOPICS/LIST_TOPICS và ID DB hiện có cho bộ lọc, tạo câu hỏi và tạo đề. Các mô tả CRUD chủ đề ở phần T09.2.2 cũ là lịch sử, không còn là API được hỗ trợ. Không sửa schema, không xoá/chuyển ID dữ liệu đang dùng; init_db.py tạo DB mới có sẵn bốn chủ đề, cả với và không có --demo, không thay file DB có sẵn.

Kho không còn dùng window.confirm. BankConfirmProvider dùng AlertDialog, nút hủy nhận focus, Escape tương đương hủy; “Ở lại” giữ nguyên bản nháp, “Bỏ thay đổi và rời” mới bỏ thay đổi. Xoá câu/ngữ liệu/bảng/tệp và chuyển mẫu đáp án dùng chung dialog này; không xoá dữ liệu âm thầm hoặc dùng toast để xin xác nhận. Không thay transport/net; router chỉ gỡ hai dòng đăng ký handler cũ.

Regression `npm --prefix client run test:bank:topics-ui` kiểm không có tab/API ghi, redirect URL cũ, danh sách bốn chủ đề, focus, cancel/Escape giữ bản nháp và chấp nhận rời trang; chặn native confirm để phát hiện hồi quy. Test authoring dùng nút xác nhận thật cho áp mẫu và bỏ media. Contract còn 42 action (29 gốc + 13 BANK_*); TLS kiểm action cũ bị từ chối, đọc role hiện tại và các luồng kho/phòng/media vẫn hoạt động. Sau cập nhật cần khởi động lại server đang chạy và mở lại client để nạp Main/Preload mới; không khởi tạo lại hoặc seed đè DB người dùng.

Regression nhanh `npm --prefix client run test:bank:choice-confirm` kiểm dropdown nghe tổng hợp mở dialog, chỉ chuyển từ chữ/ảnh sang bốn số sau khi chấp nhận. Helper dropdown đợi quyết định của dialog trước khi so giá trị, không bỏ qua bước xác nhận hoặc gọi native confirm.

### Giao diện Media đồng bộ kho câu hỏi

Media dùng hàng gọn, hai cột ở màn hình rộng/một cột khi hẹp, cùng border/radius/khoảng cách và toolbar/pager với danh sách câu hỏi. Nút “Tải tệp lên” tiếng Việt thay file input mặc định; hỗ trợ bàn phím, chặn thao tác lặp trong khi đọc/tải tệp. Tải thành công dùng toast ngắn, không hiện mô tả phiên bản kỹ thuật. Có skeleton khi mở/chuyển trang, refresh cùng trang giữ danh sách, preview chỉ mở theo yêu cầu. Giữ API, phân trang server, kiểm quyền, giới hạn tệp, picker và thu hồi Blob URL. Không đổi DB/protocol/net. `npm --prefix client run test:bank:media-ui` kiểm upload PNG/WAV và giải mã thật, chọn tệp/lưu vào câu hỏi, URL cleanup, tệp rỗng và bố cục hai/một cột không tràn ngang.

Nút “Xem tệp” trong Media mở Dialog giữa màn hình, tự tải ảnh hoặc trình phát âm thanh; không mở rộng hàng danh sách, không tự phát âm thanh. Modal có nút đóng/Escape, trả focus về nút mở và huỷ Blob URL/tài nguyên khi đóng. Trạng thái tải/lỗi và nút thử lại nằm trong modal. Regression media-ui kiểm vị trí giữa màn hình, chiều cao hàng giữ nguyên, giải mã PNG/WAV thật và cleanup khi đóng. Không đổi API, DB hay protocol.

Preview tự tải trì hoãn việc gọi IPC qua một microtask và kiểm hiệu ứng còn hoạt động trước khi tải. Điều này tránh lượt setup đầu đã bị cleanup của React StrictMode dev chiếm khoá preview ở Main rồi làm lượt setup tiếp theo lỗi. Giữ nguyên khoá Main; đóng trong lúc tải bỏ bytes trả muộn, đóng sau tải thu hồi Blob URL. Lỗi hữu ích từ API được giữ trong modal. `npm --prefix client run test:bank:preview` có bốn regression cho StrictMode setup/cleanup/setup, đóng trước khi tải, đóng giữa lúc tải và thông báo lỗi từ server.

`npm --prefix client run test:bank:preview:electron` tải WAV/PNG qua TLS thật, mở modal, kiểm WAV giải mã và play với currentTime tiến lên (thẻ audio được mute riêng trong test), kiểm PNG giải mã, đóng bằng Escape và thu hồi URL. Không thay âm lượng hệ thống.


Bộ chọn phân loại trong editor theo thứ tự Trình độ → Chủ đề → Dạng câu → Độ khó. Danh sách dạng lấy category/levels từ BANK_GET_TYPE_CATALOG, đối chiếu bốn tên chủ đề, không hardcode ID hoặc tự chọn dạng đầu tiên. 21 tên dạng hiển thị đúng bảng server/sql/README.md. Đổi cấp/chủ đề chỉ giữ dạng cũ nếu còn hợp lệ; nội dung, media, target, lựa chọn và đáp án vẫn giữ. Trình độ chưa chọn dạng được giữ riêng trong state UI và đi theo câu khi chọn/thêm/sắp xếp/xóa; không gửi cặp level/type chưa hoàn chỉnh lên wire. Save chặn lựa chọn còn thiếu hoặc dữ liệu cũ sai chủ đề. DB/protocol và phần net không đổi.

Regression: test:bank có 29 test; test:bank:classification kiểm UI/phím/chuột, lưu/F5, chặn lưu dở/sai chủ đề và giữ draft khi chuyển/sắp xếp/xóa câu. test_catalog_readme.py so đủ 21 tên, bốn nhóm và 83 cặp cấp/dạng giữa README, schema và UI. Đã seed riêng 22 media (11 ảnh, 11 audio tiếng Nhật) vào DB người dùng, tổng 24; không sửa nhóm/câu/tài khoản/đề cũ.

## Chốt V1 phía server của Quân

Bằng chứng và phạm vi nghiệm thu ở [server-v1-acceptance.md](server-v1-acceptance.md); cách dựng server từ checkout mới, TLS và hai máy ở [server-deployment.md](server-deployment.md).

```sh
make -C server test-server-acceptance
make -C server test-business-load
# Đo riêng, tránh chạy đồng thời compiler/công cụ tải khác khi so sánh kết quả.
python3 -B server/tests/business_load_test.py --rounds 3 --questions 60 --output server/build/business-load.json
```

`server_acceptance_test.py` kiểm log đăng nhập/resume/logout, sự kiện đã commit một lần, thông tin bí mật không vào log/payload công khai, rollback ở bước ghi và COMMIT, thứ tự request cùng socket và PING từ socket khác trước backlog LOGIN; giữ timeout frame dở, đóng kết nối vượt queue và giải phóng FIFO khi disconnect. Log chỉ ghi thông điệp cố định, action được chuẩn hóa từ enum; không dump payload hoặc lỗi thư viện/SQL.

`business_load_test.py` dùng đúng 50 kết nối TLS đã xác minh, mặc định ba vòng, mỗi phòng 60 câu. Mỗi vòng đo 49 START_ROOM, 49 UPDATE_ANSWER và 49 SUBMIT_EXAM đồng thời, rồi hỗn hợp 12 START_ROOM + 12 SUBMIT_EXAM + 25 LOGIN. Một kết nối độc lập gửi PING trong từng đợt và sở hữu phòng ngắn do fixture chuẩn bị; kiểm DB đóng/nộp đúng deadline, event riêng và không lặp. Công cụ dùng barrier/process select để gửi đủ request trước khi thả server, không giả lập response. Request latency gồm thời gian đồng bộ barrier; p95 với ba mẫu probe là mẫu lớn nhất. Giới hạn hồi quy của phòng sentinel là closed_at trễ không quá ba giây trên máy local, không phải SLA cho mạng LAN. Tất cả dữ liệu trong DB tạm.

Server giữ một luồng cho DB/session và socket. FIFO nghiệp vụ có giới hạn 4 MiB payload mỗi kết nối; dọn khi disconnect/shutdown. Mỗi vòng đọc socket trước, chạy một request nghiệp vụ luân phiên, ưu tiên queue gửi và kiểm timer sau request. Không sleep chờ xử lý và không dùng worker truy cập SQLite đồng thời. Một handler, băm mật khẩu hoặc lượt codec vẫn chạy đồng bộ; ngân sách 25 ms là mềm, không ngắt transaction hoặc hứa thời gian thực cứng. Credential đã nhận chỉ nằm trong queue RAM có giới hạn đến lúc dispatch/dọn, không ghi queue vào log/đĩa.
