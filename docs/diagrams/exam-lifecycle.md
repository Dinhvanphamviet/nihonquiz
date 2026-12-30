# Bắt đầu, chuyển phần và kết thúc phòng thi

**Người phụ trách:** Nguyễn Minh Quân — MSSV 20235815.

Mục 10; T12 và lõi thời gian T10 của Quân. Bao gồm START_ROOM, CLOSE_ROOM, EXAM_STARTED/SECTION_CHANGED/EXAM_CLOSED và timer. main tạo đề custom một phần; bộ tính thời gian vẫn đọc các section đã lưu.

## 1. Bắt đầu phòng — START_ROOM

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Chủ phòng / Main
    participant H as Router / Handler
    participant S as Room service
    participant X as Lõi ghép và exam
    participant D as SQLite
    participant E as Event bus
    participant M as Các thành viên

    rect rgb(248, 250, 252)
        C->>H: START_ROOM(exam_id)
        H->>S: service_room_start(id, now)
        S->>D: begin(): transaction ghi và xác thực
        S->>D: require_room_owner_tx(), repo_exam_find_tx()
        alt Đúng owner và phòng waiting
            S->>X: service_exam_plan_build_tx(config): ghép bằng kho hiện hành
            X-->>S: Plan hoặc lỗi kho/frame
            opt Plan hợp lệ
                S->>X: repo_exam_plan_store_tx(): đề gốc và section
                S->>X: service_exam_room_versions_store_tx(): biến thể thành viên
                S->>X: service_exam_start_tx(id, now)
                X->>D: Kiểm snapshot, UPDATE exams.started_at=now
                X-->>S: Gom EXAM_STARTED và ROOM_LIST_UPDATED
                S->>X: service_exam_get_state_tx(owner), room_started_response_fits()
            end
            alt Mọi bước và COMMIT thành công
                S->>D: service_exam_finish(): COMMIT
                H-->>C: exam metadata + attempt của owner
                H->>E: Tầng mạng bàn giao events đã commit
                E-->>M: EXAM_STARTED(exam_id, started_at, deadline_at)
                M->>H: GET_EXAM rồi GET_EXAM_SECTION
            else Ghép, lưu, dựng phản hồi hoặc commit lỗi
                S->>D: ROLLBACK
                S->>S: Dọn plan, state và events tạm
                H-->>C: Lỗi, phòng chưa được mở thành công
            end
        else Sai quyền hoặc không waiting
            S->>D: ROLLBACK
            H-->>C: FORBIDDEN / ROOM_NOT_WAITING
        end
        Note over E,M: EXAM_STARTED chứa metadata thời gian, không phát toàn bộ câu hỏi trong event
    end
```

## 2. Chủ phòng kết thúc — CLOSE_ROOM

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Chủ phòng
    participant S as Room service
    participant X as Lõi thời gian
    participant D as SQLite
    participant E as Event bus

    rect rgb(248, 250, 252)
        C->>S: CLOSE_ROOM qua handler
        S->>D: BEGIN IMMEDIATE, xác thực, require_room_owner_tx()
        S->>D: repo_exam_find_tx()
        alt waiting
            S->>D: ROLLBACK
            S-->>C: ROOM_NOT_STARTED
        else finished
            S->>D: COMMIT transaction, không ghi lại thời điểm đóng
            S-->>C: exam_id, closed_at cũ
        else running
            S->>X: service_exam_close_with_events_tx(now, lý do)
            Note over S,X: now tới hạn thì timeout, đóng sớm thì room_closed
            X->>D: Ghi closed_at, trigger chốt các attempt chưa nộp
            X->>D: Đọc kết quả từng attempt vừa chốt
            X-->>S: ATTEMPT_SUBMITTED từng user, EXAM_CLOSED và ROOM_LIST_UPDATED
            S->>D: service_exam_finish(): COMMIT
            alt Thành công
                S-->>C: exam_id và closed_at
                S->>E: Phát events sau commit
            else Có lỗi
                S->>D: ROLLBACK, hủy events
                S-->>C: Response lỗi
            end
        end
    end
```

## 3. Timer và khởi động lại sau hạn

