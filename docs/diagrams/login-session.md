# Đăng nhập và quản lý phiên

Sơ đồ để học task 4, bám theo code hiện tại. Các bước TCP dưới đây chạy qua TLS; phần đóng khung, IPC và xử lý lỗi nội bộ được rút gọn để tập trung vào phiên đăng nhập.

## Luồng tổng quát

```mermaid
%%{init: {"theme": "base", "themeVariables": {"fontFamily": "Arial, sans-serif", "fontSize": "15px", "primaryColor": "#eaf2fc", "primaryTextColor": "#1e293b", "primaryBorderColor": "#7da4d0", "secondaryColor": "#f1f5f9", "tertiaryColor": "#f8fafc", "clusterBkg": "#f8fafc", "clusterBorder": "#cbd5e1", "titleColor": "#334155", "textColor": "#1e293b", "lineColor": "#94a3b8", "edgeLabelBackground": "#f8fafc"}, "fontFamily": "Arial, sans-serif", "htmlLabels": false, "themeCSS": ".nodeLabel, .edgeLabel, .label, text, tspan { font-family: Arial, sans-serif !important; font-size: 15px !important; letter-spacing: 0 !important; }", "flowchart": {"htmlLabels": false, "padding": 32, "nodeSpacing": 65, "rankSpacing": 60, "curve": "linear"}}}%%
flowchart TD
    A["Client kết nối và gửi HELLO"] --> B["LOGIN: username + password"]
    B --> C{"Thông tin đúng?"}
    C -->|Không| D["Trả lỗi đăng nhập"]
    C -->|Có| E["Tạo phiên trong DB<br/>Hạn 24 giờ"]
    E --> F["Gắn phiên với kết nối<br/>Trả token cho client"]
    F --> G["Đã đăng nhập"]

    G --> H{"Sự kiện tiếp theo"}
    H -->|"Mất kết nối"| I["Gỡ binding trong RAM<br/>Giữ phiên trong DB"]
    I --> J["Kết nối mới + HELLO<br/>Gửi RESUME_SESSION với token"]
    J --> K{"Phiên còn hợp lệ?"}
    K -->|Có| L["Gắn phiên cũ với kết nối mới<br/>Không gia hạn"]
    L --> G
    K -->|Không| M["Cần đăng nhập lại"]

    H -->|"LOGOUT"| N["Thu hồi phiên trong DB<br/>Gỡ binding"]
    N --> M
    H -->|"Phiên hết hạn"| O["Gỡ binding<br/>Thông báo và đóng kết nối"]
    O --> M

    linkStyle default stroke:#94a3b8,stroke-width:1.5px;
    classDef default fill:#eaf2fc,stroke:#7da4d0,color:#1e293b,stroke-width:1.2px;
    classDef common fill:#f1f5f9,stroke:#b3c0ce,color:#334155,stroke-width:1px;
    classDef error fill:#fff1f2,stroke:#d9a0a7,color:#881337,stroke-width:1px;
    class A,G,H,J,O common;
    class D,M error;
```

## 1. Phân biệt tài khoản, phiên và kết nối

