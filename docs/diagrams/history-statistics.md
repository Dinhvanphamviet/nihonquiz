# Lịch sử và thống kê

```mermaid
%%{init: {"theme": "base", "fontFamily": "Arial, sans-serif", "sequence": {"actorMargin": 70, "width": 170, "height": 55, "boxMargin": 12, "messageMargin": 40, "noteMargin": 15, "wrap": true, "useMaxWidth": false}, "themeVariables": {"fontFamily": "Arial, sans-serif", "actorBkg": "#eaf2fc", "actorBorder": "#8bb4f8", "actorTextColor": "#1e293b", "signalColor": "#64748b", "signalTextColor": "#1e293b", "labelBoxBkgColor": "#f8fafc", "labelTextColor": "#1e293b", "noteBkgColor": "#f8fafc", "noteTextColor": "#334155", "actorFontSize": "15px", "messageFontSize": "15px", "noteFontSize": "14px", "background": "#ffffff", "mainBkg": "#ffffff", "textColor": "#1e293b", "actorLineColor": "#94a3b8", "loopTextColor": "#1e293b"}, "themeCSS": "& { background-color: #ffffff !important; } .messageText, .loopText, .labelText { fill: #1e293b !important; }"}}%%
sequenceDiagram
    participant U as Giao diện / HistoryStore
    participant C as Client Main
    participant H as Server: Router / Handler
    participant S as Server: Service
    participant R as Server: Repository
    participant D as SQLite

    U->>U: Mở lịch sử, kiểm tra đăng nhập và kết nối
    loop Tải từng trang, mỗi trang tối đa 100 kết quả
        U->>C: getHistory({ limit: 100, offset }) qua IPC
        C->>C: sendHistoryRequest("GET_HISTORY", input)
        C->>C: Kiểm tra kết nối, đăng nhập và payload
        C->>H: sendRequest("GET_HISTORY", input) qua TCP/TLS
        H->>H: Router chọn handle_get_history()
        H->>H: handle_page(): kiểm tra và đọc bộ lọc
        H->>S: service_get_history() → list_personal()
        S->>D: Mở transaction đọc
        S->>S: authorize_tx(): xác thực phiên, lấy user_id
        S->>S: Kiểm tra bộ lọc
        Note over C,S: user_id lấy từ phiên, không nhận từ payload
        S->>D: has_due_tx(): kiểm tra bài quá hạn chưa đóng
        D-->>S: Có hoặc không có bài quá hạn
        opt Có bài quá hạn và các bước trước thành công
            S->>D: Kết thúc transaction đọc, mở transaction ghi
            S->>S: Xác thực lại, finalize_due_tx() gọi bộ chốt bài chung
            S->>D: COMMIT thay đổi
            Note over S,D: Chỉ giữ sự kiện khi commit thành công
            S->>D: Mở transaction đọc mới
            S->>S: Xác thực lại phiên
        end
        S->>R: read_page() → repo_get_history_tx()
        R->>D: SELECT từ attempt_history theo user_id, mode và phân trang
        Note over R,D: Mới nhất trước, đọc limit + 1 để xác định has_more
        D-->>R: Các dòng kết quả đã nộp
        R->>R: Kiểm tra dữ liệu, tạo HistoryPage
        R-->>S: Trang kết quả và mã xử lý
        S->>D: COMMIT transaction đọc nếu thành công
        S-->>H: HistoryPage và APP_OK
        H->>H: page_json(), dựng và kiểm tra response
        H-->>C: Trả JSON qua tầng mạng server
        C->>C: Kiểm tra phản hồi còn thuộc phiên và kết nối hiện tại
        C-->>U: IpcResult chứa items, limit, offset, has_more
        U->>U: Kiểm tra trang và tích lũy kết quả
    end
    Note over H,D: Nếu lỗi: dừng nhánh xử lý, rollback transaction đang mở nếu có và trả lỗi
    Note over U,C: Nếu tải nhiều trang, đọc lại trang đầu để phát hiện lịch sử thay đổi
    U->>U: Chỉ công bố dữ liệu khi tải đủ và kiểm tra thành công
    U->>U: filterHistory(): lọc chế độ và khoảng thời gian
    U->>U: Hiển thị bảng lịch sử
    U->>U: summarizeHistory(): tính các chỉ số tổng hợp
    U->>U: buildHistorySeries(): gom theo ngày và chế độ
    U->>U: HistoryTrend(): vẽ biểu đồ Chart.js
```

## Thứ tự đọc code

Đọc từ Client Main xuống server theo thứ tự dưới đây, sau đó quay lại phần nhận kết quả và hiển thị thống kê. Mỗi dòng nêu hàm cần tìm và nội dung cần nắm.

