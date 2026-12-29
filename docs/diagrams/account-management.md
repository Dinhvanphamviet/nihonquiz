# Đăng ký và quản lý tài khoản

1. Đăng ký tài khoản — REGISTER

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client Main
    participant N as Tầng mạng client
    participant H as Server: Router / Handler
    participant S as Server: Service
    participant R as Server: Repository
    participant D as SQLite

    C->>C: register(input)
    C->>C: sendAccountRequest("REGISTER", input)
    C->>C: Kiểm tra payload, kết nối và trạng thái chưa đăng nhập
    Note over C,N: Không đạt điều kiện: Main trả lỗi, không gửi request
    C->>N: sendRequest("REGISTER", input)
    N->>N: Tạo request_id, đóng khung JSON
    N->>H: Gửi request qua TCP
    H->>H: Router chọn handle_register()
    H->>H: Đọc username, display_name, password
    H->>S: service_register()
    S->>S: Kiểm tra HELLO, chưa đăng nhập và dữ liệu
    S->>S: Chuẩn hóa tên, kiểm tra chính sách mật khẩu
    S->>S: password_hash(): Argon2id, salt ngẫu nhiên

    alt Kiểm tra và băm thành công
        S->>D: BEGIN IMMEDIATE
        alt Mở transaction thành công
            S->>R: repo_register_user_tx()
            R->>D: INSERT user bằng bind tham số, quyền user
            Note over R,D: UNIQUE chặn username trùng
            opt INSERT thành công
                R->>D: Đọc lại hồ sơ theo ID vừa tạo
            end
            D-->>R: Hồ sơ hoặc lỗi
            R-->>S: Ghi User vào out, trả mã kết quả
            opt Repository thành công
                S->>D: COMMIT
                D-->>S: Kết quả commit
            end
            alt Repository và COMMIT thành công
                S->>S: Dọn hash tạm
                S-->>H: User và APP_OK
                H->>H: Dựng response chứa user
            else Có lỗi trong transaction hoặc COMMIT
                S->>D: ROLLBACK
                S->>S: Dọn User tạm
                S->>S: Dọn hash tạm
                S-->>H: Mã lỗi
            end
        else Không mở được transaction
            S->>S: Dọn hash tạm
            S-->>H: Mã lỗi DB
        end
    else Dữ liệu, trạng thái hoặc băm không hợp lệ
        S->>S: Dọn hash tạm nếu có
        S-->>H: Mã lỗi
    end
    H-->>N: Tầng mạng server gửi response qua TCP
    N->>N: Ghép phản hồi với request_id
    N-->>C: Kết quả hoặc lỗi
    C->>C: Kiểm tra thao tác còn hợp lệ
    C->>C: Trả IpcResult thành công hoặc lỗi
    Note over C: REGISTER không tự đăng nhập
```

## 2. Xem thông tin tài khoản — GET_PROFILE

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client Main
    participant H as Server Handler
    participant S as Server Service
    participant A as Kiểm tra phiên
    participant R as Repository
    participant D as SQLite

    C->>C: getProfile()
    C->>C: sendAccountRequest("GET_PROFILE", {})
    C->>C: Kiểm tra payload, kết nối và trạng thái đã đăng nhập
    C->>H: Gửi GET_PROFILE qua TCP
    Note over C,H: Không gửi user_id, server xác định người dùng từ session
    H->>H: Router chọn handle_get_profile()
    H->>S: service_get_profile()
    S->>A: require_authenticated()
    A->>D: Mở transaction đọc: BEGIN DEFERRED
    alt Mở transaction thành công
        A->>A: require_authenticated_tx(): kiểm tra HELLO
        A->>A: session_binding_lookup(): tìm session của connection trong RAM
        A->>D: repo_check_bound_session_tx(): đối chiếu session với DB
        Note over A,D: Tài khoản tồn tại, phiên chưa thu hồi và chưa hết hạn
        opt Phiên hợp lệ
            A->>R: repo_find_user_by_id_tx(session.user_id)
            R->>D: SELECT id, username, display_name, role
            D-->>R: Hồ sơ hoặc lỗi
            R-->>A: Ghi hồ sơ vào out, trả mã kết quả
        end
        opt Phiên hợp lệ và đọc được hồ sơ
            A->>D: COMMIT transaction đọc
            D-->>A: Kết quả commit
        end
        alt Xác thực, đọc hồ sơ và COMMIT thành công
            A-->>S: Hồ sơ và APP_OK
            S-->>H: Hồ sơ và APP_OK
            H->>H: Dựng response chứa user
        else Phiên không hợp lệ hoặc lỗi đọc / COMMIT
            A->>D: ROLLBACK
            A->>A: Dọn hồ sơ tạm
            A-->>S: Mã lỗi
            S-->>H: Mã lỗi
        end
    else Không mở được transaction
        A-->>S: Mã lỗi DB
        S-->>H: Mã lỗi DB
    end
    H-->>C: Tầng mạng dựng và gửi phản hồi qua TCP
    C->>C: Kiểm tra phản hồi còn thuộc thao tác hiện tại
    alt Thành công và thao tác còn hợp lệ
        C->>C: Cập nhật hồ sơ đang giữ
        C->>C: Trả ok: true, data.user
    else Có lỗi hoặc phản hồi đã cũ
        C->>C: Trả ok: false và error
    end
```

