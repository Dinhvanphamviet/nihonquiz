# Cơ chế vào/ra socket trên server

**Người phụ trách:** Nguyễn Minh Quân — MSSV 20235815.

Mục 2 trong phân công; T04. Quân quản lý listener, select, TLS, connection, hàng đợi và router. Codec length-prefix của Việt được tích hợp qua callback; xem thêm stream-processing.md.

## 1. Listener và vòng I/O không chặn

```mermaid
%%{init: {"theme": "base", "flowchart": {"nodeSpacing": 24, "rankSpacing": 28, "curve": "linear"}, "themeVariables": {"fontFamily": "Segoe UI, Arial, sans-serif", "fontSize": "16px", "primaryTextColor": "#1e293b", "textColor": "#1e293b", "titleColor": "#334155", "clusterBkg": "#f8fafc", "clusterBorder": "#cbd5e1", "lineColor": "#94a3b8", "edgeLabelBackground": "#f8fafc"}}}%%
flowchart TD
    subgraph DIAGRAM_BG[" "]
        direction TD
        LISTEN["net_server_listen()"] --> FD["socket(), O_NONBLOCK, FD_CLOEXEC"]
        FD --> BIND["SO_REUSEADDR, bind(), listen()"]
        BIND --> LOOP["net_server_run_once()"]
        LOOP --> DEADLINE["connection_check_timeouts(); tính thời gian chờ"]
        DEADLINE --> SETS["Dựng read/write fd_set theo TLS WANT_READ/WANT_WRITE"]
        SETS --> SELECT["select(): chờ I/O, hạn kết nối hoặc tick"]
        SELECT --> FLUSH["Ưu tiên hàng gửi đã sẵn sàng"]
        FLUSH --> CLIENTS["Duyệt client luân phiên, giới hạn thời gian I/O"]
        CLIENTS --> HANDSHAKE{"TLS đã bắt tay?"}
        HANDSHAKE -->|Chưa| TLS["tls_handshake_step(): SSL_accept()"]
        TLS --> WANT{"Kết quả TLS"}
        WANT -->|WANT_READ hoặc WANT_WRITE| NEXT["Giữ trạng thái, chờ vòng sau"]
        WANT -->|IO_OK| SECURE["secure=true, cập nhật mốc hoạt động"]
        WANT -->|EOF hoặc lỗi| CLOSE["connection_close()"]
        HANDSHAKE -->|Rồi| IO["connection_on_readable()/connection_on_writable()"]
        IO --> NEXT
        SECURE --> NEXT
        CLOSE --> NEXT
        NEXT --> PENDING["connection_dispatch_pending(): xử lý request chờ có giới hạn"]
        PENDING --> TIMER["net_run_timers(): phiên, upload, hạn bài"]
        TIMER --> READY{"Listener đọc được?"}
        READY -->|Có| ACCEPT["net_accept_clients(): accept()"]
        ACCEPT --> SLOT{"Còn slot và fd hợp lệ?"}
        SLOT -->|Có| NEW["Tạo SSL, FrameDecoder, ConnectionKey; thêm vào bảng client"]
        SLOT -->|Không| REJECT["close(fd) kết nối vừa đến"]
        NEW --> LOOP
        REJECT --> LOOP
        READY -->|Không| LOOP
        SELECT -.->|EINTR| LOOP
        SELECT -.->|Lỗi khác| ERR["Trả lỗi cho vòng đời app"]
    end
    style DIAGRAM_BG fill:#f8fafc,stroke:#cbd5e1,stroke-width:1px;
    classDef normal fill:#eaf2fc,stroke:#7da4d0,color:#1e293b;
    classDef error fill:#fff1f2,stroke:#d9a0a7,color:#881337;
    class LISTEN,FD,BIND,LOOP,DEADLINE,SETS,SELECT,FLUSH,CLIENTS,TLS,SECURE,IO,PENDING,TIMER,ACCEPT,NEW,NEXT normal;
    class CLOSE,REJECT,ERR error;
    classDef decision fill:#dbeafe,stroke:#7da4d0,color:#1e293b;
    class HANDSHAKE,WANT,READY,SLOT decision;
```

