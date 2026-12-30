# Lưu, thay đổi và xóa đáp án

**Người phụ trách:** Nguyễn Minh Quân — MSSV 20235815.

Mục 11; T10 của Quân. UPDATE_ANSWER và CLEAR_ANSWER dùng chung cho room/practice; server kiểm lượt làm, phần thi, thời gian và revision. GET_EXAM_ANSWERS của Việt dùng đọc lại khi đồng bộ.

## 1. Ghi lựa chọn và tăng revision khi thay đổi thật

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client Main
    participant H as Exam handler
    participant S as Exam service
    participant R as Repository
    participant D as SQLite
    participant E as Event bus

    rect rgb(248, 250, 252)
        C->>H: UPDATE_ANSWER(exam_id, position, selected_option_position)
        Note over C,H: Hoặc CLEAR_ANSWER(exam_id, position), không gửi user_id
        H->>S: service_exam_update_answer() / service_exam_clear_answer()
        S->>S: save_answer(): kiểm ID/vị trí/phương án
        S->>S: service_exam_begin_owned(): transaction ghi, xác thực, quyền và chốt quá hạn
        S->>S: service_exam_require_active_section_tx()
        S->>R: repo_exam_answer_target_tx(): câu và lựa chọn thuộc đề riêng, đúng phần
        opt Các bước kiểm tra đều hợp lệ
            alt Có lựa chọn
                S->>R: repo_answer_upsert_tx()
                R->>D: INSERT hoặc UPDATE chỉ khi option thật sự khác
            else Xóa lựa chọn
                S->>R: repo_answer_delete_tx()
                R->>D: DELETE câu đã lưu của đúng user
            end
            D->>D: Trigger tăng answers_revision khi dữ liệu đổi
            S->>S: sqlite3_changes(): xác định thay đổi thật
            S->>S: Đọc lại clock_unix_seconds(), kiểm ranh giới phần/hạn
            S->>R: repo_attempt_find_tx(): lấy revision hiện tại
            opt Có thay đổi thật
                S->>S: Gom ATTEMPT_UPDATED(exam_id, answers_revision) cho user
            end
        end
        alt Kiểm tra, ghi và COMMIT thành công
            S->>D: service_exam_finish_request(): COMMIT
            S-->>H: AnswerMutation: exam_id, position, option/null, revision
            H-->>C: Response xác nhận lưu/xóa
            H->>E: Phát ATTEMPT_UPDATED sau commit nếu có
            E-->>C: Các kết nối cùng user nhận revision mới
        else Không đủ quyền, sai option, đã nộp hoặc chạm hạn
            S->>D: ROLLBACK thay đổi và event tạm
            S->>S: Nếu EXAM_EXPIRED thì chốt bài trong transaction mới
            H-->>C: FORBIDDEN / INVALID_OPTION / ATTEMPT_SUBMITTED / lỗi thời gian...
        end
    end
```

## 2. Đồng bộ giữa hai client cùng tài khoản

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant A as Client A
    participant S as Server exam của Quân
    participant B as Client B cùng user
    participant R as Answer reader của Việt

    rect rgb(248, 250, 252)
        A->>S: UPDATE_ANSWER hoặc CLEAR_ANSWER
        S->>S: Ghi thay đổi thật và COMMIT
        S-->>A: Response chứa lựa chọn đã xác nhận và revision
        S-->>A: ATTEMPT_UPDATED(exam_id, revision)
        S-->>B: ATTEMPT_UPDATED(exam_id, revision)
        B->>B: Nhận biết revision mới, tránh áp dụng phản hồi cũ
        B->>R: GET_EXAM_ANSWERS với answers_revision và cursor
        alt Revision vẫn khớp
            R-->>B: Trang lựa chọn đã lưu
            B->>B: Cập nhật trạng thái đã lưu theo dữ liệu server
        else Đáp án lại thay đổi trong lúc đọc
            R-->>B: ANSWERS_CHANGED
            B->>S: GET_EXAM lấy revision mới rồi đọc lại có kiểm soát
        end
        Note over S,B: Event không chứa toàn bộ đáp án và không phát sang user khác
    end
```

## Thứ tự đọc code

| Thứ tự | Nội dung cần nắm | Điểm bắt đầu |
| --- | --- | --- |
| 1 | Handler update/clear | [server/src/exam/exam_handler.c](../../server/src/exam/exam_handler.c): `handle_update_answer`, `handle_clear_answer` |
| 2 | Lõi ghi dùng chung, kiểm clock và gom event | [server/src/exam/exam_service.c](../../server/src/exam/exam_service.c): `service_exam_update_answer`, `service_exam_clear_answer`, `save_answer`, `service_exam_require_active_section_tx` |
| 3 | Kiểm option theo snapshot và ghi đáp án | [server/src/exam/exam_repository.c](../../server/src/exam/exam_repository.c): `repo_exam_answer_target_tx`, `repo_answer_upsert_tx`, `repo_answer_delete_tx`, `mutate_answer` |
| 4 | Trigger bảo vệ lượt, hạn và revision | [server/sql/schema.sql](../../server/sql/schema.sql): `answers_insert_open`, `answers_revision` |
| 5 | Rollback mutation rồi chốt quá hạn trong giao dịch khác | [server/src/exam/exam_service.c](../../server/src/exam/exam_service.c): `service_exam_finish_request`, `service_exam_finish` |
| 6 | Event tới mọi kết nối hợp lệ của đúng user | [server/src/net/event_bus.c](../../server/src/net/event_bus.c): `event_bus_publish` |
| 7 | Điểm đọc đáp án của Việt | [server/src/exam/answer_reader_service.c](../../server/src/exam/answer_reader_service.c): `answers_revision` |

## Điểm cần nhớ

- User lấy từ session và attempt, không nhận user_id do client khai.
- Chọn lại cùng đáp án hoặc xóa câu chưa lưu không tăng revision, không phát ATTEMPT_UPDATED.
- Chạm ranh giới phần/hạn trong lúc ghi thì thay đổi không được xác nhận; response lỗi không để lại đáp án quá giờ.
- ATTEMPT_UPDATED chỉ báo revision; client phải đọc lại dữ liệu đã lưu qua answer reader.
- Phần chọn option nháp ở Renderer và thời điểm bấm Lưu đáp án là trách nhiệm UI; sơ đồ bắt đầu từ API ghi thật.

[Danh mục sơ đồ](README.md) · [Phân công](../PhanCongNhiemVu.md) · [Protocol](../protocol.md)
