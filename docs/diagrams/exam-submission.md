# Nộp bài, tự chốt và chấm điểm

**Người phụ trách:** Nguyễn Minh Quân — MSSV 20235815.

Mục 12; lõi T10 của Quân dùng cho cả room và practice. Điểm đọc từ snapshot của đúng user và các đáp án đã lưu; lịch sử dùng view dữ liệu hiện có, không cần tạo bản lịch sử trùng.

## 1. Nộp chủ động — SUBMIT_EXAM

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
        C->>H: SUBMIT_EXAM(exam_id)
        H->>S: service_exam_submit(id, now)
        S->>S: service_exam_begin_owned(): xác thực, kiểm attempt, chốt nếu đã hết hạn
        S->>R: repo_exam_find_tx(), repo_attempt_find_tx()
        alt Attempt đã nộp
            S->>R: Đọc lại kết quả cũ, không ghi thời điểm/lý do nộp lần nữa
        else Attempt chưa nộp
            alt Bài chưa bắt đầu
                S->>S: EXAM_NOT_STARTED
            else Bài đang làm
                S->>R: repo_attempt_submit_tx(SUBMIT_MANUAL, now)
                R->>D: UPDATE attempt đúng user khi submitted_at IS NULL
                D->>D: Trigger kiểm hạn và chặn sửa lại bài đã nộp
                opt Constraint đúng lúc chạm deadline
                    S->>S: Đọc lại clock_unix_seconds()
                    S->>S: service_exam_finalize_due_tx(): chốt theo timeout nếu đã tới hạn
                end
                opt Nộp manual mới thành công
                    S->>R: service_exam_emit_result_tx(): đọc Result và gom ATTEMPT_SUBMITTED
                    alt Là room
                        S->>S: Gom ROOM_UPDATED gửi chủ phòng
                    else Là practice
                        S->>R: repo_exam_close_tx(now)
                        S->>S: exam_emit_practice_closed()
                    end
                end
            end
        end
        opt Các bước trước thành công
            S->>R: repo_attempt_result_load_tx()
            R->>D: SELECT attempt_history theo exam_id và user_id
            D-->>S: Result gồm điểm, số câu, giờ/lý do nộp
        end
        alt Thành công và COMMIT thành công
            S->>D: service_exam_finish(): COMMIT
            H-->>C: result
            H->>E: ATTEMPT_SUBMITTED và các events đã commit
            E-->>C: Mọi connection của đúng user nhận kết quả
        else Có lỗi
            S->>D: ROLLBACK nếu đã mở, dọn result/events tạm
            H-->>C: Response lỗi
        end
    end
