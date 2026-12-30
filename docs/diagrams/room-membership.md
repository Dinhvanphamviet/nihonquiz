# Tham gia, xem phòng chờ và rời phòng

**Người phụ trách:** Nguyễn Minh Quân — MSSV 20235815.

Mục 9; T12 của Quân. Gồm JOIN_ROOM, GET_ROOM, LIST_ROOM_MEMBERS và LEAVE_ROOM. Một user có một attempt trong phòng; membership bền trong DB và độc lập với socket.

## 1. Tham gia phòng bằng mã — JOIN_ROOM

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client Main
    participant H as Room handler
    participant S as Room service
    participant R as Repository
    participant D as SQLite
    participant E as Event bus

    rect rgb(248, 250, 252)
        C->>H: JOIN_ROOM(room_code)
        H->>S: service_room_join(code, now)
        S->>D: begin(): BEGIN IMMEDIATE, xác thực phiên
        S->>S: lookup_room(): kiểm chuỗi và trim khoảng trắng
        S->>R: repo_room_find_by_code_tx()
        R->>D: SELECT phòng theo mã, so khớp NOCASE
        S->>R: repo_room_summary_load_tx()
        alt Phòng tồn tại và đang waiting
            S->>R: repo_room_member_insert_tx(exam_id, user.id)
            R->>D: INSERT attempts ON CONFLICT DO NOTHING nếu phòng còn chờ
            alt Có thêm thành viên thật
                S->>S: Tăng member_count trong result, room_changed()
            else User đã ở trong phòng
                Note over S,D: Không thêm trùng, không phát event thay đổi giả
            end
            S->>D: service_exam_finish(): COMMIT
            S-->>H: RoomSummary và events đã commit
            H-->>C: room
            H->>E: Tầng mạng phát ROOM_UPDATED / ROOM_LIST_UPDATED nếu có
        else Sai mã hoặc phòng đã bắt đầu/kết thúc
            S->>D: ROLLBACK transaction đã mở
            H-->>C: ROOM_NOT_FOUND / ROOM_NOT_WAITING hoặc lỗi tương ứng
        end
        Note over S,D: Mọi bước chỉ tiếp tục khi bước trước APP_OK, commit lỗi cũng rollback và dọn events
    end
```

## 2. Đọc phòng và trang thành viên

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client Main
    participant H as Room handler
    participant S as Room service
    participant X as Lõi exam
    participant R as Repository / SQLite

    rect rgb(248, 250, 252)
        C->>H: GET_ROOM(exam_id) hoặc LIST_ROOM_MEMBERS(exam_id, page)
        H->>S: service_room_get() / service_room_list_members()
        S->>R: BEGIN IMMEDIATE, require_authenticated_tx()
        S->>R: require_room_member_tx(): kiểm attempt của user
        alt Đủ quyền
            S->>X: service_exam_finalize_due_tx(): chốt nếu vừa hết giờ
            alt GET_ROOM
                S->>R: room_details_tx(): summary và config
            else LIST_ROOM_MEMBERS
                S->>R: repo_room_members_page_tx(): owner trước, user_id tăng dần
            end
            S->>R: COMMIT, lỗi thì ROLLBACK
            S-->>H: Chi tiết phòng hoặc trang thành viên
            H-->>C: Response theo action và events sau commit nếu có
        else Không là thành viên hoặc phòng không tồn tại
            S->>R: ROLLBACK
            H-->>C: FORBIDDEN / ROOM_NOT_FOUND
        end
    end
```

## 3. Rời phòng chờ — LEAVE_ROOM

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Thành viên
    participant H as Room handler
    participant S as Room service
    participant D as SQLite
    participant E as Event bus

    rect rgb(248, 250, 252)
        C->>H: LEAVE_ROOM(exam_id)
        H->>S: service_room_leave()
        S->>D: begin(), require_room_member_tx(), đọc summary
        alt Là thành viên khác owner và phòng waiting
            S->>D: repo_room_member_delete_tx(): DELETE attempt còn được rời
            S->>S: room_changed(extra_user_id=user vừa rời)
            S->>D: service_exam_finish(): COMMIT
            H-->>C: Xác nhận exam_id
            H->>E: ROOM_UPDATED / ROOM_LIST_UPDATED
            E-->>C: Người vừa rời vẫn có thể nhận ROOM_UPDATED qua extra_user_id
        else Là owner hoặc phòng không waiting
            S->>D: ROLLBACK
            H-->>C: FORBIDDEN / ROOM_NOT_WAITING
        end
        Note over C,E: LEAVE_ROOM không logout, không đóng TCP/TLS, client vẫn dùng socket hiện có
    end
```

## Thứ tự đọc code

| Thứ tự | Nội dung cần nắm | Điểm bắt đầu |
| --- | --- | --- |
| 1 | Nhận bốn action và đóng gói kết quả | [server/src/rooms/room_handler.c](../../server/src/rooms/room_handler.c): `handle_join_room`, `handle_get_room`, `handle_list_room_members`, `handle_leave_room` |
| 2 | Chuẩn hóa mã, membership và transaction | [server/src/rooms/room_service.c](../../server/src/rooms/room_service.c): `lookup_room`, `service_room_join`, `service_room_get`, `service_room_list_members`, `service_room_leave`, `room_changed` |
| 3 | INSERT chống trùng, DELETE có điều kiện và phân trang | [server/src/rooms/room_repository.c](../../server/src/rooms/room_repository.c): `repo_room_find_by_code_tx`, `repo_room_member_insert_tx`, `repo_room_member_delete_tx`, `repo_room_members_page_tx` |
| 4 | Hàm kiểm quyền của Việt được Quân gọi lại | [server/src/auth/permissions.c](../../server/src/auth/permissions.c): `require_authenticated_tx`, `require_room_member_tx` |
| 5 | Audience thành viên và người vừa rời | [server/src/net/event_bus.c](../../server/src/net/event_bus.c): `room_recipient`, `event_bus_publish` |
| 6 | Phân biệt đóng socket với rời phòng | [server/src/net/connection.c](../../server/src/net/connection.c): `connection_close` |

## Điểm cần nhớ

- Owner được thêm vào attempts khi tạo phòng; owner không được LEAVE_ROOM.
- JOIN_ROOM lặp khi đã là thành viên và phòng còn waiting trả lại phòng, không tăng số người.
- Sau khi bắt đầu, cả tham gia mới lẫn rời phòng đều bị chặn.
- Mất mạng không tự xóa attempt; client có thể khôi phục phiên rồi GET_ROOM/GET_EXAM để tiếp tục.

[Danh mục sơ đồ](README.md) · [Phân công](../PhanCongNhiemVu.md) · [Protocol](../protocol.md)
