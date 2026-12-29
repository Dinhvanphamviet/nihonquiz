# Luồng server: Tham gia chế độ luyện tập

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client Main
    participant N as Tầng mạng client
    participant H as Server: Router / Handler
    participant S as Service luyện tập
    participant X as Lõi exam / Helper chung
    participant R as Repository
    participant D as SQLite

    C->>C: sendTimedExamRequest("START_PRACTICE", { config })
    C->>C: sendExamRequest() → RoomExamRequests.send()
    C->>C: Kiểm tra phiên, kết nối, payload và khóa ghi
    Note over C,N: Không đạt điều kiện: trả lỗi trước khi gửi
    C->>N: sendRequest("START_PRACTICE", { config })
    N->>N: Tạo request_id và đóng khung JSON
    N->>H: Gửi START_PRACTICE qua TLS
    H->>H: router_dispatch() → handle_start_practice()
    H->>H: Kiểm tra request, action và payload
    H->>X: exam_config_parse(config JSON)
    X-->>H: ExamConfig hoặc mã lỗi

    alt Request và cấu hình hợp lệ
        H->>S: service_start_practice(config, now)
        S->>S: Kiểm tra tham số, events và thời gian
        alt Tham số service hợp lệ
            S->>D: database_begin_immediate(): BEGIN IMMEDIATE
            D-->>S: Kết quả mở transaction
            alt Mở transaction thành công
                S->>S: require_authenticated_tx(): xác thực và lấy user.id
                Note over S,D: Danh tính lấy từ session, không lấy user_id từ payload
                opt Xác thực thành công
                    S->>X: service_exam_config_validate_tx(input)
                    X->>D: Kiểm tra dữ liệu cấu hình trong catalog
                    D-->>X: Dữ liệu hoặc lỗi
                    X-->>S: Cấu hình chuẩn hóa hoặc lỗi
                end
                opt Các bước trước thành công
                    S->>X: service_exam_plan_build_tx(config)
                    X->>D: Đọc ứng viên để ghép đề
                    D-->>X: Dữ liệu câu hỏi hoặc lỗi
                    X-->>S: ExamPlan trong bộ nhớ hoặc lỗi
                end
                opt Các bước trước thành công
                    S->>R: repo_start_practice_insert_exam_tx(user.id, config, now)
                    R->>X: repo_insert_exam_draft_tx(MODE_PRACTICE, mã phòng rỗng, now)
                    X->>D: INSERT exams với room_code = NULL, created_at = now
                    Note over X,D: Trigger tự tạo đúng một attempt cho chủ bài
                    X->>D: Lưu quota theo dạng nếu có
                    D-->>X: Kết quả ghi dữ liệu
                    X-->>R: ID bài vừa tạo hoặc lỗi
                    R-->>S: ID bài hoặc lỗi
                end
                opt Các bước trước thành công
                    S->>R: repo_exam_plan_store_tx(id, plan)
                    R->>D: Lưu các phần thi và snapshot câu hỏi
                    D-->>R: Kết quả ghi dữ liệu
                    R-->>S: Mã kết quả
                end
                opt Các bước trước thành công
                    S->>X: service_exam_start_tx(id, now)
                    X->>D: Kiểm tra snapshot và ghi thời điểm bắt đầu
                    D-->>X: Kết quả cập nhật
                    X-->>S: Mã kết quả
                    Note over S,X: Practice bắt đầu ngay, không có phòng chờ và không phát event cho phòng
                end
                opt Các bước trước thành công
                    S->>X: service_exam_get_state_tx(user.id, id, now)
                    X->>D: Đọc bài, các phần thi và lượt làm
                    D-->>X: Dữ liệu trạng thái hoặc lỗi
                    X-->>S: ExamState hoặc lỗi
                end
                opt Các bước trước thành công
                    S->>X: exam_started_response_fits(state, "START_PRACTICE")
                    X->>X: exam_response_fits(): mã hóa thử và kiểm tra kích thước
                    X-->>S: Mã kết quả, không gửi mạng
                end
                S->>S: Dọn user, config và plan tạm
                S->>X: service_exam_finish(code, pending, events)
                opt Tất cả các bước thành công
                    X->>D: COMMIT
                    D-->>X: Kết quả commit
                end
                alt Nghiệp vụ và COMMIT thành công
                    X-->>S: APP_OK và bàn giao sự kiện đã commit
                    S-->>H: ExamState qua out và APP_OK
                    H->>H: exam_state_json() và exam_respond(): dựng payload chứa exam
                else Lỗi xử lý hoặc COMMIT thất bại
                    X->>D: ROLLBACK
                    X->>X: Hủy sự kiện tạm
                    X-->>S: Mã lỗi
                    S->>S: Giải phóng ExamState tạm
                    S-->>H: Mã lỗi
                end
            else Không mở được transaction
                S-->>H: Mã lỗi DB, không rollback transaction của bên gọi
            end
        else Tham số service không hợp lệ
            S-->>H: INVALID_PAYLOAD
        end
    else Request hoặc cấu hình không hợp lệ
        H->>H: Giữ mã lỗi, không gọi service
    end
    H->>H: Giải phóng config và state tạm
    Note over H,N: Thành công dùng response đã dựng, có lỗi thì tầng gọi dựng phản hồi lỗi
    H-->>N: Tầng mạng server gửi response qua TLS
    N->>N: Kiểm tra và ghép response với request_id
    N-->>C: Kết quả hoặc lỗi
    C->>C: Kiểm tra tài khoản và kết nối còn thuộc thao tác hiện tại
    opt Thành công và còn mốc giờ kết nối
        C->>C: Bổ sung server_time vào kết quả
    end
    C->>C: Trả IpcResult về giao diện qua IPC
    Note over C,N: Mất xác nhận sau khi gửi: có thể OUTCOME_UNKNOWN, không tự gửi lại START_PRACTICE
