# Danh mục, kiểm cấu hình và chọn/ghép đề dùng chung

**Người phụ trách:** Nguyễn Minh Quân — MSSV 20235815.

T09.1 của Quân, được CREATE_ROOM/START_ROOM và START_PRACTICE của Việt gọi lại. Kho hiện hành dùng câu đơn qua entry_id; quota và selection_unit đều tính theo câu, không tính nhóm.

## 1. Danh mục phục vụ form cấu hình

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client Main
    participant H as Catalog handler
    participant S as Catalog service
    participant D as SQLite

    rect rgb(248, 250, 252)
        C->>H: LIST_TOPICS(limit, offset)
        H->>S: handle_list_topics() gọi service_topic_list()
        S->>D: catalog_begin(): transaction đọc và kiểm phiên
        S->>D: SELECT topics, phân trang
        S->>D: catalog_finish(): COMMIT hoặc ROLLBACK
        S-->>H: Trang chủ đề hoặc lỗi
        H-->>C: items, limit, offset, has_more
        C->>H: LIST_QUESTION_TYPES(jlpt_level, topic_id, limit, offset)
        H->>S: service_question_type_list_available()
        S->>D: Transaction đọc, kiểm phiên và chủ đề nếu có
        S->>D: Đọc exam_available_types, số câu khả dụng theo độ khó
        S->>D: COMMIT nếu thành công, lỗi thì ROLLBACK
        S-->>H: Danh mục dạng + counts hoặc lỗi
        H-->>C: Trang dạng câu, selection_unit=question
        Note over C,D: Counts chỉ tham khảo, lúc tạo/bắt đầu phải kiểm kho lại
    end
```

## 2. Ghép ExamPlan và lưu snapshot

```mermaid
%%{init: {"theme": "base", "flowchart": {"nodeSpacing": 24, "rankSpacing": 28, "curve": "linear"}, "themeVariables": {"fontFamily": "Segoe UI, Arial, sans-serif", "fontSize": "16px", "primaryTextColor": "#1e293b", "textColor": "#1e293b", "titleColor": "#334155", "clusterBkg": "#f8fafc", "clusterBorder": "#cbd5e1", "lineColor": "#94a3b8", "edgeLabelBackground": "#f8fafc"}}}%%
flowchart TD
    subgraph DIAGRAM_BG[" "]
        direction TD
        CALL["Service phòng/luyện tập đã mở transaction"] --> VALIDATE["service_exam_config_validate_tx()"]
        VALIDATE --> VALID{"custom; quota, cấp/dạng, chủ đề, thời lượng hợp lệ?"}
        VALID -->|Không| BAD["INVALID_PAYLOAD hoặc lỗi DB"]
        VALID -->|Có| SECTION["service_exam_sections_build_tx(): một phần custom"]
        SECTION --> LOAD["repo_question_candidates_load_tx(): bank_ready_questions JOIN questions"]
        LOAD --> FILTER["Lọc is_active/readiness, cấp, chủ đề, dạng và độ khó"]
        FILTER --> MODE{"selection_mode"}
        MODE -->|total| TOTAL["select_questions_total(): quota độ khó 1..5"]
        MODE -->|by_type| TYPE["select_questions_by_type(): quota cố định trước quota bất kỳ"]
        TOTAL --> ENOUGH{"Chọn đủ, không trùng entry_id?"}
        TYPE --> ENOUGH
        ENOUGH -->|Không| SHORT["INSUFFICIENT_QUESTIONS"]
        ENOUGH -->|Có| SNAP["copy_snapshot(): đọc exam_snapshot_source theo entry_id"]
        SNAP --> PLAN["Dựng placement, đếm câu/độ khó trong ExamPlan"]
        PLAN --> FIT["exam_plan_validate_payload_sizes(): kiểm frame tối đa"]
        FIT --> USE{"Caller dùng plan để làm gì?"}
        USE -->|CREATE_ROOM| CHECK["Chỉ kiểm kho; giải phóng plan"]
        USE -->|START_ROOM / START_PRACTICE| STORE["repo_exam_plan_store_tx()"]
        STORE --> SAVE["SAVEPOINT nq_store_plan"]
        SAVE --> WRITE["Ghi exam_sections, exam_questions, exam_snapshots"]
        WRITE --> STORED{"Ghi đầy đủ?"}
        STORED -->|Có| RELEASE["RELEASE SAVEPOINT; caller còn giữ transaction"]
        STORED -->|Không| UNDO["ROLLBACK TO và RELEASE SAVEPOINT; trả lỗi"]
        SNAP -.->|Thiếu câu trong nguồn| SHORT
        FIT -.->|Quá frame hoặc lỗi| ERROR["PAYLOAD_TOO_LARGE hoặc lỗi tương ứng"]
        RELEASE --> COMMIT["Service caller quyết định COMMIT/ROLLBACK"]
    end
    style DIAGRAM_BG fill:#f8fafc,stroke:#cbd5e1,stroke-width:1px;
    classDef normal fill:#eaf2fc,stroke:#7da4d0,color:#1e293b;
    class CALL,VALIDATE,SECTION,LOAD,FILTER,TOTAL,TYPE,SNAP,PLAN,FIT,CHECK,STORE,SAVE,WRITE,RELEASE,COMMIT normal;
    classDef error fill:#fff1f2,stroke:#d9a0a7,color:#881337;
    class BAD,SHORT,UNDO,ERROR error;
    classDef decision fill:#dbeafe,stroke:#7da4d0,color:#1e293b;
    class VALID,MODE,ENOUGH,USE,STORED decision;
