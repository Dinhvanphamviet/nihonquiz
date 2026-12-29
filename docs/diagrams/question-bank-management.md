# Quản lý ngân hàng câu hỏi và media

Tài liệu dùng để trình bày bảo vệ phần quản trị ngân hàng câu hỏi. Hai nhóm chức năng chính là **quản lý câu hỏi** trong `server/src/question_bank/questions/` và **quản lý media** trong `server/src/question_bank/media/`.

Các sơ đồ bám theo code hiện tại. Mũi tên Client–Server rút gọn tầng IPC, đóng khung JSON và xử lý socket. Handler chuyển request/response; service xác minh quyền và quản lý giao dịch; repository thực hiện truy vấn SQLite trong giao dịch của bên gọi.

## 1. Tổ chức module và trách nhiệm các tầng

```mermaid
%%{init: {"theme": "base", "flowchart": {"htmlLabels": false, "nodeSpacing": 65, "rankSpacing": 85, "padding": 24, "curve": "linear", "useMaxWidth": false}, "themeVariables": {"darkMode": false, "background": "#f8fafc", "fontFamily": "Segoe UI, Arial, sans-serif", "fontSize": "16px", "primaryColor": "#eaf2fc", "primaryTextColor": "#0f172a", "primaryBorderColor": "#6485ac", "secondaryColor": "#f1f5f9", "secondaryTextColor": "#0f172a", "secondaryBorderColor": "#94a3b8", "tertiaryColor": "#eaf2fc", "tertiaryTextColor": "#0f172a", "tertiaryBorderColor": "#6485ac", "textColor": "#0f172a", "titleColor": "#0f172a", "lineColor": "#64748b", "nodeBkg": "#eaf2fc", "nodeBorder": "#6485ac", "nodeTextColor": "#0f172a", "mainBkg": "#eaf2fc", "edgeLabelBackground": "#f1f5f9", "clusterBkg": "#f1f5f9", "clusterBorder": "#94a3b8", "actorBkg": "#eaf2fc", "actorBorder": "#6485ac", "actorTextColor": "#0f172a", "actorLineColor": "#64748b", "signalColor": "#475569", "signalTextColor": "#0f172a", "labelBoxBkgColor": "#f1f5f9", "labelBoxBorderColor": "#94a3b8", "labelTextColor": "#0f172a", "loopTextColor": "#0f172a", "noteBkgColor": "#fff7dd", "noteBorderColor": "#c7a758", "noteTextColor": "#0f172a", "activationBkgColor": "#dbeafe", "activationBorderColor": "#6485ac", "labelColor": "#0f172a", "relationColor": "#64748b", "relationLabelColor": "#0f172a", "attributeBackgroundColorOdd": "#f8fafc", "attributeBackgroundColorEven": "#eaf2fc"}, "htmlLabels": false, "themeCSS": "& { background-color: #f8fafc !important; } text, .nodeLabel, .edgeLabel, .label, .messageText, .loopText, .noteText { fill: #0f172a !important; color: #0f172a !important; } .node rect, .node polygon, .node path { fill: #eaf2fc !important; stroke: #6485ac !important; } .cluster rect { fill: #f1f5f9 !important; stroke: #94a3b8 !important; } .edgeLabel rect, .labelBkg { fill: #f1f5f9 !important; opacity: 1 !important; }"}}%%
flowchart LR
    UI["Giao diện ngân hàng câu hỏi"] --> MAIN["Electron Main: BankController"]
    MAIN -->|"Request BANK_* qua TCP"| ROUTER["Server: router"]

    subgraph QUESTIONS["Quản lý câu hỏi: questions/"]
        direction LR
        QH["bank_handler.c: đọc request, dựng response"]
        QS["bank_service.c: quyền và giao dịch"]
        QV["bank_entry_validation.c: kiểm tra nội dung và liên kết"]
        QR["bank_repository.c: đọc, lọc, đổi trạng thái"]
        QW["bank_entry_write.c: ghi câu và thành phần con"]
        QH --> QS
        QS --> QR
        QS --> QW
        QW --> QV
    end

    subgraph MEDIA["Quản lý media: media/"]
        direction LR
        MH["bank_media_handler.c: đọc request, dựng response"]
        MS["bank_media_service.c: danh sách và xem trước"]
        UP["bank_upload.c: vòng đời upload"]
        MR["bank_media_repository.c: metadata asset"]
        MH --> MS
        MH --> UP
        MS --> MR
        UP --> MR
    end

    ROUTER --> QH
    ROUTER --> MH
    QS --> AUTH["Xác minh phiên và quyền admin tại server"]
    MS --> AUTH
    UP --> AUTH
    QR --> DB[("SQLite")]
    QW --> DB
    QV --> DB
    MR --> DB
    MS -->|"Đọc qua asset_read_chunk()"| FILES["Tệp ảnh/audio dưới media_root"]
    UP -->|"Tạo tệp tạm và công bố tệp mới"| FILES

    classDef default fill:#eaf2fc,stroke:#6485ac,color:#0f172a,stroke-width:1.5px;
    linkStyle default stroke:#64748b,stroke-width:1.8px;
```