```

## Thứ tự đọc code

| Nội dung | Điểm bắt đầu |
| --- | --- |
| Nhận START_PRACTICE, kiểm tra payload và dựng phản hồi | [server/src/practice/practice_handler.c](../../server/src/practice/practice_handler.c): `handle_start_practice()` |
| Điều phối toàn bộ luồng luyện tập trong transaction | [server/src/practice/practice_service.c](../../server/src/practice/practice_service.c): `service_start_practice()` |
| Kiểm tra cấu hình, ghép đề và lưu snapshot câu hỏi | [server/src/questions/exam_plan.c](../../server/src/questions/exam_plan.c): `service_exam_config_validate_tx()`, `service_exam_plan_build_tx()`, `repo_exam_plan_store_tx()` |
| Tạo bài luyện tập với MODE_PRACTICE | [server/src/practice/practice_repository.c](../../server/src/practice/practice_repository.c): `repo_start_practice_insert_exam_tx()` |
| Phân tích cấu hình, tạo bài nháp và kiểm tra kích thước phản hồi | [server/src/exam/exam_creation.c](../../server/src/exam/exam_creation.c): `exam_config_parse()`, `repo_insert_exam_draft_tx()`, `exam_started_response_fits()` |
| Bắt đầu bài theo thời gian server | [server/src/exam/exam_timer.c](../../server/src/exam/exam_timer.c): `service_exam_start_tx()` |
| Đọc trạng thái bài, commit hoặc rollback và bàn giao sự kiện | [server/src/exam/exam_service.c](../../server/src/exam/exam_service.c): `service_exam_get_state_tx()`, `service_exam_finish()` |
| Client gửi cấu hình và nhận kết quả bắt đầu luyện tập | [client/src/main/exam/exam-controller.ts](../../client/src/main/exam/exam-controller.ts): `sendTimedExamRequest()` → `sendExamRequest()` |

Điểm cần nhớ: **bài luyện tập được tạo và bắt đầu trong cùng một transaction; chỉ bàn giao trạng thái và sự kiện khi commit thành công. Nếu có lỗi, rollback và dọn dữ liệu tạm.**