```

## 2. Chốt tự động và dữ liệu dùng để tính điểm

```mermaid
%%{init: {"theme": "base", "flowchart": {"nodeSpacing": 24, "rankSpacing": 28, "curve": "linear"}, "themeVariables": {"fontFamily": "Segoe UI, Arial, sans-serif", "fontSize": "16px", "primaryTextColor": "#1e293b", "textColor": "#1e293b", "titleColor": "#334155", "clusterBkg": "#f8fafc", "clusterBorder": "#cbd5e1", "lineColor": "#94a3b8", "edgeLabelBackground": "#f8fafc"}}}%%
flowchart TD
    subgraph DIAGRAM_BG[" "]
        direction TD
        INPUT["Timer / CLOSE_ROOM / request phát hiện quá hạn"] --> TX["Trong transaction ghi của service"]
        TX --> WHO["service_exam_close_with_events_tx(): ghi nhận user chưa nộp"]
        WHO --> CLOSE["repo_exam_close_tx(): UPDATE exams.closed_at"]
        CLOSE --> TRIGGER["Trigger chốt attempts còn submitted_at NULL"]
        TRIGGER --> AT["submitted_at = min(deadline_at, closed_at)"]
        AT --> REASON{"Đóng tại/sau deadline?"}
        REASON -->|Có| TIMEOUT["submit_reason = timeout"]
        REASON -->|Không, chủ phòng đóng sớm| ROOM["submit_reason = room_closed"]
        TIMEOUT --> SCORE["repo_attempt_result_load_tx() từ attempt_history"]
        ROOM --> SCORE
        SNAP["attempt_questions của exam_id + user_id<br/>Snapshot riêng hoặc đề gốc"] --> SCORE
        ANSWERS["answers của đúng user và position<br/>Chỉ đếm lựa chọn bằng correct_option_position"] --> SCORE
        SCORE --> EVENTS["Gom ATTEMPT_SUBMITTED từng user và EXAM_CLOSED"]
        EVENTS --> COMMIT{"COMMIT thành công?"}
        COMMIT -->|Có| PUBLISH["Phát events, trả kết quả; giữ nguyên bài đã nộp sớm"]
        COMMIT -->|Không| FAIL["ROLLBACK toàn bộ đóng/chốt và hủy events"]
    end
    style DIAGRAM_BG fill:#f8fafc,stroke:#cbd5e1,stroke-width:1px;
    classDef normal fill:#eaf2fc,stroke:#7da4d0,color:#1e293b;
    class INPUT,TX,WHO,CLOSE,TRIGGER,AT,TIMEOUT,ROOM,SCORE,SNAP,ANSWERS,EVENTS,PUBLISH normal;
    classDef error fill:#fff1f2,stroke:#d9a0a7,color:#881337;
    class FAIL error;
    classDef decision fill:#dbeafe,stroke:#7da4d0,color:#1e293b;
    class REASON,COMMIT decision;
```

## Thứ tự đọc code

| Thứ tự | Nội dung cần nắm | Điểm bắt đầu |
| --- | --- | --- |
| 1 | Nhận SUBMIT_EXAM và response cá nhân | [server/src/exam/exam_handler.c](../../server/src/exam/exam_handler.c): `handle_submit_exam` |
| 2 | Nộp một lần, xử lý đã nộp và room/practice | [server/src/exam/exam_service.c](../../server/src/exam/exam_service.c): `service_exam_submit`, `service_exam_begin_owned`, `service_exam_finish` |
| 3 | Ghi submit và đọc điểm theo snapshot đúng user | [server/src/exam/exam_repository.c](../../server/src/exam/exam_repository.c): `repo_attempt_submit_tx`, `repo_attempt_result_load_tx`, `repo_exam_close_tx` |
| 4 | Chốt tự động, lấy Result và events từng người | [server/src/exam/exam_timer.c](../../server/src/exam/exam_timer.c): `service_exam_close_with_events_tx`, `service_exam_emit_result_tx`, `service_exam_finalize_due_tx`, `exam_emit_practice_closed` |
| 5 | Khóa lượt đã nộp, tự nộp khi close và view tính điểm | [server/sql/schema.sql](../../server/sql/schema.sql): `attempts_submit_once`, `attempt_history`, `attempt_questions`, `correct_count` |
| 6 | Phát event và log kết quả | [server/src/net/event_bus.c](../../server/src/net/event_bus.c): `event_bus_publish`, `log_lifecycle` |

## Điểm cần nhớ

- Nộp lại trả kết quả đã chốt, không đổi submitted_at/submit_reason và không chấm hai lần.
- Kết quả là correct_count/question_count; không tự quy đổi thành điểm JLPT hay điểm có trọng số.
- Câu chưa lưu lựa chọn không được tính đúng; server chỉ chấm dữ liệu đã ghi trong DB.
- Một người nộp sớm không đóng room; chủ phòng vẫn có thể đóng hoặc chờ deadline.
- Practice đóng sau khi người làm nộp; phần Việt đọc lịch sử/biểu đồ từ dữ liệu dùng chung.
- Đáp án đúng và giải thích không nằm trong Result; phải đi qua API review đủ quyền.

[Danh mục sơ đồ](README.md) · [Phân công](../PhanCongNhiemVu.md) · [Protocol](../protocol.md)