**Ý chính khi trình bày:** việc chia thư mục tương ứng hai nghiệp vụ; mỗi nhóm vẫn tuân theo các tầng handler → service → repository. Helper chung về JSON, chuỗi và phân trang nằm ở thư mục gốc `question_bank/`. Client kiểm tra quyền để điều khiển giao diện; server vẫn xác minh phiên và đọc lại role trong database.

## 2. Quan hệ dữ liệu của ngân hàng câu hỏi

```mermaid
%%{init: {"theme": "base", "themeVariables": {"darkMode": false, "background": "#f8fafc", "fontFamily": "Segoe UI, Arial, sans-serif", "fontSize": "16px", "primaryColor": "#eaf2fc", "primaryTextColor": "#0f172a", "primaryBorderColor": "#6485ac", "secondaryColor": "#f1f5f9", "secondaryTextColor": "#0f172a", "secondaryBorderColor": "#94a3b8", "tertiaryColor": "#eaf2fc", "tertiaryTextColor": "#0f172a", "tertiaryBorderColor": "#6485ac", "textColor": "#0f172a", "titleColor": "#0f172a", "lineColor": "#64748b", "nodeBkg": "#eaf2fc", "nodeBorder": "#6485ac", "nodeTextColor": "#0f172a", "mainBkg": "#eaf2fc", "edgeLabelBackground": "#f1f5f9", "clusterBkg": "#f1f5f9", "clusterBorder": "#94a3b8", "actorBkg": "#eaf2fc", "actorBorder": "#6485ac", "actorTextColor": "#0f172a", "actorLineColor": "#64748b", "signalColor": "#475569", "signalTextColor": "#0f172a", "labelBoxBkgColor": "#f1f5f9", "labelBoxBorderColor": "#94a3b8", "labelTextColor": "#0f172a", "loopTextColor": "#0f172a", "noteBkgColor": "#fff7dd", "noteBorderColor": "#c7a758", "noteTextColor": "#0f172a", "activationBkgColor": "#dbeafe", "activationBorderColor": "#6485ac", "labelColor": "#0f172a", "relationColor": "#64748b", "relationLabelColor": "#0f172a", "attributeBackgroundColorOdd": "#f8fafc", "attributeBackgroundColorEven": "#eaf2fc"}, "htmlLabels": false, "themeCSS": "& { background-color: #f8fafc !important; } text, .nodeLabel, .edgeLabel, .label, .messageText, .loopText, .noteText { fill: #0f172a !important; color: #0f172a !important; } .node rect, .node polygon, .node path { fill: #eaf2fc !important; stroke: #6485ac !important; } .cluster rect { fill: #f1f5f9 !important; stroke: #94a3b8 !important; } .edgeLabel rect, .labelBkg { fill: #f1f5f9 !important; opacity: 1 !important; }"}}%%
erDiagram
    direction LR
    bank_question_ids ||--o| questions : "ID mục ổn định"
    questions ||--o| bank_question_details : "metadata theo entry_id"
    questions ||--o{ stimuli : "ngữ liệu theo entry_id"
    questions ||--o{ question_options : "lựa chọn theo questions.id"
    topics ||--o{ questions : "phân loại chủ đề"
    jlpt_question_types ||--o{ jlpt_level_question_types : "dạng được phép ở từng cấp"
    jlpt_level_question_types |o--o{ questions : "cặp trình độ và dạng"
    bank_question_ids ||--o{ exam_snapshots : "tham chiếu đề gốc"
    bank_question_ids ||--o{ room_attempt_snapshots : "tham chiếu đề cá nhân"

    bank_question_ids {
        INTEGER id PK
    }
    bank_question_details {
        INTEGER id PK,FK
        TEXT instructions_json
        TEXT transcript
        INTEGER difficulty
        INTEGER is_active
    }
    questions {
        INTEGER id PK
        INTEGER entry_id FK,UK
        INTEGER position
        INTEGER topic_id FK
        TEXT jlpt_level FK
        TEXT question_type FK
        INTEGER difficulty
        TEXT prompt_json
        TEXT target_ref_id
        INTEGER correct_option_position FK
        INTEGER is_active
    }
    question_options {
        INTEGER question_id PK,FK
        INTEGER position PK
        TEXT presentation
        TEXT content_json
    }
    stimuli {
        INTEGER entry_id PK,FK
        INTEGER position PK
        TEXT label
        TEXT content_json
    }
    topics {
        INTEGER id PK
        TEXT name UK
    }
    jlpt_question_types {
        TEXT code PK
        TEXT category
        INTEGER option_count
    }
    jlpt_level_question_types {
        TEXT jlpt_level PK
        TEXT question_type PK,FK
    }
    assets {
        TEXT id PK
        TEXT kind
        TEXT storage_key UK
        TEXT media_type
        TEXT sha256
        INTEGER byte_size
    }
    exam_snapshots {
        INTEGER exam_id PK,FK
        INTEGER section_position PK,FK
        INTEGER position PK
        INTEGER entry_id FK
        TEXT payload_json
    }
    room_attempt_snapshots {
        INTEGER exam_id PK,FK
        INTEGER user_id PK,FK
        INTEGER section_position PK,FK
        INTEGER position PK
        INTEGER entry_id FK
        TEXT payload_json
    }
```