## 2. Một request từ byte TLS tới response và event

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client Main
    participant T as TCP và TLS
    participant N as Connection server
    participant P as Codec / Router
    participant S as Handler / Service
    participant E as Event bus

    rect rgb(248, 250, 252)
        C->>T: Kết nối TCP, bắt tay TLS
        T->>N: accept() và SSL_accept()
        Note over T,N: Một connection giữ SSL, decoder, hàng gửi và ConnectionKey riêng
        C->>T: Frame JSON có request_id
        T->>N: tls_read(): SSL_read()
        N->>P: frame_decoder_feed(enqueue_or_respond)
        alt Frame chưa đủ
            P-->>N: Giữ byte dở, chờ lần đọc sau
        else Có frame hoàn chỉnh
            P->>N: Callback: HELLO/PING xử lý trực tiếp, lệnh khác xếp chờ
            N->>P: respond(): protocol_parse_request(), kiểm session
            P->>S: router_dispatch() chọn handler
            S-->>N: Mã kết quả, response và events đã commit
            N->>N: logger_request_result()
            N->>N: Encode response, frame_encode(), connection_queue_frame()
            N->>E: event_bus_publish() sau khi xếp response
            E->>N: Xếp event cho các connection đủ quyền
            loop Còn frame gửi và socket sẵn sàng
                N->>T: tls_write(): SSL_write()
                alt Chỉ gửi được một phần
                    N->>N: Tăng offset, giữ phần chưa gửi
                else TLS yêu cầu chờ
                    N->>N: Giữ buffer và trạng thái WANT_READ/WANT_WRITE
                end
            end
            T-->>C: Response/event length-prefix qua TLS
        end
        Note over N,E: Xếp hàng gửi khác với xác nhận client đã nhận, lỗi gửi không đảo ngược DB đã commit
    end
```

## 3. EOF, lỗi và ngắt kết nối

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client
    participant N as Connection server
    participant S as Session registry
    participant R as Bộ nhớ và socket

    rect rgb(248, 250, 252)
        C-->>N: EOF, đóng transport hoặc ngừng trao đổi
        N->>N: Nhận EOF/lỗi hoặc connection_check_timeouts()
        opt Cần trả lỗi trước khi đóng
            N->>N: connection_close_after_reply(): ngừng nhận thêm, chờ drain có hạn
        end
        N->>S: session_detach_connection(ConnectionKey)
        Note over S: Gỡ binding socket, không thu hồi token chỉ vì mất mạng
        N->>N: Gỡ đúng slot theo id và generation, ghi lý do ngắt
        N->>R: connection_destroy(): SSL_free(), close(fd)
        N->>R: Dọn decoder, frame gửi và request chờ
        Note over C,N: JOIN_ROOM/LEAVE_ROOM chỉ đổi membership, không gọi đóng socket
        opt Client kết nối lại
            C->>N: Kết nối mới, TLS, HELLO rồi RESUME_SESSION
            N->>N: ConnectionKey mới, không tái sử dụng binding cũ
        end
    end
```

## Thứ tự đọc code

| Thứ tự | Nội dung cần nắm | Điểm bắt đầu |
| --- | --- | --- |
| 1 | Mở listener và nhận client mới | [server/src/net/server.c](../../server/src/net/server.c): `net_server_listen`, `net_accept_clients` |
| 2 | select, công bằng I/O và timer | [server/src/net/server.c](../../server/src/net/server.c): `net_server_run_once`, `service_connection`, `net_run_timers` |
| 3 | Bắt tay và đọc/ghi TLS không chặn | [server/src/net/tls_transport.c](../../server/src/net/tls_transport.c): `tls_handshake_step`, `tls_read`, `tls_write`, `transport_status` |
| 4 | Tách frame, request chờ và dispatch | [server/src/net/connection.c](../../server/src/net/connection.c): `connection_on_readable`, `enqueue_or_respond`, `connection_dispatch_pending`, `respond` |
| 5 | Gửi thiếu, giới hạn queue và đóng kết nối | [server/src/net/connection.c](../../server/src/net/connection.c): `connection_queue_frame`, `connection_on_writable`, `connection_check_timeouts`, `connection_close`, `connection_destroy` |
| 6 | Bắt tay giao thức và heartbeat | [server/src/protocol/system_handler.c](../../server/src/protocol/system_handler.c): `handle_hello`, `handle_ping` |
| 7 | Chọn handler và lọc người nhận event | [server/src/router.c](../../server/src/router.c): `router_rejection`, `router_dispatch` |
| 8 | Phân phối event qua cùng hàng gửi | [server/src/net/event_bus.c](../../server/src/net/event_bus.c): `event_bus_publish` |

## Điểm cần nhớ

- Server một luồng, tối đa 50 client (NQ_MAX_CLIENTS); không tạo thread cho mỗi client.
- recv/send ở mức logic được thực hiện qua SSL_read/SSL_write; một lần đọc không tương ứng một request.
- Client đọc chậm bị giới hạn hàng gửi/thời hạn; không giữ tài nguyên vô hạn.
- Mất socket khác rời phòng hoặc logout. Membership và phiên còn hạn vẫn có thể tồn tại.
- Wireshark quan sát TCP/TLS; tên action và connection_id đối chiếu ở log.

[Danh mục sơ đồ](README.md) · [Phân công](../PhanCongNhiemVu.md) · [Protocol](../protocol.md)
