# Cấu hình và vòng đời server

**Người phụ trách:** Nguyễn Minh Quân — MSSV 20235815.

Phần Quân phụ trách: T02. Sơ đồ bám main đang dùng schema v9; vòng mạng chỉ được mở khi có đủ cặp TLS. Dịch vụ upload/phiên là module dùng chung được app khởi tạo và giải phóng.

## 1. Đọc cấu hình và khởi tạo tài nguyên

```mermaid
%%{init: {"theme": "base", "flowchart": {"nodeSpacing": 24, "rankSpacing": 28, "curve": "linear"}, "themeVariables": {"fontFamily": "Segoe UI, Arial, sans-serif", "fontSize": "16px", "primaryTextColor": "#1e293b", "textColor": "#1e293b", "titleColor": "#334155", "clusterBkg": "#f8fafc", "clusterBorder": "#cbd5e1", "lineColor": "#94a3b8", "edgeLabelBackground": "#f8fafc"}}}%%
flowchart TD
    subgraph DIAGRAM_BG[" "]
        direction TD
        ENTRY["main(argc, argv)"] --> HELP{"Chỉ yêu cầu trợ giúp?"}
        HELP -->|Có| USAGE["print_usage() và thoát thành công"]
        HELP -->|Không| CFG["config_load(): đọc host, port, DB, log, media, TLS, max_clients"]
        CFG --> VALID{"Tham số hợp lệ?"}
        VALID -->|Không| BAD["In lỗi và cú pháp; thoát thất bại"]
        VALID -->|Có| INIT["app_init(): cấp phát Application, config_copy()"]
        INIT --> LOG["logger_open(): stderr hoặc file append"]
        LOG --> DB["database_open(): DB đọc ghi, foreign_keys, schema v9"]
        DB --> SESS["session_registry_create()"]
        SESS --> UPLOAD["bank_upload_registry_create()"]
        UPLOAD --> TLS{"Có cặp chứng chỉ và khóa TLS?"}
        TLS -->|Có| CTX["tls_context_create(): tải và kiểm cặp TLS"]
        CTX --> NET["net_server_listen(): mở socket nghe"]
        NET --> READY["app_run(): ghi server_ready"]
        TLS -->|Không| CHECK["app_run(): kiểm DB, không có listener"]
        CHECK --> CLEAN["app_shutdown() và config_free()"]
        READY --> RUN["run_network(): vòng select"]
        RUN --> CLEAN
        INIT -.->|Lỗi ở bất kỳ bước khởi tạo| FAIL["app_shutdown(): dọn phần đã mở; trả lỗi"]
        LOG -.->|Lỗi| FAIL
        DB -.->|Lỗi| FAIL
        SESS -.->|Lỗi| FAIL
        UPLOAD -.->|Lỗi| FAIL
        CTX -.->|Lỗi| FAIL
        NET -.->|Lỗi| FAIL
        FAIL --> BAD
    end
    style DIAGRAM_BG fill:#f8fafc,stroke:#cbd5e1,stroke-width:1px;
    classDef normal fill:#eaf2fc,stroke:#7da4d0,color:#1e293b;
    classDef error fill:#fff1f2,stroke:#d9a0a7,color:#881337;
    class ENTRY,CFG,INIT,LOG,DB,SESS,UPLOAD,CTX,NET,READY,RUN,CHECK,CLEAN normal;
    class BAD,FAIL error;
    classDef decision fill:#dbeafe,stroke:#7da4d0,color:#1e293b;
    class HELP,VALID,TLS decision;
```

## 2. Chạy, dừng và dọn tài nguyên

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant M as main()
    participant A as Application
    participant N as Vòng mạng
    participant R as Tài nguyên dùng chung

    rect rgb(248, 250, 252)
        M->>A: app_run()
        A->>A: Chặn chạy app_run lần hai
        alt Có listener TLS
            A->>A: Cài handler SIGINT, SIGTERM, bỏ qua SIGPIPE
            A->>R: Ghi server_listening
            loop Chưa yêu cầu dừng và chưa có lỗi
                A->>N: net_server_run_once(timeout 1000 ms)
                N-->>A: APP_OK hoặc lỗi
            end
            Note over A: request_stop() chỉ đặt cờ sig_atomic_t
            A->>N: net_server_destroy()
            A->>A: Khôi phục signal handler trước đó
        else Chỉ kiểm DB
            A-->>M: Hoàn tất kiểm tra, không chạy select
        end
        M->>A: app_shutdown()
        A->>N: Dọn listener và mọi connection còn lại
        A->>R: Dọn TLS, upload registry và session registry
        A->>R: sqlite3_close_v2(), ghi server_stopped
        A->>R: logger_close(), config_free()
        A->>A: free(Application), đặt con trỏ NULL
        M->>M: config_free() cấu hình nguồn, trả exit code
    end
```

## Thứ tự đọc code

| Thứ tự | Nội dung cần nắm | Điểm bắt đầu |
| --- | --- | --- |
| 1 | Điểm vào, trợ giúp, exit code | [server/src/main.c](../../server/src/main.c): `main`, `print_usage` |
| 2 | Parse và kiểm các tham số | [server/src/config.c](../../server/src/config.c): `config_load`, `config_copy` |
| 3 | Thứ tự mở/chạy/dọn, xử lý signal | [server/src/app.c](../../server/src/app.c): `app_init`, `app_run`, `run_network`, `request_stop`, `app_shutdown` |
| 4 | Bật khóa ngoại và kiểm schema | [server/src/database/database.c](../../server/src/database/database.c): `database_open` |
| 5 | TLS và socket nghe | [server/src/net/tls_transport.c](../../server/src/net/tls_transport.c): `tls_context_create`, `tls_context_destroy` |
| 6 | Vòng mạng và dọn connection | [server/src/net/server.c](../../server/src/net/server.c): `net_server_listen`, `net_server_run_once`, `net_server_destroy` |

## Điểm cần nhớ

- Port và số client được kiểm trước khi mở listener; cặp TLS phải đủ, không chạy server plaintext.
- Không có TLS là chế độ kiểm DB, không phải server đang lắng nghe.
- app_shutdown() xử lý được trạng thái khởi tạo dở; các con trỏ được đặt NULL sau khi dọn.
- Chi tiết logger nằm ở [logging.md](logging.md), socket ở [socket-server.md](socket-server.md).

[Danh mục sơ đồ](README.md) · [Phân công](../PhanCongNhiemVu.md) · [Protocol](../protocol.md)