Đây là phần ERD tập trung vào ngân hàng; không vẽ các bảng tài khoản và đề thi được tham chiếu bên ngoài phạm vi này. Các điểm cần giải thích:

- `bank_question_ids.id` là ID mục ngân hàng ổn định; `questions.id` là ID dòng nội dung. `questions.entry_id` là duy nhất và `position=1`, nên mỗi mục chứa tối đa một câu; mục hợp lệ để sử dụng phải có đủ nội dung và metadata.
- `bank_question_details.id` và `stimuli.entry_id` tham chiếu `questions.entry_id` bằng khóa ngoại hoãn kiểm tra đến cuối giao dịch.
- `correct_option_position` cùng `questions.id` tạo khóa ngoại ghép tới `(question_options.question_id, position)`. Nhờ hoãn kiểm tra, code có thể ghi câu trước rồi ghi lựa chọn trong cùng giao dịch.
- Trình độ N1–N5, dạng câu và độ khó 1–5 là các thuộc tính riêng. Bộ ghép đề dùng `questions.difficulty`.
- Node ảnh/audio trong tài liệu JSON chứa `asset_version_id` trỏ tới `assets.id`. Đây là **liên kết được code/view kiểm tra**, không phải khóa ngoại SQL trực tiếp, nên bảng `assets` được để riêng trên sơ đồ.
- Snapshot lưu nội dung câu và ngữ liệu tại thời điểm chốt; việc sửa ngân hàng không cập nhật lại nội dung snapshot đã có.

## 3. Thêm hoặc sửa câu hỏi

