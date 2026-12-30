# Ghi log hoạt động

**Người phụ trách:** Nguyễn Minh Quân — MSSV 20235815.

Mục 14; T02 và tích hợp T04/T10/T12. Logger của Quân dùng chung cho cả hai thành viên; chỉ ghi các trường metadata được chọn và thông điệp đã kiểm.

## 1. Mở logger và ghi một dòng JSON

```mermaid
%%{init: {"theme": "base", "flowchart": {"nodeSpacing": 24, "rankSpacing": 28, "curve": "linear"}, "themeVariables": {"fontFamily": "Segoe UI, Arial, sans-serif", "fontSize": "16px", "primaryTextColor": "#1e293b", "textColor": "#1e293b", "titleColor": "#334155", "clusterBkg": "#f8fafc", "clusterBorder": "#cbd5e1", "lineColor": "#94a3b8", "edgeLabelBackground": "#f8fafc"}}}%%
flowchart TD
    subgraph DIAGRAM_BG[" "]
        direction TD
        OPEN["logger_open(config)"] --> DEST{"Có log_path?"}
        DEST -->|Không| STDERR["Dùng stderr"]
        DEST -->|Có| FILE["fopen(path, append)"]
        FILE --> SAFE{"File khác DB, cert và private key?"}
        SAFE -->|Không hoặc mở lỗi| FAIL["Đóng logger dở; trả INTERNAL_ERROR"]
        SAFE -->|Có| READY["Logger sẵn sàng"]
        STDERR --> READY
        READY --> WRITE["logger_write(level, kind, context, message)"]
        WRITE --> VALID{"Logger, enum, message và độ dài hợp lệ?"}
        VALID -->|Không| INVALID["INVALID_PAYLOAD"]
        VALID -->|Có| TIME["Lấy timestamp từ context hoặc clock_unix_seconds()"]
        TIME --> ESCAPE["json_stringn()/json_dumps(): escape message"]
        ESCAPE --> META["Ghi timestamp, level, kind và metadata được cho phép"]
        META --> MSG["Ghi message và xuống dòng"]
        MSG --> FLUSH["fflush() và kiểm ferror()"]
        FLUSH --> RESULT["APP_OK hoặc INTERNAL_ERROR"]
    end
    style DIAGRAM_BG fill:#f8fafc,stroke:#cbd5e1,stroke-width:1px;
    classDef normal fill:#eaf2fc,stroke:#7da4d0,color:#1e293b;
    class OPEN,STDERR,FILE,READY,WRITE,TIME,ESCAPE,META,MSG,FLUSH,RESULT normal;
    classDef error fill:#fff1f2,stroke:#d9a0a7,color:#881337;
    class FAIL,INVALID error;
    classDef decision fill:#dbeafe,stroke:#7da4d0,color:#1e293b;
    class DEST,SAFE,VALID decision;
```

## 2. Request và sự kiện vòng đời đi vào logger

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant N as Tầng mạng
    participant H as Router / Handler
    participant L as Logger
    participant E as Event bus
    participant F as File log / stderr

    rect rgb(248, 250, 252)
        N->>H: router_dispatch(request, now)
        H-->>N: Outcome, response và events
        N->>N: Tạo LogContext với request_id, action, connection và user nếu có
        N->>L: logger_request_result(context, outcome)
        L->>L: APP_OK thành INFO, INTERNAL_ERROR thành ERROR, lỗi khác WARN
        L->>F: logger_write(): một dòng JSON và flush
        N->>N: Xếp response vào hàng gửi
        N->>E: event_bus_publish(events đã commit)
        E->>E: log_lifecycle(): chọn loại event và exam_id/user_id
        E->>L: exam_started, attempt_submitted/attempt_timeout, exam_closed...
        L->>F: Dòng JSON vòng đời
        E->>N: Xếp event gửi tới client đủ quyền
        Note over N,F: Log request OK là kết quả xử lý, không phải xác nhận client đã nhận response
        opt Kết nối đóng
            N->>L: Ghi lý do connection_eof/io_error/timeout/queue_full...
            L->>F: Dòng log connection
        end
    end
```

## Thứ tự đọc code

| Thứ tự | Nội dung cần nắm | Điểm bắt đầu |
| --- | --- | --- |
| 1 | Kiểu mức log, loại log và metadata | [server/include/logger.h](../../server/include/logger.h): `LogContext`, `logger_write`, `logger_request_result` |
| 2 | Chọn stderr/file, kiểm file trùng và escape JSON | [server/src/logger/logger.c](../../server/src/logger/logger.c): `logger_open`, `same_file`, `logger_write`, `is_log_id` |
| 3 | Đổi outcome thành thông điệp và mức log | [server/src/logger/logger.c](../../server/src/logger/logger.c): `logger_request_result`, `logger_close` |
| 4 | Vị trí ghi kết quả request và lý do ngắt | [server/src/net/connection.c](../../server/src/net/connection.c): `respond`, `connection_close` |
| 5 | Log exam/session khi phân phối event | [server/src/net/event_bus.c](../../server/src/net/event_bus.c): `log_lifecycle`, `event_bus_publish` |
| 6 | server_ready/listening/stopped và lỗi khởi tạo | [server/src/app.c](../../server/src/app.c): `app_init`, `app_run`, `run_network`, `app_shutdown` |

## Điểm cần nhớ

- Logger không dump toàn bộ request: không ghi password, resume_token, token_hash hoặc nội dung đáp án.
- request_id và action chỉ được ghi nếu đúng bộ ký tự ID và giới hạn; message được escape để giữ một dòng JSON hợp lệ.
- LogContext hỗ trợ exam_id, nhưng request log chỉ có trường đó khi caller thực sự cung cấp; lifecycle event tự bổ sung exam_id.
- Sự kiện nghiệp vụ được log sau commit. Lỗi mạng sau commit không có nghĩa thao tác DB bị hủy.

[Danh mục sơ đồ](README.md) · [Phân công](../PhanCongNhiemVu.md) · [Protocol](../protocol.md)
