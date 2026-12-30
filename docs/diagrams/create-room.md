# Tạo phòng thi — CREATE_ROOM

**Người phụ trách:** Nguyễn Minh Quân — MSSV 20235815.

Mục 7; T09.1 và T12. Quân xử lý cấu hình, kiểm kho và tạo phòng chờ; UI/Main của Việt gọi API này. CREATE_ROOM chỉ thử ghép trong RAM, bộ đề thật được chốt khi START_ROOM.

## 1. Luồng tạo phòng và kiểm kho

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client Main
    participant H as Router / Handler
    participant S as Room service
    participant X as Bộ ghép dùng chung
    participant R as Repository
    participant D as SQLite
    participant E as Tầng mạng / Event bus

    rect rgb(248, 250, 252)
        C->>C: RoomExamRequests.send(): kiểm phiên, payload và khóa ghi
        C->>H: CREATE_ROOM(config) qua TLS, kèm request_id
        H->>H: handle_create_room(): exam_config_parse()
        H->>S: service_room_create(config, now)
        S->>D: BEGIN IMMEDIATE
        S->>S: require_authenticated_tx(): lấy user.id từ phiên
        S->>X: service_exam_config_validate_tx()
        X->>D: Kiểm chủ đề, cấp/dạng và thời lượng
        X-->>S: ExamConfig chuẩn hóa
        S->>X: service_exam_plan_build_tx(): thử chọn đủ câu
        X-->>S: ExamPlan hoặc lỗi kho/frame
        alt Cấu hình, phiên và kho hợp lệ
            S->>S: insert_room(): room_code_generate(), thử mã tối đa 16 lần
            S->>R: repo_room_insert_tx(owner_id, room_code, config)
            R->>D: repo_insert_exam_draft_tx(): exams và quota
            Note over R,D: Trigger tạo attempt của chủ phòng, started_at vẫn NULL
            S->>R: room_details_tx(): đọc summary và config
            R->>D: Đọc room_list và bản ghi exam
            S->>S: room_created_response_fits(), room_changed() gom event tạm
            S->>S: Giải phóng plan kiểm kho và config tạm
            S->>D: service_exam_finish(): COMMIT
            alt Commit thành công
                S-->>H: RoomDetails qua out, APP_OK và events
                H-->>E: Response room + config
                E-->>C: Xếp response theo request_id
                E-->>C: ROOM_UPDATED / ROOM_LIST_UPDATED đúng audience
            else Commit thất bại
                S->>D: ROLLBACK
                S->>S: Dọn RoomDetails và event tạm
                S-->>H: Mã lỗi, không có phòng thành công
                H-->>C: Response lỗi
            end
        else Phiên, cấu hình, kho, tạo mã hoặc dựng response lỗi
            S->>D: ROLLBACK nếu đã mở transaction
            S->>S: Dọn plan, config, result và event tạm
            S-->>H: INVALID_PAYLOAD / INSUFFICIENT_QUESTIONS / lỗi tương ứng
            H-->>C: Response lỗi
        end
        Note over C,E: Mất xác nhận sau khi gửi: kiểm tra lại trạng thái trước khi tạo lại, tránh tạo hai phòng
    end
```

## Thứ tự đọc code

| Thứ tự | Nội dung cần nắm | Điểm bắt đầu |
| --- | --- | --- |
| 1 | Client kiểm phiên và khóa ghi chung | [client/src/main/rooms/room-exam-requests.ts](../../client/src/main/rooms/room-exam-requests.ts): `RoomExamRequests` |
| 2 | Đọc config và dựng response | [server/src/rooms/room_handler.c](../../server/src/rooms/room_handler.c): `handle_create_room`, `room_created_response_fits` |
| 3 | Transaction, kiểm kho, mã phòng và event | [server/src/rooms/room_service.c](../../server/src/rooms/room_service.c): `service_room_create`, `begin`, `insert_room`, `room_code_generate`, `room_details_tx`, `room_changed` |
| 4 | Validate và thử ghép, không lưu plan ở CREATE_ROOM | [server/src/questions/exam_plan.c](../../server/src/questions/exam_plan.c): `service_exam_config_validate_tx`, `service_exam_plan_build_tx` |
| 5 | INSERT phòng qua helper tạo exam nháp | [server/src/rooms/room_repository.c](../../server/src/rooms/room_repository.c): `repo_room_insert_tx`, `repo_room_summary_load_tx` |
| 6 | Ghi exam và quota | [server/src/exam/exam_creation.c](../../server/src/exam/exam_creation.c): `repo_insert_exam_draft_tx` |
| 7 | Trigger tạo lượt của chủ phòng | [server/sql/schema.sql](../../server/sql/schema.sql): `attempts`, `owner_id` |
| 8 | Commit/rollback và chuyển quyền sở hữu events | [server/src/exam/exam_service.c](../../server/src/exam/exam_service.c): `service_exam_finish` |

## Điểm cần nhớ

- Chủ phòng lấy từ session; client không tự chỉ định owner_id.
- Mã phòng có 6 ký tự, tránh ký tự dễ nhầm; UNIQUE trong DB bảo vệ khi mã bị trùng.
- Kho có thể thay đổi sau CREATE_ROOM, vì vậy START_ROOM phải ghép và kiểm kho lần nữa.
- main hiện chỉ tạo đề custom theo độ khó hoặc dạng câu; không mô tả mô phỏng JLPT hay hẹn giờ chưa merge.
- Chi tiết bộ ghép: [exam-selection.md](exam-selection.md).

[Danh mục sơ đồ](README.md) · [Phân công](../PhanCongNhiemVu.md) · [Protocol](../protocol.md)
