# Kiểm soát quyền truy cập

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"useMaxWidth": true, "wrap": true, "actorMargin": 160, "messageMargin": 45, "mirrorActors": false, "width": 220, "height": 65, "boxMargin": 16, "boxTextMargin": 12, "noteMargin": 20, "diagramMarginX": 45, "diagramMarginY": 25}, "themeVariables": {"fontFamily": "Arial, sans-serif", "fontSize": "15px", "actorBkg": "#eaf2fc", "actorBorder": "#7da4d0", "actorTextColor": "#1e293b", "actorLineColor": "#94a3b8", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f1f5f9", "labelBoxBorderColor": "#b3c0ce", "labelTextColor": "#334155", "loopTextColor": "#334155", "noteBkgColor": "#f1f5f9", "noteBorderColor": "#b3c0ce", "noteTextColor": "#334155", "background": "#f8fafc", "mainBkg": "#f8fafc", "textColor": "#1e293b", "lineColor": "#94a3b8", "activationBkgColor": "#eaf2fc", "activationBorderColor": "#7da4d0"}, "themeCSS": ".messageText, .messageText tspan { fill: #1e293b !important; font-family: Arial, sans-serif !important; } .loopText, .loopText tspan, .labelText { fill: #334155 !important; font-family: Arial, sans-serif !important; }"}}%%
sequenceDiagram
    participant C as Client
    participant S as Service xử lý
    participant P as Kiểm soát truy cập
    participant DB as Database

    rect rgb(248, 250, 252)
        C->>S: Gửi yêu cầu thao tác
        S->>P: Xác thực phiên của kết nối
        P->>P: Kiểm tra HELLO và liên kết phiên
        P->>DB: Kiểm tra hiệu lực phiên, đọc tài khoản và role
        DB-->>P: Kết quả xác minh và thông tin tài khoản

        alt Xác thực thất bại
            rect rgb(255, 241, 242)
                P-->>S: Trả mã lỗi xác thực hoặc lỗi xử lý
                S-->>C: Từ chối yêu cầu, trả lỗi
            end
        else Xác thực thành công
            P-->>S: Tài khoản đã xác thực
            S->>P: Kiểm tra quyền theo thao tác

            alt Yêu cầu quyền quản trị viên
                P->>P: Kiểm tra role hiện tại là admin
            else Yêu cầu quyền thành viên phòng
                P->>DB: Kiểm tra phòng tồn tại và có lượt tham gia
                DB-->>P: Kết quả kiểm tra thành viên
            else Yêu cầu quyền chủ phòng
                P->>DB: Kiểm tra phòng tồn tại và owner_id bằng user_id
                DB-->>P: Kết quả kiểm tra chủ phòng
            else Yêu cầu quyền với bài làm
                P->>DB: Kiểm tra bài thi tồn tại và có lượt làm của người gọi
                DB-->>P: Kết quả kiểm tra lượt làm bài
            end

            alt Không đủ quyền, thiếu tài nguyên hoặc có lỗi
                rect rgb(255, 241, 242)
                    P-->>S: Trả mã lỗi tương ứng
                    S-->>C: Từ chối yêu cầu, trả lỗi
                end
            else Kiểm tra quyền thành công
                P-->>S: Cho phép tiếp tục
                S->>S: Kiểm tra trạng thái và xử lý nghiệp vụ
                S-->>C: Trả kết quả xử lý
            end
        end
    end
```

Quyền cần kiểm tra phụ thuộc vào thao tác. `require_admin_tx()` xác thực phiên rồi yêu cầu role hiện tại là `ROLE_ADMIN`; nếu role khác thì trả `APP_FORBIDDEN`. Admin vẫn phải đáp ứng điều kiện chủ phòng, thành viên hoặc chủ lượt làm bài khi thao tác gọi các hàm kiểm tra quyền tương ứng.

## Thứ tự đọc code

Đọc phần xác thực trước, sau đó đọc các loại quyền và cuối cùng xem service gọi các hàm kiểm tra trong thao tác thực tế. Mỗi dòng nêu nội dung cần nắm và hàm cần tìm trong file được liên kết.

### 1. Xác thực phiên và lấy tài khoản hiện tại

| Thứ tự | Nội dung cần nắm                                                                                                                                    | Điểm bắt đầu                                                                                          |
| -------- | ------------------------------------------------------------------------------------------------------------------------------------------------------ | ---------------------------------------------------------------------------------------------------------- |
| 1        | Nắm đầu vào, đầu ra và trách nhiệm của các hàm kiểm tra phiên, kiểm tra quyền.                                                         | [server/include/permissions.h](../../server/include/permissions.h)                                          |
| 2        | Kiểm tra đầu vào, HELLO, transaction; tra phiên và lấy tài khoản hiện tại. Hàm dùng transaction đã mở của bên gọi.                  | [server/src/auth/permissions.c](../../server/src/auth/permissions.c): `require_authenticated_tx()`        |
| 3        | Hiểu cách nhận biết database đang có transaction.                                                                                                | [server/src/auth/auth_internal.h](../../server/src/auth/auth_internal.h): `auth_tx()`                     |
| 4        | Tra binding trong RAM theo cả ID và generation của kết nối; phân biệt `APP_OK` với cờ `found`. Hàm chưa kiểm tra hạn phiên trong DB. | [server/src/auth/session.c](../../server/src/auth/session.c): `session_binding_lookup()`, `same_key()`  |
| 5        | Tra lại binding và đối chiếu database: đúng phiên, đúng tài khoản, tài khoản còn tồn tại, phiên chưa thu hồi và chưa hết hạn.  | [server/src/auth/session.c](../../server/src/auth/session.c): `repo_check_bound_session_tx()`             |
| 6        | Đọc thông tin tài khoản và role hiện tại theo `session.user_id`; không lấy danh tính hoặc quyền do client tự khai báo.                | [server/src/auth/auth_repository.c](../../server/src/auth/auth_repository.c): `repo_find_user_by_id_tx()` |
| 7        | So sánh với bản tự quản lý transaction: mở transaction đọc, gọi bản `_tx`, commit khi thành công; rollback và dọn `User` khi lỗi.  | [server/src/auth/permissions.c](../../server/src/auth/permissions.c): `require_authenticated()`           |

### 2. Kiểm tra quyền theo thao tác

| Thứ tự | Nội dung cần nắm                                                                                                                                                                                   | Điểm bắt đầu                                                                                   |
| -------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------- |
| 1        | Xác thực phiên rồi kiểm tra `role == ROLE_ADMIN`; khác role thì dọn `User` và trả `APP_FORBIDDEN`.                                                                                    | [server/src/auth/permissions.c](../../server/src/auth/permissions.c): `require_admin_tx()`         |
| 2        | Nắm logic dùng chung: kiểm tra transaction và ID; truy vấn `mode`, `owner_id`, `EXISTS` trong `attempts`; phân biệt không tìm thấy với không đủ quyền; giải phóng statement. | [server/src/auth/permissions.c](../../server/src/auth/permissions.c): `require_resource()`         |
| 3        | Truyền `kind = 0`: yêu cầu tài nguyên là phòng và có attempt khớp `user_id`, `exam_id`.                                                                                               | [server/src/auth/permissions.c](../../server/src/auth/permissions.c): `require_room_member_tx()`   |
| 4        | Truyền `kind = 1`: yêu cầu tài nguyên là phòng và `owner_id == user_id`.                                                                                                                  | [server/src/auth/permissions.c](../../server/src/auth/permissions.c): `require_room_owner_tx()`    |
| 5        | Truyền `kind = 2`: yêu cầu bài thi tồn tại và có attempt của người gọi; áp dụng cả room và practice.                                                                                | [server/src/auth/permissions.c](../../server/src/auth/permissions.c): `require_attempt_owner_tx()` |