### Lịch sử và thống kê — GET_HISTORY

| Thứ tự | Nội dung cần nắm | Điểm bắt đầu |
| --- | --- | --- |
| 1 | Nhận action `GET_HISTORY` và bộ lọc; kiểm tra kết nối, đăng nhập, payload; gửi request và loại phản hồi thuộc phiên hoặc kết nối cũ. | [client/src/main/history/history-controller.ts](../../client/src/main/history/history-controller.ts): `sendHistoryRequest()` |
| 2 | Chọn handler tương ứng với `ACTION_GET_HISTORY`. | [server/src/router.c](../../server/src/router.c): `router_dispatch()` |
| 3 | Nhận yêu cầu, kiểm tra đầu vào, đọc `limit`, `offset`, `mode`, tạo `HistoryFilter` rồi gọi service. | [server/src/history/history_handler.c](../../server/src/history/history_handler.c): `handle_get_history()` → `handle_page()` |
| 4 | Chọn luồng lấy lịch sử; điều phối transaction, xác thực phiên, kiểm tra bộ lọc và bài quá hạn. | [server/src/history/history_service.c](../../server/src/history/history_service.c): `service_get_history()` → `list_personal()` |
| 5 | Lấy ID người dùng từ phiên; nếu có bài quá hạn chưa đóng thì gọi bộ chốt bài dùng chung và commit trước khi đọc lại lịch sử. | [server/src/history/history_service.c](../../server/src/history/history_service.c): `authorize_tx()`, `has_due_tx()`, `finalize_due_tx()` |
| 6 | Kiểm tra phân trang và chế độ; truy vấn lịch sử theo đúng `user_id`, xếp bài nộp gần nhất trước; đọc dư một dòng để xác định `has_more`. | [server/src/history/history_repository.c](../../server/src/history/history_repository.c): `history_filter_valid()`, `prepare_page()`, `repo_get_history_tx()` |
| 7 | Hiểu nguồn dữ liệu lịch sử: chỉ lấy lượt đã nộp; số câu đúng được tính bằng cách đối chiếu lựa chọn đã lưu với đáp án đúng trong snapshot của người làm. | [server/sql/schema.sql](../../server/sql/schema.sql): view `attempt_history`, view `attempt_questions` và bảng `answers` |
| 8 | Theo chiều trả: repository trả trang dữ liệu → service kết thúc transaction → handler tạo JSON có `items`, `limit`, `offset`, `has_more` và dựng response. | [server/src/history/history_service.c](../../server/src/history/history_service.c): `finish()`; [server/src/history/history_handler.c](../../server/src/history/history_handler.c): `page_json()`, `handle_page()` |
| 9 | Main nhận response, kiểm tra còn đúng phiên và kết nối rồi trả kết quả về giao diện. | [client/src/main/history/history-controller.ts](../../client/src/main/history/history-controller.ts): `sendHistoryRequest()` |
| 10 | Tải đủ các trang, kiểm tra dữ liệu thuộc đúng người dùng, phát hiện trang bị trùng hoặc thay đổi và chỉ công bố kết quả khi tải hoàn tất. | [client/src/renderer/features/history/model/store.ts](../../client/src/renderer/features/history/model/store.ts): `HistoryStore.reload()` |
| 11 | Lọc theo chế độ và thời gian; tính số bài, tổng câu đúng, tỷ lệ đúng, kết quả tốt nhất và tổng thời gian. Gom dữ liệu theo ngày nộp, tách thi phòng và luyện tập. | [client/src/renderer/features/history/model/history-statistics.ts](../../client/src/renderer/features/history/model/history-statistics.ts): `filterHistory()`, `summarizeHistory()`, `buildHistorySeries()` |
| 12 | Hiển thị trang lịch sử, bảng kết quả, các chỉ số thống kê và biểu đồ đường Chart.js. | [client/src/renderer/features/history/pages/ExamHistoryPage.tsx](../../client/src/renderer/features/history/pages/ExamHistoryPage.tsx): `ExamHistoryPage()`; [HistoryTable.tsx](../../client/src/renderer/features/history/components/HistoryTable.tsx): `HistoryTable()`; [HistoryTrend.tsx](../../client/src/renderer/features/history/components/HistoryTrend.tsx): `HistoryTrend()` |

Tỷ lệ đúng được tính bằng **tổng câu đúng / tổng câu hỏi × 100%**, không lấy trung bình cộng tỷ lệ của từng bài. Server trả dữ liệu kết quả; client tính thống kê và vẽ biểu đồ.
