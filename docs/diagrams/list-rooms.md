# Xem danh sách phòng thi — LIST_ROOMS

**Người phụ trách:** Nguyễn Minh Quân — MSSV 20235815.

Mục 8; T12 server của Quân, T13 UI của Việt. API trả trang phòng và trạng thái sau khi xử lý các phòng đã hết hạn, không chỉ đọc trạng thái cache trên client.

## 1. Đọc danh sách và xử lý hạn trước khi trả

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client Main
    participant H as Router / Handler
    participant S as Room service
    participant X as Lõi thời gian exam
    participant R as Room repository
    participant D as SQLite
    participant E as Event bus

    rect rgb(248, 250, 252)
        C->>H: LIST_ROOMS(status?, limit?, offset?) qua TLS
        H->>H: handle_list_rooms(): kiểm filter và pagination
        H->>S: service_room_list(filter, now)
        S->>D: BEGIN IMMEDIATE
        S->>S: require_authenticated_tx()
        Note over S,D: Chỉ đi bước tiếp khi bước trước APP_OK, lỗi mở transaction trả ngay
        S->>X: service_exam_finalize_overdue_tx(now, rooms_only=true)
        X->>D: Chốt các phòng running có deadline tới hạn, gom events
        S->>R: repo_room_list_tx(filter)
        R->>D: SELECT room_list, lọc status nếu có
        R->>D: ORDER BY exam_id DESC, LIMIT limit+1 OFFSET offset
        D-->>R: Các dòng summary
        R-->>S: Tối đa limit items, has_more từ dòng dư
        S->>S: exam_coalesce_room_list_events()
        alt Đọc và COMMIT thành công
            S->>D: service_exam_finish(): COMMIT
            S-->>H: RoomPage và events đã commit
            H-->>C: items, limit, offset, has_more
            H->>E: Tầng mạng phát events nếu có
            E-->>C: ROOM_LIST_UPDATED và sự kiện chốt bài đúng audience
        else Lỗi phiên, truy vấn hoặc commit
            S->>D: ROLLBACK nếu đã mở
            S->>S: Dọn trang và events tạm
            H-->>C: Response lỗi
        end
    end
```

## 2. Client cập nhật danh sách theo sự kiện

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant A as Một client thay đổi phòng
    participant S as Server service
    participant E as Event bus
    participant C as Client đang xem danh sách

    rect rgb(248, 250, 252)
        A->>S: CREATE_ROOM / JOIN_ROOM / LEAVE_ROOM / START_ROOM / CLOSE_ROOM
        S->>S: Cập nhật DB và COMMIT
        S->>E: ROOM_LIST_UPDATED
        E-->>C: Báo danh sách đã thay đổi
        C->>C: RoomsStore.scheduleRoomListRefresh(): đánh dấu stale, về offset 0
        C->>C: LiveQuery gộp lượt refresh theo thời gian
        C->>S: LIST_ROOMS với filter hiện tại
        S-->>C: Trang mới sau khi kiểm hạn
        Note over C: Event là tín hiệu tải lại, không chứa toàn bộ danh sách phòng
    end
```

## Thứ tự đọc code

| Thứ tự | Nội dung cần nắm | Điểm bắt đầu |
| --- | --- | --- |
| 1 | Decode filter, pagination và response trang | [server/src/rooms/room_handler.c](../../server/src/rooms/room_handler.c): `handle_list_rooms` |
| 2 | Xác thực, quét hạn, đọc trang và commit | [server/src/rooms/room_service.c](../../server/src/rooms/room_service.c): `service_room_list`, `begin` |
| 3 | Quét riêng phòng quá hạn, gộp event | [server/src/exam/exam_timer.c](../../server/src/exam/exam_timer.c): `service_exam_finalize_overdue_tx`, `exam_coalesce_room_list_events` |
| 4 | Query, thứ tự và dòng dư phân trang | [server/src/rooms/room_repository.c](../../server/src/rooms/room_repository.c): `repo_room_list_tx`, `read_page`, `summary_row` |
| 5 | Nguồn summary và trạng thái | [server/sql/schema.sql](../../server/sql/schema.sql): `room_list` |
| 6 | Đánh dấu stale và tải lại khi có event | [client/src/renderer/features/rooms/model/store.ts](../../client/src/renderer/features/rooms/model/store.ts): `RoomsStore`, `scheduleRoomListRefresh` |
| 7 | Gộp refresh và loại phản hồi cũ | [client/src/renderer/features/rooms/model/liveQuery.ts](../../client/src/renderer/features/rooms/model/liveQuery.ts): `LiveQuery` |

## Điểm cần nhớ

- Filter chỉ nhận waiting/running/finished; limit/offset qua kiểm tra giao thức và repository.
- LIST_ROOMS không yêu cầu người xem đã là thành viên từng phòng; GET_ROOM/GET_ROOM_RESULTS có kiểm membership riêng.
- Phòng running vừa hết hạn được chốt trước khi đọc, vì vậy danh sách phản ánh trạng thái mới trong chính request này.
- ROOM_LIST_UPDATED chỉ phát đến kết nối đã HELLO và có phiên hợp lệ.

[Danh mục sơ đồ](README.md) · [Phân công](../PhanCongNhiemVu.md) · [Protocol](../protocol.md)