```mermaid
%%{init: {"theme": "base", "flowchart": {"nodeSpacing": 24, "rankSpacing": 28, "curve": "linear"}, "themeVariables": {"fontFamily": "Segoe UI, Arial, sans-serif", "fontSize": "16px", "primaryTextColor": "#1e293b", "textColor": "#1e293b", "titleColor": "#334155", "clusterBkg": "#f8fafc", "clusterBorder": "#cbd5e1", "lineColor": "#94a3b8", "edgeLabelBackground": "#f8fafc"}}}%%
flowchart TD
    subgraph DIAGRAM_BG[" "]
        direction TD
        TICK["net_run_timers(): khoảng mỗi giây"] --> TX["service_exam_timer_tick(): BEGIN IMMEDIATE"]
        TX --> DUE["service_exam_finalize_overdue_tx(now, rooms_only=false)"]
        DUE --> FIND{"Còn bài started, chưa closed, deadline tới hạn?"}
        FIND -->|Có| CLOSE["service_exam_finalize_due_tx() và service_exam_close_with_events_tx()"]
        CLOSE --> DB["repo_exam_close_tx(); trigger chốt attempt còn mở"]
        DB --> FIND
        FIND -->|Không| SEEN{"Đã có mốc timer trước và now tiến lên?"}
        SEEN -->|Có| SECTION["sections_changed(): tìm ranh giới section vừa đi qua"]
        SECTION --> EVENTS["SECTION_CHANGED cho user còn làm; gộp ROOM_LIST_UPDATED"]
        SEEN -->|Không| EVENTS
        EVENTS --> COMMIT["service_exam_finish(): COMMIT"]
        COMMIT --> OK{"Thành công?"}
        OK -->|Có| MARK["Cập nhật exam_timer_observed và exam_timer_at"]
        MARK --> PUB["event_bus_publish() rồi dọn batch"]
        OK -->|Không| ROLLBACK["ROLLBACK, hủy events; không tăng mốc quan sát"]
        ROLLBACK --> RETRY["Ghi WARN; thử lại ở tick sau"]
        NOTE["Sau restart: DB vẫn giữ started_at/deadline_at; tick đầu quét tất cả bài quá hạn"]
        NOTE -.-> DUE
    end
    style DIAGRAM_BG fill:#f8fafc,stroke:#cbd5e1,stroke-width:1px;
    classDef normal fill:#eaf2fc,stroke:#7da4d0,color:#1e293b;
    class TICK,TX,DUE,CLOSE,DB,SECTION,EVENTS,COMMIT,MARK,PUB,NOTE normal;
    classDef error fill:#fff1f2,stroke:#d9a0a7,color:#881337;
    class ROLLBACK,RETRY error;
    classDef decision fill:#dbeafe,stroke:#7da4d0,color:#1e293b;
    class FIND,SEEN,OK decision;
```

## Thứ tự đọc code

| Thứ tự | Nội dung cần nắm | Điểm bắt đầu |
| --- | --- | --- |
| 1 | Handler bắt đầu/kết thúc | [server/src/rooms/room_handler.c](../../server/src/rooms/room_handler.c): `handle_start_room`, `handle_close_room` |
| 2 | Quyền owner, waiting/running/finished và commit | [server/src/rooms/room_service.c](../../server/src/rooms/room_service.c): `service_room_start`, `service_room_close` |
| 3 | Ghép và lưu đề cho từng người | [server/src/questions/exam_plan.c](../../server/src/questions/exam_plan.c): `service_exam_plan_build_tx`, `repo_exam_plan_store_tx`, `service_exam_room_versions_store_tx` |
| 4 | Ghi started_at và tạo event | [server/src/exam/exam_timer.c](../../server/src/exam/exam_timer.c): `service_exam_start_tx`, `draft_questions_fit` |
| 5 | Đóng/chốt và quét quá hạn, chuyển phần | [server/src/exam/exam_timer.c](../../server/src/exam/exam_timer.c): `service_exam_close_with_events_tx`, `service_exam_finalize_due_tx`, `service_exam_timer_tick`, `sections_changed` |
| 6 | Trigger chốt lượt và lý do nộp | [server/sql/schema.sql](../../server/sql/schema.sql): `submitted_at`, `submit_reason`, `closed_at` |
| 7 | Gọi timer và phát event sau commit | [server/src/net/server.c](../../server/src/net/server.c): `net_run_timers` |
| 8 | Client tiếp nhận bắt đầu và tải bài thật | [client/src/renderer/features/rooms/pages/roomLobbyPage.tsx](../../client/src/renderer/features/rooms/pages/roomLobbyPage.tsx): `RoomLobbyPage` |

## Điểm cần nhớ

- Chỉ owner bắt đầu/kết thúc; không dùng role admin thay owner_id.
- Bắt đầu chốt snapshot trong một transaction, không có trạng thái running với đề ghi dở.
- Nộp sớm của một người không đóng phòng cho tất cả; CLOSE_ROOM hoặc hết giờ mới đóng phòng.
- Khi timer chạy muộn, trigger ghi submitted_at tự động bằng min(deadline_at, closed_at), giữ giờ nộp hợp lệ.
- Restart của bài đang thi giữ deadline cũ; không cộng thêm thời gian. Hẹn giờ mở phòng chưa có trên main, không thuộc sơ đồ này.
- Nhánh review chỉ được mở sau khi phòng đóng và attempt đã nộp; xem [exam-content-media.md](exam-content-media.md).

[Danh mục sơ đồ](README.md) · [Phân công](../PhanCongNhiemVu.md) · [Protocol](../protocol.md)
