# Thiết kế bộ soạn 21 dạng câu JLPT

## Điều chỉnh form đọc và độ khó hiện tại

Đọc ngắn: phân loại bốn ô ở đầu, nhập trực tiếp đoạn đọc/câu hỏi/đáp án; bỏ khối Đoạn đọc dùng chung. Các dạng đọc đều đặt ô chữ trước nút ảnh tùy chọn; thêm đoạn đọc là thao tác chính. Form nhóm đặt độ khó nhóm cùng hàng với ba bộ chọn phân loại, không còn hàng riêng. Bàn giao và regression tại [development.md](development.md#bàn-giao-đọc-ngắn-trực-tiếp-và-hàng-phân-loại-bốn-cột). Các mô tả vị trí control cũ bên dưới được thay thế bởi mục này.

## Quy tắc hiện tại: một điểm tạo, form theo dạng

Một nút **Thêm câu hỏi**, tự chọn đơn/nhóm sau khi chọn cấp/chủ đề/dạng. Đọc ngắn đơn; đọc vừa/dài/tra cứu nhóm; ngữ pháp văn bản/nghe tổng hợp nhóm. Bảng đủ 21 dạng và giới hạn cấp đọc dài ở [bank-authoring-units.md](bank-authoring-units.md). Các mô tả bố cục cũ phía dưới là lịch sử. Giữ DB/protocol/catalog ghép đề và dữ liệu cũ.

## Điều chỉnh mới nhất: nghe từng câu

Sáu dạng nghe mới dùng form từng câu: audio/tranh gắn trực tiếp vào câu, không có audio chung, độ khó nhóm hay nút thêm câu. Độ khó aggregate được xử lý trong model theo độ khó câu, giữ contract/catalog hiện tại. Nhóm nghe cũ nhiều câu và ngữ liệu/audio cũ được bảo toàn, không tự tách dữ liệu. Các mô tả audio chung bên dưới chỉ còn áp dụng dữ liệu cũ. Chi tiết và lệnh test ở [bàn giao nghe từng câu](development.md#bàn-giao-soạn-nghe-từng-câu).

Trạng thái: đã triển khai sáu editor trong Renderer theo bảng dưới. Nguồn ánh xạ là `authoringPolicy.ts`; `QuestionAuthor` chỉ nối metadata với editor tương ứng. Phạm vi là Renderer quản trị kho của Việt; giữ DB/protocol/backend và phần thi của Quân. Câu tùy chỉnh là một nhánh riêng, không nằm trong số 21 dạng của catalog.

## UI hiện tại: cả sáu mẫu đã tối giản

Thực hiện theo [luồng tối giản](bank-authoring-ux-plan.md): nhóm đồng nhất chọn phân loại chung một lần, câu con có độ khó riêng; ô trống tự liên kết/tạo câu; đọc có A/B và bảng nhập trực tiếp; nghe có audio/tranh/ảnh tại nơi dùng và radio số theo catalog. Tất cả dùng Lưu nháp / Lưu và sử dụng cuối form. Không có furigana, panel định dạng chung hoặc preview cạnh form; nội dung cũ phức tạp chỉ mở qua Sửa nội dung cũ. Các mô tả định dạng/nâng cao cũ phía dưới là lịch sử, không còn là mặc định UI. Model/Renderer giữ nguyên hợp đồng nội dung, media, ID/target và reading cũ; không đổi DB/protocol/backend hoặc phần Quân.

## Nguồn đối chiếu

- Catalog và tổ hợp cấp/dạng trong [schema.sql](../server/sql/schema.sql): `jlpt_question_types`, `jlpt_level_question_types`.
- Contract nội dung/nhóm/admin tại [protocol.md](protocol.md), mục 7.4, và `bank_ready_groups` trong schema. Catalog có 21 dạng; mỗi cấp chỉ hiển thị tập dạng hợp lệ của cấp đó.
- [JLPT Guidebook chính thức](https://www.jlpt.jp/e/reference/pdf/guidebook1.pdf), mục 9.3–9.4, trang in 46–58: bố cục đọc/nghe, tranh trong câu nghe, ba/bốn lựa chọn nghe và trường hợp nghe tổng hợp dùng audio chung cho nhiều câu. Đây là tài liệu về cấu trúc dạng bài; không dùng thời lượng thi cũ trong tài liệu để ghi đè catalog/thời lượng của dự án. Trang HTML chính đang bảo trì tại thời điểm đối chiếu; nội dung PDF truy cập được qua nguồn đã lập chỉ mục.

## Kết luận kiến trúc

Tái sử dụng control và model nền; chia giao diện nhập theo **6 bộ soạn**. Không sao chép thành 21 trang, cũng không dùng một form có hàng loạt điều kiện cho mọi dạng.

1. `TextChoiceEditor`: 7 dạng từ vựng/ngữ pháp, có biến thể câu gạch chân, điền từ và chọn cách dùng.
2. `SentenceCompositionEditor`: 1 dạng sắp xếp bốn mảnh với một vị trí ★.
3. `ClozePassageEditor`: 1 dạng đoạn văn nhiều chỗ trống liên kết với các câu.
4. `ReadingGroupEditor`: 6 dạng đọc; có biến thể một bài đọc, so sánh nhiều bài, và tài liệu tra cứu.
5. `ListeningChoiceEditor`: 3 dạng nghe với lựa chọn có nội dung; hỗ trợ biến thể lựa chọn trong audio cho nghe tổng hợp.
6. `ListeningNumberedEditor`: 3 dạng nghe lựa chọn nằm trong audio; cấu hình có/không tranh và 3/4 số chọn.

Tổng: 7 + 1 + 1 + 6 + 3 + 3 = 21.

## Ánh xạ đủ 21 dạng

Số lựa chọn và cấp hợp lệ tiếp tục lấy từ catalog. Cột bố cục là đề xuất UI; không tự thêm ràng buộc DB. “Nhóm” là selection_unit của dự án, không đồng nghĩa phải có ít nhất hai câu.

| # | Mã catalog | Tên | Bộ soạn | Nội dung cần nhập / biến thể |
|---|---|---|---|---|
| 1 | `kanji_reading` | Cách đọc Hán tự | TextChoice | Câu chứa từ được hỏi, gạch chân bằng chọn văn bản; 4 cách đọc. |
| 2 | `orthography` | Cách viết từ | TextChoice | Câu chứa phần được hỏi; 4 cách viết. Dùng cùng công cụ gạch chân. |
| 3 | `word_formation` | Cấu tạo từ | TextChoice | Từ/câu có chỗ khuyết, 4 phần từ. Dùng mẫu ô trống, không bắt nhập ID. |
| 4 | `contextual_expression` | Từ trong ngữ cảnh | TextChoice | Câu có chỗ khuyết, 4 từ/cụm từ. |
| 5 | `paraphrase` | Từ đồng nghĩa | TextChoice | Câu có từ/cụm từ được hỏi, 4 cách diễn đạt thay thế. |
| 6 | `usage` | Cách dùng từ | TextChoice | Từ cần kiểm tra ở ô riêng, 4 câu ví dụ là lựa chọn; không bắt nhập câu dẫn không cần thiết. |
| 7 | `grammar_form` | Dạng ngữ pháp | TextChoice | Câu/hội thoại có chỗ khuyết, 4 mẫu ngữ pháp. |
| 8 | `sentence_composition` | Sắp xếp câu | SentenceComposition | Lời dẫn/phần câu, 4 vị trí cùng mảng, chọn 1 vị trí ★, 4 mảnh câu, đáp án là mảnh nằm ở ★. Không biến thành bài kéo sắp xếp toàn câu có contract khác. |
| 9 | `text_grammar` | Ngữ pháp đoạn văn | ClozePassage | Đoạn văn dùng chung, chèn ô trống có nhãn; mỗi câu chọn đúng ô trong ngữ liệu và có 4 lựa chọn. |
| 10 | `reading_short` | Đọc đoạn ngắn | ReadingGroup / passage | Một bài đọc, 1 hoặc nhiều câu hỏi; mỗi câu 4 lựa chọn. |
| 11 | `reading_medium` | Đọc đoạn vừa | ReadingGroup / passage | Cùng bộ soạn với đoạn ngắn, vùng soạn lớn hơn/độ dài gợi ý; không hardcode giới hạn ký tự nếu contract không có. |
| 12 | `reading_long` | Đọc đoạn dài | ReadingGroup / passage | Cùng bộ soạn; nội dung dài dùng toàn chiều rộng, các câu ở phần riêng. |
| 13 | `reading_integrated` | Đọc tổng hợp | ReadingGroup / comparison | Ít nhất 2 ngữ liệu A/B; thêm, đổi thứ tự, liên kết các câu đối chiếu. Không ép vào một textarea duy nhất. |
| 14 | `reading_thematic` | Đọc hiểu chủ đề | ReadingGroup / passage | Cùng bộ soạn bài đọc; câu hỏi ý chính/chủ trương, 4 lựa chọn. |
| 15 | `reading_information` | Tìm thông tin | ReadingGroup / information | Tài liệu tra cứu dạng chữ, bảng hoặc ảnh thông báo/lịch/biểu đồ; 4 lựa chọn. Có nút thêm ảnh và bảng trực tiếp. |
| 16 | `listening_task` | Nghe hiểu nhiệm vụ | ListeningChoice | Audio chung hoặc audio câu; câu hỏi; 4 lựa chọn chữ/tranh. Cho phép một ảnh ghép có đánh số hoặc ảnh riêng từng lựa chọn, không đánh số lặp. |
| 17 | `listening_points` | Nghe ý chính cụ thể | ListeningChoice | Audio, câu hỏi và 4 lựa chọn; hỗ trợ lựa chọn tranh khi cần, không khóa thành text-only. |
| 18 | `listening_outline` | Nghe khái quát | ListeningNumbered | Audio chứa phần nghe, câu hỏi và 4 phương án; thí sinh chọn số 1–4. Không bắt nhập bốn đoạn văn bản công khai. |
| 19 | `listening_utterance` | Nghe và chọn lời nói | ListeningNumbered / picture | Tranh tình huống + audio + 3 số chọn. Tranh là yêu cầu khi bật; nháp vẫn có thể lưu thiếu media, thay/xóa tranh cần phản ánh lại trạng thái sẵn sàng. |
| 20 | `listening_quick` | Nghe phản hồi nhanh | ListeningNumbered / quick | Audio phát lời nói và 3 câu đáp, chọn số 1–3. Không có ô nhập ba đáp án văn bản cho thí sinh. |
| 21 | `listening_integrated` | Nghe tổng hợp | ListeningChoice / integrated | Audio/ngữ liệu dùng chung cho 1 hoặc nhiều câu; từng câu 4 phương án, có thể là nội dung in hoặc phương án nằm trong audio. Tái sử dụng NumberedChoices khi chọn chế độ audio. |

Trong DB hiện tại: 7 dạng TextChoice và sentence_composition có selection_unit=question. text_grammar và toàn bộ reading/listening có selection_unit=group; một nhóm nghe một câu vẫn là nhóm. Giao diện đơn giản một câu không được đổi ngữ nghĩa selection_unit.

## Ảnh và audio cần xuất hiện ở đâu

Không đặt quy tắc “chỉ nghe mới được thêm ảnh”. Tách hai khái niệm: **nên hiện nút nào mặc định để nhập thuận tiện** và **protocol có cho phép loại nội dung đó không**.

- Nghe chọn lời nói: nút `Thêm tranh tình huống` và `Thêm âm thanh` luôn hiện.
- Nghe nhiệm vụ/điểm chính: nút `Thêm âm thanh` luôn hiện; đáp án có lựa chọn `Chữ` / `Ảnh`. Tranh đề bài có nút riêng nếu cần.
- Nghe khái quát/phản hồi nhanh: audio là chính; ô đáp án là radio đánh số 4/3. Không giấu chỗ chọn audio trong dropdown “loại nội dung”.
- Nghe tổng hợp: `Âm thanh dùng chung` ở đầu nhóm; trong từng câu có `Âm thanh riêng của câu` nếu nội dung cần. Nhãn phân biệt rõ hai vị trí, không tự sao chép cùng audio vào mọi câu.
- Đọc tra cứu thông tin: `Thêm ảnh tài liệu`, `Thêm bảng`, `Nhập văn bản` là lựa chọn trực tiếp. Các dạng đọc khác cũng có thể bổ sung ảnh minh họa; không ép phải tải ảnh cho mọi bài.
- Đáp án content có thể chứa ảnh theo protocol. Riêng các lựa chọn number_only có content=null nên không gắn thêm ảnh/text/audio vào chính option đó; phần phương án được phát trong audio đề/câu.
- Transcript là ghi chú riêng admin, không dùng textarea transcript thay cho audio; không đưa transcript vào preview cho thí sinh.
- Dữ liệu cũ có media ở vị trí hợp lệ ngoài mẫu mặc định vẫn phải đọc/lưu nguyên vẹn. Có phần mở rộng để sửa, không tự xóa khi chọn mẫu khác.

## Component nền dùng chung

| Component | Trách nhiệm |
|---|---|
| `GroupEditorPage` | Load/save, quyền hiện tại, dirty state, toast, phiên bản và điều hướng. Header cuộn theo trang. |
| `QuestionMetadataFields` | Trình độ, dạng hợp lệ, chủ đề, độ khó; Select shadcn với label có khoảng cách. Không gộp chủ đề tùy chỉnh vào category JLPT. |
| Bộ chọn câu trong `GroupEditorPage` | Chọn, thêm/xóa/sắp xếp câu; không sao chép ID node khi thêm. |
| `TextChoicesEditor` | Lựa chọn content và đáp án đúng; bố cục text/ruby theo dạng. |
| `ImageChoicesEditor` | Dùng cùng cấu trúc content nhưng UI ảnh + mô tả + thay/xóa, radio đáp án. |
| `NumberedChoicesEditor` | Chỉ số và radio đáp án; số lựa chọn theo catalog, không mặc định mọi trường hợp là 3. |
| `MediaAttachmentField` | Chọn từ kho/tải mới, xem/nghe thử, thay/xóa; tham số rõ đích shared/prompt/option. |
| `PassageEditor` | Văn bản/ruby/bảng/ảnh; dùng cho bài đọc và ngữ liệu đoạn văn. |
| Công cụ marked/ruby trong `ContentEditor` | Chọn đoạn cần gạch chân, giữ raw ID trong model. |
| Bộ chọn target trong `QuestionPrompt` | Chọn ô trống/ngữ liệu hợp lệ; hiển thị nhãn dễ hiểu, không yêu cầu gõ target_ref_id. |
| `FieldFeedback` + tóm tắt lỗi của trang | Lỗi gần control, tóm tắt có link/focus; phân biệt lưu nháp với sẵn sàng ra đề. |
| `GroupPreview` trong Dialog | Mở theo yêu cầu, không chiếm chiều ngang của form; không hiện transcript/đáp án đúng. |

Form tổng quát theo ContentNode vẫn là lớp bảo toàn/biên tập nâng cao, không là lối nhập chính cho câu thường. Không dùng chuỗi label như `label.includes('lựa chọn')` để quyết định khả năng audio/ảnh; truyền config capability rõ ràng.

## Ánh xạ model, giữ DB/protocol

- `shared media/material` → `group.stimuli[].content.blocks`.
- `question media` → `questions[i].prompt.blocks`.
- `image/text choices` → `questions[i].options[j] = {position, presentation:'content', content:{blocks:[...]}}`.
- `audio-delivered choices` → `presentation:'number_only', content:null`; tệp audio chứa lời dẫn/phương án nằm ở prompt hoặc stimulus. Không tự ghép/tách âm thanh, không thêm trường audio_url ngoài contract.
- `private transcript` → `group.transcript`, không preview công khai. Contract chưa có transcript riêng của từng câu; nếu sau này cần quản lý riêng phải thống nhất extension trước.
- `target` → node ID duy nhất trong cả nhóm; sentence_composition trỏ star của prompt chính câu; text_grammar trỏ blank của stimulus. Không tạo target từ ID node trong option.

MediaPicker/UploadBankAsset đã có API Main/IPC/TLS. Các bộ soạn mới dùng lại API này; không thêm endpoint, trường protocol hoặc schema.

## Thay đổi đã triển khai

1. `QuestionAuthor` chuyển sang router sáu editor thực trong `components/authoring/`: textChoice, sentenceComposition, clozePassage, readingGroup, listeningChoice, listeningNumbered. Metadata và các control đáp án/feedback được dùng chung.
2. `MediaAttachmentField` có thêm/chọn, nghe/xem thử, thay, bỏ và mô tả ảnh. Prompt có nút `Thêm âm thanh cho câu`, tranh tình huống/ảnh; shared material có âm thanh/ảnh dùng chung; lựa chọn content phù hợp có `Thêm ảnh lựa chọn N`.
3. Reading information dùng `PassageEditor` với nút ảnh tài liệu và bảng trực tiếp; `TableEditor` biên tập từng ô, thêm/xóa hàng/cột. Tài liệu nhiều đoạn và ngữ liệu A/B giữ cùng model stimuli.
4. Policy quyết định cách nhập/presentation mặc định; catalog vẫn quyết định số lượng, cấp và đơn vị chọn. Outline mặc định 4 number_only, quick/utterance 3 number_only. Integrated có selector content/number_only từng câu; đổi sang chỉ hiện số cần xác nhận bỏ nội dung. Dữ liệu cũ không tự bị ép mẫu.
5. ContentEditor nhận tools/rows/mediaManaged/tablesManaged rõ ràng, không suy khả năng từ label.includes. Văn bản và bảng/media không bị flatten; sửa text giữ các attachment, sửa/thay/xóa attachment cập nhật đúng path, kể cả node lồng nhau/ID file lặp. Editor cây chỉ còn là lối nâng cao hoặc bảo toàn cấu trúc cũ.
6. Giữ form toàn chiều rộng, header không sticky, preview chỉ mở Dialog theo yêu cầu. Không hiển thị dòng kỹ thuật “Mỗi câu được chọn riêng khi tạo đề”. Không đổi DB/protocol hoặc luồng lưu phiên bản/snapshot.

## Checklist bàn giao

**Cập nhật mới nhất:** form text/★ bỏ hẳn panel/tab định dạng và mọi công cụ furigana. Hướng dẫn là textarea. Ruby cũ hiển thị chữ gốc, không sửa/xóa reading trong DB; editor node không có lựa chọn tạo ruby. Chỉ tài liệu legacy phức tạp có Sửa nội dung cũ thu gọn. Phần mô tả QuestionFormatting/DocumentFormatting và thêm cách đọc phía dưới là phiên bản trước, hai component đã được gỡ. Media đọc/nghe, DB/protocol và phần Quân giữ nguyên. Bàn giao tại [development.md](development.md#bàn-giao-nội-dung-tối-giản-không-furigana).

Bản mới nhất thay Nâng cao bằng **Định dạng và sắp xếp**, tab chỉ mở một phần câu/mảnh, thêm cách đọc trực tiếp; cây cấu trúc cũ thu riêng. EditorSelect hỗ trợ displayLabel ngắn mà không đổi aria-label. Preview ★ nối slot paragraph inline thay vì tạo dòng riêng; ngắt dòng chủ động, đoạn/bảng và các dạng khác giữ hành vi bình thường. Không có nút chuyển nhóm/đơn cuối trang. Chi tiết tại [development.md](development.md#bàn-giao-định-dạng-và-preview-câu-hỏi).

Đã tách hướng dẫn/ngữ liệu/chuyển form: `QuestionInstructions` chỉ giữ hướng dẫn tùy chọn và nút mở định dạng. Câu đơn không hiện khối ngữ liệu chung rỗng; stimuli cũ có mục riêng với quyền sửa nhưng không thêm stimulus mới, transcript cũ/bài nghe có mục riêng, nút chuyển nhóm/đơn cuối trang đã được bỏ ở lượt điều chỉnh mới nhất. Form nhóm vẫn có đầy đủ SharedMaterialsEditor; số câu/selection_unit quyết định có thể dùng form đơn. Không xóa/chuyển đổi các trường dữ liệu khi ẩn control; DB/protocol và luồng ghi cũ giữ nguyên. Regression `test:bank:instructions` và bàn giao tại [development.md](development.md#bàn-giao-hướng-dẫn-ngữ-liệu-và-chuyển-nhóm).

Mẫu sắp xếp ★ cũng đã có form chuyên biệt gọn: đầu/cuối câu tùy chọn, bốn nút vị trí sao và bốn ô mảnh câu/radio. `composition.ts` chỉ tách những cấu trúc có thể ghép lại an toàn (slot ở root, trong paragraph duy nhất hoặc paragraph slot do editor cũ thêm). Giữ wrapper, ruby, ID và nội dung/media cũ; bố cục khác đi qua Nâng cao. Câu mới tự tạo một star/ba blank; slot cũ sai mẫu không bị thay thế tự động. Câu đơn mẫu này dùng Lưu nháp / Lưu và sử dụng. Lưu phiên bản/snapshot và wire giữ nguyên. Chi tiết/test tại [development.md](development.md#bàn-giao-mẫu-sắp-xếp-câu-).

Mẫu câu chữ đã được làm gọn thêm theo [bank-authoring-ux-plan.md](bank-authoring-ux-plan.md): nhập prompt/phương án trực tiếp, đánh dấu từ/chèn ô trống không mở editor cây; rich content cũ đi qua Nâng cao. `simpleText.ts` chuyển đổi an toàn giữa textarea và ContentDocument, giữ ruby/ID/paragraph; không flatten bảng/media hoặc nhiều paragraph. Câu đơn mẫu này có Lưu nháp / Lưu và sử dụng cuối trang. Bốn family cloze/reading/listening-choice/listening-numbered giữ giao diện và luồng lưu hiện có; chưa thực hiện đợt đơn giản hóa UX tiếp theo của chúng.

1. Đã tách `AuthoringPolicy` ánh xạ đủ 21 mã → family/variant/default option presentation/required media/available controls. Kiểm policy theo catalog; không dùng quy tắc chung “3 thì nghe, 4 thì văn bản”.
2. Đã thêm MediaAttachmentField cho shared/prompt/option trên API hiện có, bao gồm remove/replace không xoá file phiên bản. Đưa các nút ảnh/audio ra trực tiếp trước.
3. Đã tách TextChoices/ImageChoices/NumberedChoices và Metadata khỏi QuestionAuthor; thao tác chọn/thêm/sắp xếp câu do GroupEditorPage quản lý.
4. Đã triển khai 6 bộ soạn; bộ test kiểm fixture đủ 21 dạng, cùng các ca bảo toàn nội dung giàu định dạng. Reading có 3 biến thể như trên; integrated listening hỗ trợ cả content và number_only 4.
5. Đã cập nhật authoringIssues/preset theo policy nhưng không từ chối dữ liệu custom hợp lệ chỉ vì khác mẫu JLPT. Thay mẫu có xác nhận nếu mất nội dung.
6. Test renderer → IPC/Main → C TLS/DB: audio shared và audio prompt; ảnh tình huống, ảnh lựa chọn, ảnh đọc hiểu; outline 4 số, quick/utterance 3 số; integrated nhiều câu; target/ID, phiên bản, F5 và snapshot đề cũ. Giữ regression đã có.

`npm run test:bank` có 29 test, gồm mapping đủ 21 policy → sáu family, default 3/4 số theo dạng, đổi kiểu giữ rich content, path media lồng nhau không làm mất ID/thứ tự/bảng, reorder giữ đúng đáp án và ngữ nghĩa draft/legacy audio. `npm run test:bank:authoring` kiểm UI thật qua Main/IPC/C TLS: sáu family, nút trực tiếp, audio ở prompt, ảnh trong lựa chọn, thay/bỏ tệp, ảnh+bảng đọc hiểu, outline 4 số, integrated có audio chung + riêng và nhiều câu với cách hiển thị đáp án khác nhau. `npm run test:bank:electron` giữ các ca phân trang, F5, quyền hiện tại, media/URL cleanup và phiên bản/snapshot. Các suite dùng DB/media/userData tạm, không ghi DB đang dùng của người dùng.


Bộ chọn phân loại trong editor theo thứ tự Trình độ → Chủ đề → Dạng câu → Độ khó. Danh sách dạng lấy category/levels từ BANK_GET_TYPE_CATALOG, đối chiếu bốn tên chủ đề, không hardcode ID hoặc tự chọn dạng đầu tiên. 21 tên dạng hiển thị đúng bảng server/sql/README.md. Đổi cấp/chủ đề chỉ giữ dạng cũ nếu còn hợp lệ; nội dung, media, target, lựa chọn và đáp án vẫn giữ. Trình độ chưa chọn dạng được giữ riêng trong state UI và đi theo câu khi chọn/thêm/sắp xếp/xóa; không gửi cặp level/type chưa hoàn chỉnh lên wire. Save chặn lựa chọn còn thiếu hoặc dữ liệu cũ sai chủ đề. DB/protocol và phần net không đổi.

Regression: test:bank có 29 test; test:bank:classification kiểm UI/phím/chuột, lưu/F5, chặn lưu dở/sai chủ đề và giữ draft khi chuyển/sắp xếp/xóa câu. test_catalog_readme.py so đủ 21 tên, bốn nhóm và 83 cặp cấp/dạng giữa README, schema và UI. Đã seed riêng 22 media (11 ảnh, 11 audio tiếng Nhật) vào DB người dùng, tổng 24; không sửa nhóm/câu/tài khoản/đề cũ.