```mermaid
%%{init: {"theme": "base", "sequence": {"actorMargin": 120, "messageMargin": 42, "wrap": true, "width": 250, "useMaxWidth": false, "height": 58, "diagramMarginX": 40, "diagramMarginY": 24, "boxMargin": 20, "noteMargin": 18, "wrapPadding": 18}, "themeVariables": {"darkMode": false, "background": "#f8fafc", "fontFamily": "Segoe UI, Arial, sans-serif", "fontSize": "16px", "primaryColor": "#eaf2fc", "primaryTextColor": "#0f172a", "primaryBorderColor": "#6485ac", "secondaryColor": "#f1f5f9", "secondaryTextColor": "#0f172a", "secondaryBorderColor": "#94a3b8", "tertiaryColor": "#eaf2fc", "tertiaryTextColor": "#0f172a", "tertiaryBorderColor": "#6485ac", "textColor": "#0f172a", "titleColor": "#0f172a", "lineColor": "#64748b", "nodeBkg": "#eaf2fc", "nodeBorder": "#6485ac", "nodeTextColor": "#0f172a", "mainBkg": "#eaf2fc", "edgeLabelBackground": "#f1f5f9", "clusterBkg": "#f1f5f9", "clusterBorder": "#94a3b8", "actorBkg": "#eaf2fc", "actorBorder": "#6485ac", "actorTextColor": "#0f172a", "actorLineColor": "#64748b", "signalColor": "#475569", "signalTextColor": "#0f172a", "labelBoxBkgColor": "#f1f5f9", "labelBoxBorderColor": "#94a3b8", "labelTextColor": "#0f172a", "loopTextColor": "#0f172a", "noteBkgColor": "#fff7dd", "noteBorderColor": "#c7a758", "noteTextColor": "#0f172a", "activationBkgColor": "#dbeafe", "activationBorderColor": "#6485ac", "labelColor": "#0f172a", "relationColor": "#64748b", "relationLabelColor": "#0f172a", "attributeBackgroundColorOdd": "#f8fafc", "attributeBackgroundColorEven": "#eaf2fc", "actorFontSize": "16px", "messageFontSize": "15px", "noteFontSize": "14px"}, "htmlLabels": false, "themeCSS": "& { background-color: #f8fafc !important; } text, .nodeLabel, .edgeLabel, .label, .messageText, .loopText, .noteText { fill: #0f172a !important; color: #0f172a !important; } .node rect, .node polygon, .node path { fill: #eaf2fc !important; stroke: #6485ac !important; } .cluster rect { fill: #f1f5f9 !important; stroke: #94a3b8 !important; } .edgeLabel rect, .labelBkg { fill: #f1f5f9 !important; opacity: 1 !important; } & { width: 2000px !important; min-width: 2000px !important; max-width: none !important; height: auto !important; }"}}%%
sequenceDiagram
    participant C as Client Main
    participant H as Handler câu hỏi
    participant S as Service câu hỏi
    participant R as Repository và validation
    participant D as SQLite

    C->>H: BANK_CREATE_QUESTION hoặc BANK_UPDATE_QUESTION
    H->>H: Kiểm tra request và payload, wire_entry()
    H->>S: service_bank_create_question() hoặc service_bank_update_question()
    S->>S: write_question() → begin()
    S->>D: BEGIN IMMEDIATE
    Note over S,D: BEGIN lỗi: trả lỗi ngay, không rollback giao dịch của bên khác
    S->>S: require_admin_tx(): xác minh phiên và role hiện tại

    alt Phiên hoặc quyền không hợp lệ
        S->>D: ROLLBACK giao dịch vừa mở
        S-->>H: Mã lỗi xác thực hoặc FORBIDDEN
    else Được phép xử lý
        opt Là yêu cầu sửa
            S->>R: repo_bank_question_is_referenced_tx()
            R->>D: Kiểm tra hai bảng snapshot
            D-->>R: Có hoặc chưa có tham chiếu
            R-->>S: Kết quả kiểm tra hoặc lỗi
        end
        Note over S,R: Chỉ thực hiện bước tiếp theo khi bước trước thành công
        alt Sửa mục chưa được tham chiếu
            S->>R: repo_bank_update_question_tx()
            R->>R: Kiểm tra cấu trúc và liên kết database
            R->>D: Cập nhật metadata, thay ngữ liệu, câu và lựa chọn
        else Tạo mới hoặc sửa mục đã được tham chiếu
            S->>R: repo_bank_create_question_tx()
            R->>R: Kiểm tra cấu trúc và liên kết database
            R->>D: Tạo ID, metadata, ngữ liệu, câu và lựa chọn
            opt Đang tạo phiên bản thay cho mục đã dùng và chưa có lỗi
                S->>R: repo_bank_set_question_active_tx(ID cũ, false)
                R->>D: Kiểm tra tham chiếu của đề chưa bắt đầu
                Note over R,D: Có tham chiếu đang chờ: trả INVALID_STATE, toàn bộ thao tác sẽ rollback
                R->>D: Tắt mục cũ nếu được phép
            end
        end
        opt Các bước ghi thành công
            S->>R: repo_bank_get_question_tx(ID thực tế)
            R->>D: Đọc lại toàn bộ mục và readiness
            R-->>S: Chi tiết vừa ghi
            S->>S: Nếu lưu bật: phải eligible_now=true
            S->>S: bank_entry_readback_fits(): phải đọc lại vừa frame
        end
        alt Các bước kiểm tra thành công
            S->>D: COMMIT, kiểm tra cả khóa ngoại hoãn
            alt COMMIT thành công
                S-->>H: question_id, previous_question_id, created_version
            else COMMIT thất bại
                S->>D: ROLLBACK
                S-->>H: Mã lỗi
            end
        else Có lỗi ghi hoặc kiểm tra
            S->>D: ROLLBACK toàn bộ thay đổi
            S-->>H: Mã lỗi
        end
    end
    H-->>C: Response thành công hoặc lỗi qua tầng mạng
```

