# Đọc bài thi, câu hỏi và ảnh/âm thanh từ snapshot

**Người phụ trách:** Nguyễn Minh Quân — MSSV 20235815.

Phần phát đề và GET_ASSET dùng chung của Quân trong T10/mục 10; áp dụng cả room và practice. GET_EXAM_ANSWERS do Việt phụ trách, chỉ xuất hiện như điểm tích hợp để khôi phục lựa chọn.

## 1. Đọc trạng thái và trang câu hỏi

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client Main
    participant H as Exam handler
    participant S as Exam service
    participant R as Repository
    participant D as SQLite

    rect rgb(248, 250, 252)
        C->>H: GET_EXAM(exam_id)
        H->>S: service_exam_get_state()
        S->>S: service_exam_begin_owned(): mở transaction, xác thực, kiểm attempt, chốt nếu quá hạn
        S->>R: service_exam_get_state_tx(): exam, sections, attempt và result nếu đã nộp
        R->>D: Đọc metadata và trạng thái lượt của user
        S->>D: service_exam_finish(): COMMIT hoặc ROLLBACK
        H-->>C: exam metadata, answers_revision, current_section_position
        Note over C,H: GET_EXAM không nhúng toàn bộ câu hay đáp án đã lưu
        C->>H: GET_EXAM_SECTION(exam_id, section_position, after_position, limit, review)
        H->>S: service_exam_get_section()
        S->>S: service_exam_begin_owned()
        alt review=false
            S->>S: service_exam_require_active_section_tx()
            S->>S: Kiểm section_position đúng phần đang thi và attempt chưa nộp
        else review=true
            S->>S: service_exam_require_review_tx()
            Note over S,D: Bài đã closed và attempt đã submitted, practice phải đúng owner
        end
        opt Quyền và trạng thái hợp lệ
            S->>R: repo_exam_questions_page_tx(user, input)
            R->>D: Đọc attempt_questions của user, position lớn hơn cursor
            R->>R: Lọc trường public, đọc tối đa limit item và dòng dư xác định cursor
            R-->>S: QuestionPage và next_after_position
        end
        S->>D: service_exam_finish_request(): commit/rollback, xử lý chạm hạn
        H->>H: page_response(): mã hóa thử, giảm item nếu vượt frame và sửa cursor
        H-->>C: section, items và next_after_position hoặc lỗi
        Note over C,D: Active không có đáp án đúng/giải thích, review đủ quyền mới nhận các trường đó
        Note over C: Còn cursor thì tải trang kế, position là vị trí câu trên toàn bài
    end
```

## 2. Cấp ảnh và âm thanh — GET_ASSET

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client Main
    participant H as Asset handler
    participant S as Asset service
    participant R as Asset repository / SQLite
    participant F as File dưới media_root

    rect rgb(248, 250, 252)
        C->>H: GET_ASSET(exam_id, asset_id, offset, length, review)
        H->>S: service_exam_get_asset()
        S->>S: Kiểm offset và length trong giới hạn 49152 byte
        S->>R: service_exam_begin_owned(): xác thực và quyền lượt
        alt Đang làm bài
            S->>R: service_exam_require_active_section_tx()
            S->>R: repo_asset_find_for_section_tx(): asset thuộc phần hiện hành của user
        else Xem lại
            S->>R: service_exam_require_review_tx()
            S->>R: repo_asset_find_for_section_tx(): asset trong snapshot lượt đã được phép review
        end
        R-->>S: Metadata và storage_key nội bộ, hoặc lỗi
        S->>R: service_exam_finish_request(): kết thúc transaction trước đọc file
        opt Quyền và transaction thành công
            S->>F: asset_read_chunk(): mở root, openat từng thành phần
            Note over S,F: Chặn dấu chấm/chấm chấm, backslash, symlink, kiểm file thường và byte_size
            S->>F: pread(offset, min(length, phần còn lại))
            F-->>S: Byte chunk
            S->>S: Mã hóa Base64, xác định eof
        end
        S-->>H: Chunk hoặc lỗi
        H-->>C: exam_id, asset_id, offset, byte_size, data_base64, eof
        C->>C: Ghép chunk, kiểm byte_size và SHA-256, cache và hiển thị
        Note over C,F: Client không tự chỉ định storage_key, response không lộ đường dẫn file server
    end
```