## 3. Sửa tên hiển thị — UPDATE_PROFILE

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant C as Client Main
    participant H as Server Handler
    participant S as Server Service
    participant R as Repository
    participant D as SQLite
    participant N as Tầng mạng server

    C->>C: updateProfile({ display_name: tên mới })
    C->>C: sendAccountRequest("UPDATE_PROFILE", input)
    C->>C: Kiểm tra payload, kết nối và trạng thái đã đăng nhập
    C->>H: Gửi UPDATE_PROFILE qua TCP
    H->>H: Router chọn handle_update_profile(), đọc display_name
    H->>S: service_update_profile(tên mới)
    S->>S: Kiểm tra UTF-8, trim tên, giới hạn 1–200 byte
    alt Tên hợp lệ
        S->>D: Mở transaction ghi: BEGIN IMMEDIATE
        alt Mở transaction thành công
            S->>S: require_authenticated_tx(): xác thực phiên, lấy current.id
            opt Xác thực thành công và tên thực sự thay đổi
                S->>D: Kiểm tra có phòng do current.id làm chủ
                D-->>S: Có phòng, không có phòng hoặc lỗi
                opt Có phòng và truy vấn thành công
                    S->>S: Cấp phát event tạm, chưa phát sự kiện
                end
            end
            opt Các bước trước thành công
                S->>R: repo_update_profile_tx(current.id, tên mới)
                R->>D: UPDATE users SET display_name theo ID
                opt UPDATE thành công
                    R->>D: Đọc lại hồ sơ theo ID
                end
                D-->>R: Hồ sơ hoặc lỗi
                R-->>S: Ghi hồ sơ vào out, trả mã kết quả
            end
            opt Các bước trước thành công và tìm thấy user
                S->>D: COMMIT
                D-->>S: Kết quả commit
            end
            alt Cập nhật và COMMIT thành công
                opt Có event tạm
                    S->>S: Tạo ROOM_LIST_UPDATED, đưa vào events
                end
                S-->>H: Hồ sơ mới, APP_OK và events nếu có
                H->>H: Dựng response chứa user
                H->>N: Bàn giao response và lô sự kiện
                N-->>C: Gửi response qua TCP trước
                opt Có ROOM_LIST_UPDATED
                    N->>N: Phát sự kiện đến các client đã đăng nhập
                end
                C->>C: Kiểm tra thao tác còn hợp lệ
                C->>C: Cập nhật hồ sơ đang giữ, trả thành công
                Note over C,N: Main chỉ áp dụng response còn hợp lệ. Thời điểm client xử lý event có thể khác nhau
            else Có lỗi trong transaction hoặc COMMIT
                S->>D: ROLLBACK
                S->>S: Dọn hồ sơ và event tạm
                S-->>H: Mã lỗi
                H->>N: Tầng gọi dựng phản hồi lỗi
                N-->>C: Trả lỗi qua TCP
                C->>C: Trả kết quả thất bại
            end
        else Không mở được transaction
            S-->>H: Mã lỗi DB
            H-->>C: Tầng mạng trả lỗi qua TCP
        end
    else Tên không hợp lệ
        S-->>H: INVALID_PAYLOAD
        H-->>C: Tầng mạng trả lỗi qua TCP
    end