```

## 3. Phiên bản đề theo thành viên phòng

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant S as service_room_start()
    participant X as Bộ ghép
    participant D as SQLite

    rect rgb(248, 250, 252)
        S->>X: service_exam_plan_build_tx(): đề gốc
        S->>X: repo_exam_plan_store_tx(): lưu đề gốc
        S->>X: service_exam_room_versions_store_tx(exam, owner, config, base)
        X->>D: Đọc thành viên khác owner và kho ứng viên
        loop Từng thành viên, nếu còn khả năng tạo biến thể
            X->>X: draw_room_version(): thử bộ entry_id khác các bộ đã dùng
            alt Có bộ phù hợp
                X->>D: store_room_version(): room_attempt_snapshots của user
            else Không tìm được bộ khác sau các nhánh thử
                Note over X,D: Không ghi biến thể, attempt_questions dùng đề gốc
            else Lỗi DB hoặc bộ nhớ
                X-->>S: Trả lỗi để rollback toàn bộ lần bắt đầu
            end
        end
        X-->>S: APP_OK nếu lưu các phiên bản cần thiết thành công
        S->>S: service_exam_start_tx(), COMMIT
        Note over X,D: So sánh tập ID, đổi thứ tự cùng một bộ câu không được coi là bộ khác
    end
```

## Thứ tự đọc code

| Thứ tự | Nội dung cần nắm | Điểm bắt đầu |
| --- | --- | --- |
| 1 | Hai handler danh mục | [server/src/questions/catalog_handler.c](../../server/src/questions/catalog_handler.c): `handle_list_topics`, `handle_list_question_types` |
| 2 | Danh mục, phần custom và tải ứng viên | [server/src/questions/question_repository.c](../../server/src/questions/question_repository.c): `service_topic_list`, `service_question_type_list_available`, `service_exam_sections_build_tx`, `repo_question_candidates_load_tx` |
| 3 | Kiểm config, build plan và snapshot | [server/src/questions/exam_plan.c](../../server/src/questions/exam_plan.c): `service_exam_config_validate_tx`, `service_exam_plan_build_tx`, `copy_snapshot`, `exam_plan_validate_payload_sizes` |
| 4 | Thuật toán chọn không lặp câu | [server/src/questions/exam_selection.c](../../server/src/questions/exam_selection.c): `select_questions_total`, `select_questions_by_type` |
| 5 | Savepoint khi ghi và biến thể theo user | [server/src/questions/exam_plan.c](../../server/src/questions/exam_plan.c): `repo_exam_plan_store_tx`, `try_store`, `service_exam_room_versions_store_tx`, `draw_room_version`, `store_room_version` |
| 6 | View snapshot và đề thực tế theo lượt | [server/sql/schema.sql](../../server/sql/schema.sql): `exam_snapshot_source`, `attempt_questions`, `room_attempt_snapshots` |

## Điểm cần nhớ

- Service giữ transaction; các helper _tx không tự COMMIT transaction của service.
- Snapshot giữ nội dung, ngữ liệu, đáp án nội bộ và metadata media theo thời điểm bắt đầu; sửa kho về sau không đổi bài đã phát.
- Hiện chỉ tạo custom một phần; N1–N5 dùng lọc kho. Không mô tả mẫu đề thi JLPT đã bỏ khỏi main.
- Đề riêng của thành viên vẫn cùng số câu và thời lượng; không đủ bộ khác thì dùng bản gốc.
- Vòng gọi START_PRACTICE giữ nguyên tài liệu của Việt: [start-practice-server.md](start-practice-server.md).

[Danh mục sơ đồ](README.md) · [Phân công](../PhanCongNhiemVu.md) · [Protocol](../protocol.md)
