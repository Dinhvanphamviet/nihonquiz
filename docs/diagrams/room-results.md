# Xem kết quả thi của phòng — GET_ROOM_RESULTS

**Người phụ trách:** Nguyễn Minh Quân — MSSV 20235815.

Mục 13; T12 của Quân. API chỉ cho thành viên xem danh sách kết quả khi phòng đã kết thúc; phần UI, lịch sử cá nhân và biểu đồ do Việt phụ trách.

## 1. Quyền, trạng thái và phân trang kết quả

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client Main
    participant H as Room handler
    participant S as Room service
    participant X as Lõi thời gian exam
    participant R as Room repository
    participant D as SQLite

    rect rgb(248, 250, 252)
        C->>H: GET_ROOM_RESULTS(exam_id, limit, offset)
        H->>S: service_room_get_results(input, now)
        S->>D: begin(): BEGIN IMMEDIATE và xác thực
        S->>D: require_room_member_tx()
        alt Là thành viên phòng
            S->>X: service_exam_finalize_due_tx(): chốt nếu đã quá hạn
            S->>R: repo_room_results_page_tx()
            R->>D: repo_room_summary_load_tx()
            alt Phòng chưa finished
                R-->>S: RESULTS_NOT_READY
            else Phòng finished và có question_count
                R->>D: SELECT room_results WHERE exam_id, ORDER BY user_id
                R->>D: LIMIT limit+1 OFFSET offset
                D-->>R: user, display_name và kết quả từng lượt
                R-->>S: Tối đa limit items, has_more, question_count
            end
            alt Truy vấn và COMMIT thành công
                S->>D: service_exam_finish(): COMMIT
                S-->>H: RoomResultPage + events sau commit nếu có
                H-->>C: exam_id, question_count, items, limit, offset, has_more
            else Lỗi trạng thái, đọc dữ liệu hoặc commit
                S->>D: ROLLBACK, giải phóng trang và event tạm
                H-->>C: Response lỗi
            end
        else Không đủ quyền hoặc không có phòng
            S->>D: ROLLBACK
            H-->>C: FORBIDDEN / ROOM_NOT_FOUND
        end
        Note over C,D: Thành viên đã nộp sớm có Result cá nhân trước, nhưng vẫn phải chờ phòng đóng để xem kết quả phòng
    end
```

## 2. Theo trang tới hết kết quả

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client kết quả của Việt
    participant S as GET_ROOM_RESULTS

    rect rgb(248, 250, 252)
        C->>S: exam_id, limit, offset=0
        S-->>C: Trang đầu và has_more
        loop has_more=true
            C->>S: Cùng exam_id, offset tiếp theo
            S-->>C: Trang kết quả kế tiếp
        end
        Note over C,S: Có thể gửi lại sau đóng/mở Electron, dữ liệu đọc từ DB, không phụ thuộc socket cũ
        Note over C,S: API sắp user_id tăng dần, không tự xếp hạng theo điểm
    end
```

## Thứ tự đọc code

| Thứ tự | Nội dung cần nắm | Điểm bắt đầu |
| --- | --- | --- |
| 1 | Handler parse exam/page và đóng gói items | [server/src/rooms/room_handler.c](../../server/src/rooms/room_handler.c): `handle_get_room_results` |
| 2 | Kiểm phiên, membership và hạn | [server/src/rooms/room_service.c](../../server/src/rooms/room_service.c): `service_room_get_results`, `begin` |
| 3 | Kiểm finished, query có thứ tự và limit+1 | [server/src/rooms/room_repository.c](../../server/src/rooms/room_repository.c): `repo_room_results_page_tx`, `read_page`, `result_row` |
| 4 | View kết quả gắn tên người dùng | [server/sql/schema.sql](../../server/sql/schema.sql): `room_results`, `attempt_history` |
| 5 | Chốt các lượt chưa nộp trước khi trả kết quả quá hạn | [server/src/exam/exam_timer.c](../../server/src/exam/exam_timer.c): `service_exam_finalize_due_tx`, `service_exam_close_with_events_tx` |
| 6 | Điểm gọi API và UI kết quả của Việt | [client/src/main/exam/exam-controller.ts](../../client/src/main/exam/exam-controller.ts): `ExamController` |

## Điểm cần nhớ

- Role admin không tự thay thế membership; người ngoài phòng bị từ chối.
- Phân trang dùng limit/offset và has_more, khác cursor của trang câu hỏi/đáp án.
- Mỗi item có Result cá nhân và display_name; không trả đáp án đúng hay transcript trong danh sách kết quả.
- Tất cả user đã nộp sớm vẫn chưa đủ điều kiện xem kết quả phòng nếu room còn running.
- Luồng lịch sử/biểu đồ riêng của Việt: [history-statistics.md](history-statistics.md).

[Danh mục sơ đồ](README.md) · [Phân công](../PhanCongNhiemVu.md) · [Protocol](../protocol.md)