```mermaid
%%{init: {"theme": "base", "themeVariables": {"fontFamily": "Arial, sans-serif", "fontSize": "15px", "primaryColor": "#eaf2fc", "primaryTextColor": "#1e293b", "primaryBorderColor": "#7da4d0", "secondaryColor": "#f1f5f9", "tertiaryColor": "#f8fafc", "clusterBkg": "#f8fafc", "clusterBorder": "#cbd5e1", "titleColor": "#334155", "textColor": "#1e293b", "lineColor": "#94a3b8", "edgeLabelBackground": "#f8fafc"}, "fontFamily": "Arial, sans-serif", "htmlLabels": false, "themeCSS": ".nodeLabel, .edgeLabel, .label, text, tspan { font-family: Arial, sans-serif !important; font-size: 15px !important; letter-spacing: 0 !important; }", "flowchart": {"htmlLabels": false, "padding": 32, "nodeSpacing": 65, "rankSpacing": 60, "curve": "linear"}}}%%
flowchart TD
    U["Tài khoản trong DB<br/>user_id, username, password_hash"] -->|"LOGIN đúng mật khẩu"| S["Phiên trong DB<br/>session_id, user_id, token_hash<br/>created_at, expires_at, revoked_at"]
    S -->|"Gắn sau LOGIN hoặc RESUME_SESSION"| R["SessionRegistry trong RAM<br/>Liên kết phiên với ConnectionKey"]
    R --> C["Kết nối TCP hiện tại<br/>ConnectionKey gồm id và generation"]
    T["Client Main giữ token gốc<br/>Dùng để xin khôi phục phiên"] -->|"RESUME_SESSION"| S

    linkStyle default stroke:#94a3b8,stroke-width:1.5px;
    classDef default fill:#eaf2fc,stroke:#7da4d0,color:#1e293b,stroke-width:1.2px;
    classDef common fill:#f1f5f9,stroke:#b3c0ce,color:#334155,stroke-width:1px;
    classDef error fill:#fff1f2,stroke:#d9a0a7,color:#881337,stroke-width:1px;
    class C,T common;
```

Một tài khoản có thể có nhiều phiên độc lập. Mỗi phiên chỉ gắn với một kết nối hiện hành. Registry giữ khóa kết nối, không giữ con trỏ socket. `generation` giúp phân biệt các lần sử dụng lại cùng ID kết nối.

## 2. Đăng nhập — LOGIN

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 100, "width": 200, "height": 55, "boxMargin": 10, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false, "diagramMarginX": 30, "wrapPadding": 8}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    autonumber
    participant C as Client Main
    participant H as Router /<br/>Handler
    participant A as Auth Service
    participant D as SQLite
    participant R as SessionRegistry<br/>(RAM)

    Note over C,H: Kết nối TLS đã hoàn tất HELLO
    C->>H: LOGIN(username, password)
    H->>A: service_login(...)
    A->>A: Kiểm tra chưa đăng nhập, chuẩn hóa username
    A->>D: Đọc tài khoản và hash mật khẩu trong transaction đọc
    D-->>A: Bản ghi xác thực
    A->>A: Kết thúc transaction đọc, xác minh mật khẩu
    alt Sai tài khoản hoặc mật khẩu
        rect rgb(255, 241, 242)
            A-->>H: INVALID_CREDENTIALS
            H-->>C: Phản hồi lỗi
        end
    else Xác thực thành công
        A->>R: Dành sẵn chỗ cho binding
        A->>D: BEGIN IMMEDIATE, đọc lại user
        A->>A: Sinh token ngẫu nhiên 32 byte, mã hóa thành 64 ký tự hex
        A->>D: Lưu phiên với hash token và hạn 24 giờ
        A->>D: COMMIT
        Note over A,D: Chỉ tiếp tục khi lưu và commit thành công
        A->>R: session_bind_connection(session, connection)
        A-->>H: User và credentials của phiên
        H-->>C: user, resume_token, expires_at
        C->>C: Giữ credentials để khôi phục khi kết nối lại
    end