**Ý chính khi trình bày:** toàn bộ thao tác lưu là một giao dịch. Tạo phiên bản mới và tắt mục cũ cùng thành công hoặc cùng bị hoàn tác. Lưu nháp vẫn phải thỏa cấu trúc và liên kết dữ liệu; chỉ bỏ yêu cầu câu phải sẵn sàng dùng ngay.

Hai hàm cùng tên `write_question()` có vai trò khác nhau: hàm trong `questions/bank_handler.c` chuyển request thành struct C; hàm trong `questions/bank_service.c` quyết định cách lưu và quản lý giao dịch.

## 4. Bật hoặc tắt câu hỏi

```mermaid
%%{init: {"theme": "base", "flowchart": {"htmlLabels": false, "nodeSpacing": 65, "rankSpacing": 85, "padding": 24, "curve": "linear", "useMaxWidth": false}, "themeVariables": {"darkMode": false, "background": "#f8fafc", "fontFamily": "Segoe UI, Arial, sans-serif", "fontSize": "16px", "primaryColor": "#eaf2fc", "primaryTextColor": "#0f172a", "primaryBorderColor": "#6485ac", "secondaryColor": "#f1f5f9", "secondaryTextColor": "#0f172a", "secondaryBorderColor": "#94a3b8", "tertiaryColor": "#eaf2fc", "tertiaryTextColor": "#0f172a", "tertiaryBorderColor": "#6485ac", "textColor": "#0f172a", "titleColor": "#0f172a", "lineColor": "#64748b", "nodeBkg": "#eaf2fc", "nodeBorder": "#6485ac", "nodeTextColor": "#0f172a", "mainBkg": "#eaf2fc", "edgeLabelBackground": "#f1f5f9", "clusterBkg": "#f1f5f9", "clusterBorder": "#94a3b8", "actorBkg": "#eaf2fc", "actorBorder": "#6485ac", "actorTextColor": "#0f172a", "actorLineColor": "#64748b", "signalColor": "#475569", "signalTextColor": "#0f172a", "labelBoxBkgColor": "#f1f5f9", "labelBoxBorderColor": "#94a3b8", "labelTextColor": "#0f172a", "loopTextColor": "#0f172a", "noteBkgColor": "#fff7dd", "noteBorderColor": "#c7a758", "noteTextColor": "#0f172a", "activationBkgColor": "#dbeafe", "activationBorderColor": "#6485ac", "labelColor": "#0f172a", "relationColor": "#64748b", "relationLabelColor": "#0f172a", "attributeBackgroundColorOdd": "#f8fafc", "attributeBackgroundColorEven": "#eaf2fc"}, "htmlLabels": false, "themeCSS": "& { background-color: #f8fafc !important; } text, .nodeLabel, .edgeLabel, .label, .messageText, .loopText, .noteText { fill: #0f172a !important; color: #0f172a !important; } .node rect, .node polygon, .node path { fill: #eaf2fc !important; stroke: #6485ac !important; } .cluster rect { fill: #f1f5f9 !important; stroke: #94a3b8 !important; } .edgeLabel rect, .labelBkg { fill: #f1f5f9 !important; opacity: 1 !important; }"}}%%
flowchart LR
    A["BANK_SET_QUESTION_ACTIVE"] --> B["Handler kiểm tra ID và trạng thái"]
    B --> C["Service mở giao dịch ghi và xác minh admin"]
    C --> G{"Yêu cầu bật?"}
    C -.->|"Quyền không hợp lệ"| RB["ROLLBACK giao dịch đã mở và trả lỗi"]
    G -->|"Không: yêu cầu tắt"| W{"Snapshot của đề chưa bắt đầu đang tham chiếu?"}
    W -->|"Có"| RB
    W -->|"Không"| OFF["Đặt bank_question_details.is_active = 0"]
    G -->|"Có"| ON["Đặt bank_question_details.is_active = 1"]
    OFF --> SUMMARY["Đọc lại summary và readiness"]
    ON --> SUMMARY
    SUMMARY --> CHECK{"Đang yêu cầu bật?"}
    CHECK -->|"Không"| COMMIT["COMMIT"]
    CHECK -->|"Có"| READY{"eligible_now = true?"}
    READY -->|"Không"| RB
    READY -->|"Có"| SIZE{"Một câu công khai vừa frame?"}
    SIZE -->|"Không"| RB
    SIZE -->|"Có"| COMMIT
    COMMIT --> OK["Trả summary nếu commit thành công"]
    COMMIT -.->|"Commit lỗi"| RB

    classDef default fill:#eaf2fc,stroke:#6485ac,color:#0f172a,stroke-width:1.5px;
    linkStyle default stroke:#64748b,stroke-width:1.8px;
```

