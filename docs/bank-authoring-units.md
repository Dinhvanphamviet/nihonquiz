# Phân loại form của 21 dạng câu

## Điều chỉnh form đọc và độ khó hiện tại

Đọc ngắn: phân loại bốn ô ở đầu, nhập trực tiếp đoạn đọc/câu hỏi/đáp án; bỏ khối Đoạn đọc dùng chung. Các dạng đọc đều đặt ô chữ trước nút ảnh tùy chọn; thêm đoạn đọc là thao tác chính. Form nhóm đặt độ khó nhóm cùng hàng với ba bộ chọn phân loại, không còn hàng riêng. Bàn giao và regression tại [development.md](development.md#bàn-giao-đọc-ngắn-trực-tiếp-và-hàng-phân-loại-bốn-cột). Các mô tả vị trí control cũ bên dưới được thay thế bởi mục này.

Quy tắc UI hiện tại theo lựa chọn mới nhất: một nút **Thêm câu hỏi**, chọn **Trình độ → Chủ đề → Dạng** rồi tự mở form tương ứng. Mặc định 16 dạng dùng form đơn và 5 dạng dùng form nhóm. Đây là bố cục soạn; các đơn vị chọn đề trong catalog vẫn giữ nguyên.

| Mã dạng | Tên theo README | Form mặc định |
| --- | --- | --- |
| `kanji_reading` | Đọc kanji | Đơn |
| `orthography` | Chọn cách viết | Đơn |
| `word_formation` | Cấu tạo từ | Đơn |
| `contextual_expression` | Chọn từ theo ngữ cảnh | Đơn |
| `paraphrase` | Chọn cách diễn đạt tương đương | Đơn |
| `usage` | Chọn cách dùng từ | Đơn |
| `grammar_form` | Chọn mẫu ngữ pháp | Đơn |
| `sentence_composition` | Sắp xếp câu, chọn mảnh tại ★ | Đơn |
| `text_grammar` | Ngữ pháp trong văn bản | Nhóm |
| `reading_short` | Đoạn ngắn | Đơn |
| `reading_medium` | Đoạn vừa | Nhóm |
| `reading_long` | Đoạn dài | Nhóm — có ở N3/N1 |
| `reading_integrated` | Tổng hợp nhiều văn bản | Đơn, giữ đủ A/B; có thể thêm câu dùng chung |
| `reading_thematic` | Hiểu chủ đề hoặc luận điểm | Đơn; có thể thêm câu dùng chung |
| `reading_information` | Tra cứu thông tin | Nhóm |
| `listening_task` | Hiểu nhiệm vụ | Đơn |
| `listening_points` | Nắm điểm chính | Đơn |
| `listening_outline` | Hiểu khái quát | Đơn |
| `listening_utterance` | Chọn lời nói theo tình huống | Đơn |
| `listening_quick` | Phản hồi nhanh | Đơn |
| `listening_integrated` | Hiểu tổng hợp | Nhóm |

## Khi cần giữ chung ngữ liệu

- Ngữ pháp văn bản: một đoạn có nhiều ô trống, mỗi ô là một câu; nhóm giữ toàn bộ ngữ cảnh và liên kết target. [Ví dụ JLPT](https://www.jlpt.jp/reference/pdf/guidebook1.pdf#page=46).
- Nghe tổng hợp: một đoạn nghe có thể đi với nhiều câu hỏi; form nhóm giữ một audio chung và các câu tương ứng. [Hướng dẫn JLPT](https://ftp.jlpt.jp/tw/reference/pdf/guidebook1e.pdf#page=39).
- Đọc vừa, dài và tra cứu: dùng form nhóm theo yêu cầu sản phẩm, cho phép nhiều câu dùng cùng bài/tài liệu.
- Đọc tổng hợp A/B: một câu vẫn cần đồng thời hai văn bản; số ngữ liệu không quyết định số câu hỏi. Một bài có thêm câu hỏi dùng chung thì chuyển thành form nhóm khi thêm câu thứ hai. Hiểu chủ đề/luận điểm áp dụng tương tự.

Đọc ngắn mới không có nút thêm câu dùng chung. Năm dạng nghe độc lập và các dạng từ vựng/ngữ pháp câu dùng audio/nội dung riêng. Dữ liệu cũ nhiều câu vẫn mở ở form nhóm để giữ đầy đủ; không tự chia bản ghi, nhân đôi audio hoặc bỏ câu.

## Cấp độ và contract

`reading_long` đã tồn tại trong catalog với N3 và N1, vì vậy không có trong menu N5/N4/N2. Dùng đúng `jlpt_level_question_types` và `server/sql/README.md`; không thêm dạng dài giả hoặc mở rộng cấp trong UI.

Giữ schema, protocol, selection_unit và thuật toán chọn/ghép đề của Quân. Các bản ghi form đơn đọc/nghe vẫn được lưu bằng aggregate hiện có chứa một câu; độ khó aggregate còn thiếu được lấy từ độ khó câu. Bộ lọc server/entry_kind vẫn theo catalog hiện tại. Nhóm cũ nhiều câu luôn giữ nguyên khi đọc/sửa/lưu. Bố cục mới được quyết định tập trung trong `authoringMode.ts`.