```

Token gốc chỉ trả trong phản hồi LOGIN; DB lưu SHA-256 của chuỗi token. Nếu tạo phiên hoặc commit lỗi thì rollback, không tạo binding. Các lỗi trạng thái, DB và cấp phát được lược khỏi sơ đồ.

## 3. Mất kết nối và khôi phục — RESUME_SESSION

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 100, "width": 200, "height": 55, "boxMargin": 10, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false, "diagramMarginX": 30, "wrapPadding": 8}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    autonumber
    participant C as Client Main
    participant N as Server Net<br/>(Quân)
    participant H as Router /<br/>Handler
    participant A as Auth Service<br/>(Việt)
    participant R as SessionRegistry<br/>(RAM)
    participant D as SQLite

    Note over C,R: Đang dùng phiên S trên kết nối A
    N->>N: Phát hiện kết nối A bị mất hoặc đóng
    N->>R: session_detach_connection(keyA)
    R->>R: Gỡ binding của kết nối A
    Note over R,D: Giữ phiên S trong DB, không thu hồi token

    C->>N: Tạo kết nối B, hoàn tất TLS và HELLO
    N-->>C: HELLO thành công
    alt Client không có token còn hạn để thử
        C->>C: Chuyển sang đăng nhập lại
    else Client có token để thử khôi phục
        C->>N: RESUME_SESSION(resume_token)
        N->>H: Chuyển request và context của kết nối B
        H->>A: service_resume_session(...)
        A->>R: Kiểm tra kết nối B chưa gắn phiên
        R-->>A: Chưa có binding
        A->>R: Dành sẵn chỗ cho binding
        A->>D: BEGIN transaction đọc
        A->>A: Kiểm tra định dạng và băm token
        A->>D: repo_lookup_valid_session_tx(token, now)
        Note over A,D: Token đúng định dạng, phiên chưa thu hồi và<br/>now nhỏ hơn expires_at
        alt Không tìm thấy phiên hợp lệ
            rect rgb(255, 241, 242)
                D-->>A: INVALID_SESSION
                A->>D: ROLLBACK
                A-->>H: INVALID_SESSION
                H-->>N: Phản hồi lỗi
                N-->>C: INVALID_SESSION
                C->>C: Yêu cầu đăng nhập lại
            end
        else Tìm thấy phiên hợp lệ và tài khoản còn tồn tại
            D-->>A: SessionRecord và thông tin user
            A->>D: COMMIT transaction đọc
            Note over A,D: Chỉ gắn phiên sau khi transaction thành công
            A->>R: session_bind_connection(phiên S, keyB)
            R->>R: Gắn phiên S với kết nối B
            R-->>A: Kết quả binding
            A-->>H: User và expires_at của phiên S
            H-->>N: Phản hồi khôi phục thành công
            N-->>C: User và expires_at
            C->>C: Tiếp tục sử dụng phiên S
        end
    end
    Note over C,D: Không tạo phiên mới, không đổi token, không gia hạn
```

RESUME_SESSION không tạo phiên mới, không đổi token và không gia hạn. Token sai định dạng trả INVALID_PAYLOAD; lỗi DB trả mã lỗi riêng. Nếu phiên vẫn gắn với một kết nối cũ còn sống, binding được chuyển sang kết nối mới; tầng net gửi SESSION_ENDED với lý do SESSION_REPLACED tới kết nối cũ và đóng nó.

## 4. Đăng xuất và phiên hết hạn

### 4.1. Client chủ động đăng xuất — LOGOUT

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 100, "width": 200, "height": 55, "boxMargin": 10, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false, "diagramMarginX": 30, "wrapPadding": 8}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    autonumber
    participant C as Client Main
    participant N as Server Net<br/>(Quân)
    participant H as Router /<br/>Handler
    participant A as Auth Service<br/>(Việt)
    participant R as SessionRegistry<br/>(RAM)
    participant D as SQLite

    Note over C,D: Phiên hiện tại đang gắn với kết nối
    C->>N: LOGOUT
    N->>H: Chuyển request và context
    H->>A: service_logout(...)
    A->>D: BEGIN IMMEDIATE
    A->>R: Tra binding của kết nối hiện tại
    R-->>A: SessionRecord
    A->>D: Xác minh phiên và tài khoản trong DB
    Note over A,D: Chỉ tiếp tục thu hồi khi xác minh thành công
    A->>D: repo_revoke_session_tx(session_id, now)
    Note over A,D: Đánh dấu thu hồi phiên hiện tại
    A->>D: COMMIT nếu các bước trước thành công
    alt Xác minh, thu hồi hoặc COMMIT thất bại
        rect rgb(255, 241, 242)
            A->>D: ROLLBACK nếu đã mở transaction
            Note over A,R: Giữ binding hiện tại khi thao tác thất bại
            A-->>H: Mã lỗi
            H-->>N: Phản hồi lỗi
            N-->>C: LOGOUT thất bại
        end
    else Thu hồi và COMMIT thành công
        A->>R: session_detach_connection(key)
        R->>R: Gỡ binding khỏi RAM
        A-->>H: Thành công
        H-->>N: Phản hồi LOGOUT
        N-->>C: LOGOUT thành công
        C->>C: Xóa credentials và trạng thái đăng nhập
        Note over C,D: Token cũ không thể khôi phục phiên đã thu hồi
    end