```


## 4. Thứ tự đọc code

Đọc từ Client Main xuống server theo từng bảng, sau đó quay lại phần trả kết quả. Mỗi dòng nêu hàm cần tìm và nội dung cần nắm.

### 4.1. Đăng ký — REGISTER

| Thứ tự | Nội dung cần nắm | Điểm bắt đầu |
| --- | --- | --- |
| 1 | Nhận dữ liệu đăng ký, chọn action REGISTER | [client/src/main/auth/auth-controller.ts](../../client/src/main/auth/auth-controller.ts#L192): `register()` |
| 2 | Kiểm tra payload, kết nối, chưa đăng nhập; gửi request và chờ kết quả | [client/src/main/auth/auth-controller.ts](../../client/src/main/auth/auth-controller.ts#L319): `sendAccountRequest()` |
| 3 | Nhận request, lấy ba trường và gọi Service | [server/src/auth/auth_handler.c](../../server/src/auth/auth_handler.c#L80): `handle_register()` |
| 4 | Điều phối kiểm tra, băm, mở transaction, commit/rollback | [server/src/auth/auth_service.c](../../server/src/auth/auth_service.c#L115): `service_register()` |
| 5 | Kiểm tra và chuẩn hóa username, tên hiển thị | [server/src/auth/auth_service.c](../../server/src/auth/auth_service.c#L16): `username_normalize()`, `name_normalize()` |
| 6 | Kiểm tra chính sách mật khẩu, băm Argon2id với salt ngẫu nhiên | [server/src/auth/password.c](../../server/src/auth/password.c#L12): `password_registration_valid()`, `password_hash()` |
| 7 | INSERT bằng tham số, xử lý UNIQUE, đọc lại User | [server/src/auth/auth_repository.c](../../server/src/auth/auth_repository.c#L47): `repo_register_user_tx()` |
| 8 | Theo chiều trả: Repository → Service commit → Handler dựng response → Main trả kết quả | Quay lại `service_register()` → `handle_register()` → `sendAccountRequest()`; REGISTER không tự đăng nhập |

### 4.2. Xem hồ sơ — GET_PROFILE

| Thứ tự | Nội dung cần nắm | Điểm bắt đầu |
| --- | --- | --- |
| 1 | Gửi GET_PROFILE với payload rỗng, yêu cầu đã đăng nhập | [client/src/main/auth/auth-controller.ts](../../client/src/main/auth/auth-controller.ts#L220): `getProfile()` → `sendAccountRequest()` |
| 2 | Handler gọi Service để lấy hồ sơ | [server/src/auth/auth_handler.c](../../server/src/auth/auth_handler.c#L205): `handle_get_profile()` → [service_get_profile()](../../server/src/auth/auth_service.c#L364) |
| 3 | Mở transaction đọc; gọi kiểm tra; commit hoặc rollback | [server/src/auth/permissions.c](../../server/src/auth/permissions.c#L48): `require_authenticated()` |
| 4 | Xác thực và lấy User trong transaction đang có | [server/src/auth/permissions.c](../../server/src/auth/permissions.c#L15): `require_authenticated_tx()` |
| 5 | Tìm session gắn với connection trong RAM; đối chiếu hạn và thu hồi trong DB | [server/src/auth/session.c](../../server/src/auth/session.c#L156): `session_binding_lookup()`, `repo_check_bound_session_tx()` |
| 6 | SELECT hồ sơ theo session.user_id, không lấy hash mật khẩu | [server/src/auth/auth_repository.c](../../server/src/auth/auth_repository.c#L140): `repo_find_user_by_id_tx()` |
| 7 | Theo chiều trả: commit transaction đọc → Handler dựng response → Main cập nhật hồ sơ | Quay lại `require_authenticated()` → `handle_get_profile()` → `sendAccountRequest()` → `getProfile()` |

### 4.3. Sửa tên hiển thị — UPDATE_PROFILE

| Thứ tự | Nội dung cần nắm | Điểm bắt đầu |
| --- | --- | --- |
| 1 | Gửi tên mới, không gửi ID; yêu cầu đã đăng nhập | [client/src/main/auth/auth-controller.ts](../../client/src/main/auth/auth-controller.ts#L234): `updateProfile()` → `sendAccountRequest()` |
| 2 | Lấy display_name từ request rồi gọi Service | [server/src/auth/auth_handler.c](../../server/src/auth/auth_handler.c#L235): `handle_update_profile()` |
| 3 | Chuẩn hóa tên, mở transaction ghi, xác thực và lấy current.id | [server/src/auth/auth_service.c](../../server/src/auth/auth_service.c#L386): `service_update_profile()` → `require_authenticated_tx()` |
| 4 | Nếu tên thay đổi, kiểm tra phòng sở hữu và cấp phát event tạm nếu có phòng | Trong `service_update_profile()`: đọc khối `if (changed)` |
| 5 | UPDATE tên theo ID rồi đọc lại User | [server/src/auth/auth_repository.c](../../server/src/auth/auth_repository.c#L175): `repo_update_profile_tx()` → `repo_find_user_by_id_tx()` |
| 6 | Commit thành công mới bàn giao ROOM_LIST_UPDATED; có lỗi thì rollback và hủy event | Trong `service_update_profile()`: đọc từ nhãn `done:` đến cuối hàm |
| 7 | Handler dựng response; tầng mạng gửi response rồi phân phối event nếu có | Quay lại `handle_update_profile()`; phần phân phối sự kiện nằm trong [server/src/net/event_bus.c](../../server/src/net/event_bus.c) |
| 8 | Main nhận hồ sơ mới, công bố trạng thái và trả data.user | Quay lại `sendAccountRequest()` → `updateProfile()` |

### 4.4. Các hàm hỗ trợ đọc thêm

| Nội dung | Điểm bắt đầu |
| --- | --- |
| Đọc một dòng SQLite thành User | [server/src/auth/auth_repository.c](../../server/src/auth/auth_repository.c#L15): `read_user()` |
| Sao chép chuỗi SQLite sang vùng nhớ riêng | [server/src/auth/auth_internal.h](../../server/src/auth/auth_internal.h#L81): `auth_column()` |
| Giải phóng username, display_name và đặt User về rỗng | [server/src/common/models.c](../../server/src/common/models.c#L34): `user_free()` |
| Sao chép các trường hồ sơ công khai phía Main | [client/src/main/auth/auth-controller.ts](../../client/src/main/auth/auth-controller.ts#L50): `userCopy()` |

Lưu ý: mã trả về của các hàm C cho biết thành công hay lỗi; dữ liệu User được ghi qua con trỏ đầu ra `out`. Service quản lý transaction, Repository thực thi SQL. Tạo sự kiện và gửi sự kiện qua socket là hai bước riêng.