Sơ đồ tập trung các nhánh nghiệp vụ; lỗi mở giao dịch được trả ngay, lỗi truy vấn/câu không tồn tại trong giao dịch đều dẫn tới rollback.

**Ý chính khi trình bày:** bật cờ chưa đủ để câu được chọn vào đề. View `bank_ready_questions` kiểm tra thêm lựa chọn, đáp án đúng, nội dung, target và media. `eligible_now` thể hiện có dòng trong view; `jlpt_options_valid` là thông tin riêng về lựa chọn theo dạng JLPT và có thể bằng false mà câu vẫn dùng được cho đề tùy chỉnh. API bật/tắt chỉ đổi cờ ở `bank_question_details`, không sửa nội dung hoặc `questions.is_active`.

## 5. Upload và đăng ký phiên bản media

```mermaid
%%{init: {"theme": "base", "sequence": {"actorMargin": 120, "messageMargin": 42, "wrap": true, "width": 250, "useMaxWidth": false, "height": 58, "diagramMarginX": 40, "diagramMarginY": 24, "boxMargin": 20, "noteMargin": 18, "wrapPadding": 18}, "themeVariables": {"darkMode": false, "background": "#f8fafc", "fontFamily": "Segoe UI, Arial, sans-serif", "fontSize": "16px", "primaryColor": "#eaf2fc", "primaryTextColor": "#0f172a", "primaryBorderColor": "#6485ac", "secondaryColor": "#f1f5f9", "secondaryTextColor": "#0f172a", "secondaryBorderColor": "#94a3b8", "tertiaryColor": "#eaf2fc", "tertiaryTextColor": "#0f172a", "tertiaryBorderColor": "#6485ac", "textColor": "#0f172a", "titleColor": "#0f172a", "lineColor": "#64748b", "nodeBkg": "#eaf2fc", "nodeBorder": "#6485ac", "nodeTextColor": "#0f172a", "mainBkg": "#eaf2fc", "edgeLabelBackground": "#f1f5f9", "clusterBkg": "#f1f5f9", "clusterBorder": "#94a3b8", "actorBkg": "#eaf2fc", "actorBorder": "#6485ac", "actorTextColor": "#0f172a", "actorLineColor": "#64748b", "signalColor": "#475569", "signalTextColor": "#0f172a", "labelBoxBkgColor": "#f1f5f9", "labelBoxBorderColor": "#94a3b8", "labelTextColor": "#0f172a", "loopTextColor": "#0f172a", "noteBkgColor": "#fff7dd", "noteBorderColor": "#c7a758", "noteTextColor": "#0f172a", "activationBkgColor": "#dbeafe", "activationBorderColor": "#6485ac", "labelColor": "#0f172a", "relationColor": "#64748b", "relationLabelColor": "#0f172a", "attributeBackgroundColorOdd": "#f8fafc", "attributeBackgroundColorEven": "#eaf2fc", "actorFontSize": "16px", "messageFontSize": "15px", "noteFontSize": "14px"}, "htmlLabels": false, "themeCSS": "& { background-color: #f8fafc !important; } text, .nodeLabel, .edgeLabel, .label, .messageText, .loopText, .noteText { fill: #0f172a !important; color: #0f172a !important; } .node rect, .node polygon, .node path { fill: #eaf2fc !important; stroke: #6485ac !important; } .cluster rect { fill: #f1f5f9 !important; stroke: #94a3b8 !important; } .edgeLabel rect, .labelBkg { fill: #f1f5f9 !important; opacity: 1 !important; } & { width: 2000px !important; min-width: 2000px !important; max-width: none !important; height: auto !important; }"}}%%
sequenceDiagram
    participant C as Client Main
    participant H as Handler media
    participant U as Upload service và registry
    participant F as Tệp media
    participant D as SQLite

    C->>H: BANK_UPLOAD_BEGIN(kind, media_type, byte_size)
    H->>U: service_bank_upload_begin()
    U->>D: Mở giao dịch đọc, xác minh phiên admin
    U->>U: Kiểm tra MIME khai báo và dung lượng
    U->>D: Kết thúc giao dịch đọc
    U->>U: Dọn lượt hết hạn và tìm slot trống
    U->>F: Tạo tệp tạm với tên do server sinh
    U->>U: Gắn upload với user_id và session_id
    U-->>H: upload_id, next_offset=0, byte_size, expires_at
    H-->>C: Trạng thái upload ban đầu

    loop Các đoạn dữ liệu cho tới khi đủ byte
        C->>H: BANK_UPLOAD_CHUNK(upload_id, offset, data_base64)
        H->>H: Giải mã base64 thành byte
        H->>U: service_bank_upload_chunk()
        U->>D: Mở giao dịch đọc, xác minh lại phiên admin
        U->>U: Kiểm chủ upload, hạn dùng, offset và độ dài
        U->>D: Kết thúc giao dịch đọc
        U->>F: pwrite() đoạn byte vào đúng vị trí
        U->>U: Ghi đủ: tăng next_offset và gia hạn upload
        U-->>H: Trạng thái tiến độ mới
        H-->>C: Xác nhận số byte đã nhận
    end
    Note over U,F: CHUNK lỗi ghi: dọn lượt upload vì tệp có thể đã được ghi một phần

    alt Người dùng hủy trước khi hoàn tất
        C->>H: BANK_UPLOAD_ABORT(upload_id)
        H->>U: service_bank_upload_abort()
        U->>D: Xác minh admin trong giao dịch đọc
        U->>U: Tìm upload và kiểm tra đúng chủ phiên
        U->>D: Kết thúc giao dịch đọc
        U->>F: Xóa tệp tạm thuộc lượt upload
        U->>U: Giải phóng slot nếu xóa thành công
        H-->>C: Xác nhận hủy hoặc lỗi
    else Yêu cầu hoàn tất
        C->>H: BANK_UPLOAD_FINISH(upload_id)
        H->>U: service_bank_upload_finish()
        U->>D: BEGIN IMMEDIATE và xác minh lại admin
        U->>U: Tìm upload, kiểm chủ phiên và số byte
        alt Chưa đủ byte
            U->>D: ROLLBACK
            U-->>H: INVALID_STATE, giữ upload để gửi tiếp
        else Đủ byte và đúng chủ phiên
            U->>F: inspect_file(): kiểm kích thước, MIME thực và tính SHA-256
            U->>F: publish_file(): fsync và hard link sang tên asset mới
            opt Kiểm tra và công bố tệp thành công
                U->>D: repo_bank_insert_asset_tx(): INSERT metadata phiên bản mới
                U->>D: COMMIT nếu INSERT thành công
            end
            alt Kiểm tra, công bố, INSERT và COMMIT thành công
                U->>U: Giữ asset đã đăng ký, giải phóng slot upload
                U-->>H: Metadata của asset mới
            else Có lỗi ở giai đoạn hoàn tất
                U->>D: ROLLBACK
                U->>F: Thử xóa tệp mới thuộc lượt upload
                U->>U: Dọn tài nguyên và giải phóng slot
                U-->>H: Mã lỗi
            end
        end
        H-->>C: Metadata hoặc lỗi qua tầng mạng
    end
```