## 3. Điểm nối khôi phục bài sau mất mạng

Các API phiên, lịch sử và đọc đáp án trong sơ đồ này là phần Việt. Quân cung cấp metadata/snapshot/thời gian và xử lý hạn; reconnect không ghép lại đề.

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client
    participant V as Phiên / Lịch sử / Answer reader của Việt
    participant Q as Exam core của Quân

    rect rgb(248, 250, 252)
        C->>V: TLS mới, HELLO, RESUME_SESSION
        V-->>C: Phiên được khôi phục hoặc lỗi
        C->>V: LIST_MY_EXAMS để tìm exam_id cần tiếp tục
        V-->>C: Các lượt của tài khoản
        C->>Q: GET_EXAM(exam_id)
        Q-->>C: Metadata, status, attempt, answers_revision và result nếu có
        alt Attempt chưa nộp và bài đang chạy
            C->>V: GET_EXAM_ANSWERS(exam_id, answers_revision, cursor)
            V-->>C: Trang lựa chọn đã lưu, hoặc ANSWERS_CHANGED
            C->>Q: GET_EXAM_SECTION và GET_ASSET phần hiện hành
            Q-->>C: Cùng snapshot đã phát, không bốc đề mới
            C->>C: Khôi phục lựa chọn, giờ còn lại theo server_time/deadline
        else Đã nộp hoặc bị tự chốt
            C->>C: Mở kết quả, review chỉ khi đủ điều kiện đóng bài
        end
    end
```

## Thứ tự đọc code

| Thứ tự | Nội dung cần nắm | Điểm bắt đầu |
| --- | --- | --- |
| 1 | GET_EXAM/GET_EXAM_SECTION và response public | [server/src/exam/exam_handler.c](../../server/src/exam/exam_handler.c): `handle_get_exam`, `handle_get_exam_section`, `page_response` |
| 2 | Kiểm lượt, quyền active/review và hoàn tất transaction | [server/src/exam/exam_service.c](../../server/src/exam/exam_service.c): `service_exam_get_state`, `service_exam_get_section`, `service_exam_require_active_section_tx`, `service_exam_require_review_tx`, `service_exam_finish_request` |
| 3 | Trang câu đơn và cursor; handler page_response kiểm kích thước wire | [server/src/exam/exam_questions.c](../../server/src/exam/exam_questions.c): `repo_exam_questions_page_tx`, `read_item`, `read_question` |
| 4 | GET_ASSET handler | [server/src/assets/asset_handler.c](../../server/src/assets/asset_handler.c): `handle_get_asset` |
| 5 | Quyền asset, đóng transaction trước I/O và chunk file | [server/src/assets/asset_service.c](../../server/src/assets/asset_service.c): `service_exam_get_asset`, `asset_read_chunk`, `open_asset` |
| 6 | Tra asset theo snapshot đúng user/section | [server/src/assets/asset_repository.c](../../server/src/assets/asset_repository.c): `repo_asset_find_for_section_tx` |
| 7 | Client tải, ghép và kiểm media của Việt | [client/src/main/exam/asset-downloader.ts](../../client/src/main/exam/asset-downloader.ts): `AssetDownloader` |
| 8 | Điểm tích hợp đọc lựa chọn của Việt | [server/src/exam/answer_reader_service.c](../../server/src/exam/answer_reader_service.c): `answers_revision` |

## Điểm cần nhớ

- Một item là một câu đơn kèm stimuli/options/assets; không dùng groups hoặc after_group_position cho contract hiện hành.
- Giới hạn frame có thể làm trang ngắn hơn limit; client phải theo next_after_position, không suy ra hết trang từ số item.
- Nộp sớm trong phòng chưa đóng cho phép xem điểm cá nhân, chưa cho đọc đáp án đúng của đề.
- Quyền active/review được kiểm lại trên server, không dựa vào cờ disabled hay route ở UI.
- Phần ghép, cache, kiểm SHA-256 và hiển thị media thuộc client của Việt.

[Danh mục sơ đồ](README.md) · [Phân công](../PhanCongNhiemVu.md) · [Protocol](../protocol.md)
