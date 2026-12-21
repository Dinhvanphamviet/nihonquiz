# Bộ soạn câu hỏi tối giản

## Điều chỉnh form đọc và độ khó hiện tại

Đọc ngắn: phân loại bốn ô ở đầu, nhập trực tiếp đoạn đọc/câu hỏi/đáp án; bỏ khối Đoạn đọc dùng chung. Các dạng đọc đều đặt ô chữ trước nút ảnh tùy chọn; thêm đoạn đọc là thao tác chính. Form nhóm đặt độ khó nhóm cùng hàng với ba bộ chọn phân loại, không còn hàng riêng. Bàn giao và regression tại [development.md](development.md#bàn-giao-đọc-ngắn-trực-tiếp-và-hàng-phân-loại-bốn-cột). Các mô tả vị trí control cũ bên dưới được thay thế bởi mục này.

## Quy tắc hiện tại: một điểm tạo, form theo dạng

Một nút **Thêm câu hỏi**, tự chọn đơn/nhóm sau khi chọn cấp/chủ đề/dạng. Đọc ngắn đơn; đọc vừa/dài/tra cứu nhóm; ngữ pháp văn bản/nghe tổng hợp nhóm. Bảng đủ 21 dạng và giới hạn cấp đọc dài ở [bank-authoring-units.md](bank-authoring-units.md). Các mô tả bố cục cũ phía dưới là lịch sử. Giữ DB/protocol/catalog ghép đề và dữ liệu cũ.

## Điều chỉnh mới nhất: nghe từng câu

Sáu dạng nghe mới dùng form từng câu: audio/tranh gắn trực tiếp vào câu, không có audio chung, độ khó nhóm hay nút thêm câu. Độ khó aggregate được xử lý trong model theo độ khó câu, giữ contract/catalog hiện tại. Nhóm nghe cũ nhiều câu và ngữ liệu/audio cũ được bảo toàn, không tự tách dữ liệu. Các mô tả audio chung bên dưới chỉ còn áp dụng dữ liệu cũ. Chi tiết và lệnh test ở [bàn giao nghe từng câu](development.md#bàn-giao-soạn-nghe-từng-câu).

Trạng thái: đã triển khai cả sáu mẫu trong Renderer quản trị kho. Phần này thay thế các đề xuất định dạng/nâng cao trước đây. Catalog DB và tên trong `server/sql/README.md` vẫn là nguồn cho 21 dạng, cấp hợp lệ, số lựa chọn và đơn vị chọn câu/nhóm.

## Luồng soạn

1. Chọn **Trình độ → Chủ đề → Dạng câu**. Nhóm đồng nhất chỉ chọn phân loại một lần; từng câu giữ độ khó riêng. Nhóm cũ có phân loại khác nhau vẫn sửa riêng từng câu, không tự hợp nhất dữ liệu.
2. Nhập ngữ liệu dùng chung nếu dạng cần, rồi nhập câu hỏi và các lựa chọn. Radio đáp án đặt ngay cạnh lựa chọn. Chỉ hiện nút ảnh/audio/bảng ở nơi phù hợp.
3. Cuối form có **Lưu nháp** và **Lưu và sử dụng** cho mọi mẫu. Nháp cho phép nội dung chưa đủ; sử dụng kiểm tra ngữ liệu, âm thanh/tranh, ô trống, câu hỏi và lựa chọn theo dạng. Lỗi nằm cạnh trường; bấm lỗi đưa đến câu và trường cần sửa.
4. **Xem trước nội dung** mở modal. Không có cột preview, header cố định hay nút chuyển câu đơn thành nhóm ở cuối form.

## Sáu mẫu đã có

| Mẫu | Cách nhập |
| --- | --- |
| Câu chữ thông thường (7 dạng + custom) | Nhập câu, lựa chọn, đáp án. Bôi chọn từ để đánh dấu hoặc chèn ô trống trực tiếp nếu dạng cần. |
| Sắp xếp câu ★ (1 dạng) | Đầu/cuối câu, vị trí ★ và bốn lựa chọn. Không yêu cầu tự tạo node/ID. |
| Ngữ pháp trong văn bản (1 dạng) | Dán đoạn, đặt con trỏ rồi **Chèn ô trống**. Tự liên kết với câu chưa có ô; nếu hết thì tạo câu mới với bốn lựa chọn rỗng. Bấm **Ô trống N** để tới câu tương ứng. |
| Đọc hiểu (6 dạng) | Nhập đoạn dùng chung, câu hỏi và lựa chọn. Tổng hợp nhiều văn bản có ngữ liệu A/B; tìm thông tin có thêm bảng với ô nhập trực tiếp. Ảnh tài liệu có nút riêng. |
| Nghe có lựa chọn chữ/ảnh (3 dạng) | Audio chung/riêng và ảnh có nút chọn hoặc tải trực tiếp. Nhập lựa chọn có chữ/ảnh. Nghe tổng hợp có thể chọn phương án nằm trong audio; xác nhận trước khi bỏ nội dung lựa chọn. |
| Nghe chọn số (3 dạng) | Audio, tranh tình huống nếu dạng cần, radio 3/4 số theo catalog. Không nhập lại các phương án đã nằm trong audio. |

## Giữ giao diện gọn và dữ liệu an toàn

- Không có furigana hoặc panel định dạng chung dưới mỗi ô. Hướng dẫn chỉ là nội dung tùy chọn; lời thoại nghe nằm trong mục riêng, chỉ admin thấy.
- Sửa chữ cạnh ảnh/audio/bảng giữ nguyên node media, thứ tự, ID, target và reading cũ. Cấu trúc cũ không thể chỉnh bằng một textarea vẫn có **Sửa nội dung cũ** thu gọn, không tự flatten.
- Xóa ô trống/ngữ liệu chỉ bỏ liên kết tới ô đã xóa; không tự xóa câu hỏi hay đáp án. Có thể lưu nháp rồi liên kết lại trước khi sử dụng.
- Không tự cắt lựa chọn dư hoặc đổi nội dung đã lưu thành chỉ số. Thao tác thay mẫu có thể mất nội dung cần xác nhận bằng dialog trong app.
- Form tạo nhóm mới dùng phân loại chung: đổi sang dạng khác sau khi nhập cần xác nhận, rồi bắt đầu nhóm trống một câu theo dạng mới. Form cũ có ID giữ nội dung khi đổi phân loại; nhóm cũ không đồng nhất giữ luồng riêng từng câu.
- Giữ schema DB, protocol, backend/Main/net và phần thi của Quân. Không seed/chỉnh DB hay media người dùng trong lượt UI này.

## Regression

Trong `client`, chạy `npm run build`, `npm run test:bank:groups`, `npm run test:bank:groups:electron` và `npm run test:bank:authoring`. Suite nhóm kiểm thao tác ô trống tự tạo/liên kết, nháp/sử dụng/F5, focus lỗi và A/B/phân loại chung/độ khó riêng. Suite authoring kiểm đủ 21 dạng, ảnh/audio/bảng, dữ liệu cũ và nghe số/nhiều câu. Dữ liệu kiểm thử dùng SQLite/media/userData tạm.