Sơ đồ thể hiện luồng nghiệp vụ sau khi các bước xác thực tương ứng thành công; lỗi quyền, hết hạn hoặc sai chủ phiên làm dừng thao tác tại bước kiểm tra. Mỗi request xác minh lại phiên; server không giữ giao dịch database mở trong suốt thời gian client truyền tệp. `FINISH` giữ giao dịch ghi trong bước kiểm tra và đăng ký.

**Ý chính khi trình bày:** tệp thật nằm trên filesystem, database giữ metadata. Chuỗi MIME ở BEGIN chỉ là khai báo; FINISH mới đối chiếu header tệp và tự tính mã băm bằng thư viện. Asset đã đăng ký là một phiên bản bất biến; upload tệp thay thế tạo phiên bản mới. Giao dịch SQLite không bao trùm filesystem, vì vậy code có bước dọn tệp khi lỗi; tiến trình bị dừng đột ngột giữa công bố tệp và commit vẫn có thể để lại tệp mồ côi.

## 6. Đường dẫn đối chiếu khi mở code bảo vệ

| Nội dung | Code chính |
|---|---|
| Nhận request câu hỏi và dựng response | [questions/bank_handler.c](../../server/src/question_bank/questions/bank_handler.c) |
| Quyết định cách thêm/sửa và commit/rollback | [questions/bank_service.c](../../server/src/question_bank/questions/bank_service.c) |
| Danh sách, bộ lọc, readiness và bật/tắt | [questions/bank_repository.c](../../server/src/question_bank/questions/bank_repository.c) |
| Kiểm tra cấu trúc, chủ đề, dạng/cấp và media của câu | [questions/bank_entry_validation.c](../../server/src/question_bank/questions/bank_entry_validation.c) |
| Ghi metadata, ngữ liệu, câu hỏi và lựa chọn | [questions/bank_entry_write.c](../../server/src/question_bank/questions/bank_entry_write.c) |
| Nhận request media | [media/bank_media_handler.c](../../server/src/question_bank/media/bank_media_handler.c) |
| Xác minh quyền, danh sách và xem trước media | [media/bank_media_service.c](../../server/src/question_bank/media/bank_media_service.c) |
| Đọc/ghi metadata asset | [media/bank_media_repository.c](../../server/src/question_bank/media/bank_media_repository.c) |
| Vòng đời upload và thao tác tệp | [media/bank_upload.c](../../server/src/question_bank/media/bank_upload.c) |
| Schema câu hỏi và điều kiện sẵn sàng | [bank.sql](../../server/sql/bank.sql) |
| Danh mục, media, snapshot và nguồn chọn đề | [schema.sql](../../server/sql/schema.sql) |

Khi trình bày: giới thiệu sơ đồ 1, giải thích dữ liệu bằng sơ đồ 2, sau đó dùng sơ đồ 3–5 để lần theo các nghiệp vụ. Nếu thời gian ngắn, ưu tiên sơ đồ 1, 3 và 5; mở code ở đúng hàm thay vì đọc lần lượt toàn bộ file.