```

### 4.2. Server quét phiên hết hạn hoặc bị thu hồi

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 100, "width": 200, "height": 55, "boxMargin": 10, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false, "diagramMarginX": 30, "wrapPadding": 8}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    autonumber
    participant C as Client Main
    participant N as Server Net<br/>(Quân)
    participant S as Session module<br/>(Việt)
    participant R as SessionRegistry<br/>(RAM)
    participant D as SQLite

    N->>S: session_sweep_expired(services, now)
    S->>D: BEGIN transaction đọc
    S->>R: Duyệt các binding hiện tại
    R-->>S: Phiên và ConnectionKey tương ứng
    loop Với từng binding trong lượt quét
        S->>D: repo_check_bound_session_tx(...)
        D-->>S: Kết quả kiểm tra phiên
        opt Phiên đã hết hạn hoặc bị thu hồi
            S->>S: Chuẩn bị SESSION_ENDED theo ConnectionKey
            Note over S,R: Chưa gỡ binding khi chưa kết thúc transaction
        end
    end
    S->>D: COMMIT nếu lượt kiểm tra thành công
    alt Lỗi DB, cấp phát hoặc COMMIT
        rect rgb(255, 241, 242)
            S->>D: ROLLBACK nếu đã mở transaction
            S->>S: Hủy các sự kiện tạm
            Note over S,R: Giữ nguyên registry, không gỡ binding một phần
            S-->>N: Trả lỗi để tầng mạng ghi log
        end
    else Lượt quét và COMMIT thành công
        loop Với mỗi phiên mất hiệu lực đã phát hiện
            S->>R: session_detach_connection(key)
            R->>R: Gỡ binding mất hiệu lực
        end
        S-->>N: EventBatch chứa các SESSION_ENDED
        loop Với mỗi kết nối nhận SESSION_ENDED
            N-->>C: SESSION_ENDED với lý do EXPIRED hoặc REVOKED
            N->>N: Đóng kết nối sau khi gửi thông báo
            C->>C: Xử lý kết thúc phiên và yêu cầu đăng nhập lại
        end
    end
```

LOGOUT thu hồi phiên hiện tại, không thu hồi các phiên độc lập khác của cùng tài khoản. Hạn phiên là `created_at + 86400` giây; khi `now >= expires_at` thì phiên không còn hợp lệ.

## 5. Thứ tự đọc code

| Nội dung | Điểm bắt đầu |
| --- | --- |
| Nhận LOGIN và dựng phản hồi | `server/src/auth/auth_handler.c`: `handle_login()` |
| Điều phối đăng nhập, khôi phục, đăng xuất | `server/src/auth/auth_service.c`: `service_login()`, `service_resume_session()`, `service_logout()` |
| Tạo token, lưu/tra/thu hồi phiên, quản lý binding | `server/src/auth/session.c` |
| Phát hiện và gỡ kết nối | `server/src/net/connection.c` |
| Client giữ credentials và gọi khôi phục | `client/src/main/auth/auth-controller.ts` |

Điểm cần nhớ: **mất kết nối chỉ gỡ binding; đăng xuất thu hồi phiên; khôi phục gắn lại phiên còn hiệu lực với kết nối mới.**
