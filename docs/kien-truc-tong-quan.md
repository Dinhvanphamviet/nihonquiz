# Kiến trúc tổng quan NihonQuiz

Sơ đồ phục vụ phần trình bày khoảng 3 phút. Các chức năng được nhóm theo vai trò để dễ theo dõi.

```mermaid
%%{init: {"theme":"base","flowchart":{"htmlLabels":false,"curve":"linear","nodeSpacing":44,"rankSpacing":54,"padding":22,"wrappingWidth":260,"subGraphTitleMargin":{"top":12,"bottom":30}},"themeVariables":{"darkMode":false,"fontFamily":"Arial, sans-serif","fontSize":"16px","background":"#FFFFFF","primaryColor":"#EAF2FF","primaryTextColor":"#193653","primaryBorderColor":"#7795BD","textColor":"#1F2937","lineColor":"#8493A5","edgeLabelBackground":"#F8FAFC","clusterBkg":"#F8FAFC","clusterBorder":"#A8B5C6","titleColor":"#24364B"},"themeCSS":".nodeLabel, .edgeLabel, .cluster-label, .label, text { font-family: Arial, sans-serif !important; } .flowchart-link { fill: none !important; }"}}%%
flowchart TB
    subgraph CLIENT["CLIENT / ELECTRON"]
        UI["Renderer / React<br/>Giao diện người dùng"]
        PRELOAD["Preload<br/>Cầu nối API / IPC"]
        MAIN["Main / Node.js<br/>Controller · phiên · request"]
        UI <-->|"API"| PRELOAD
        PRELOAD <-->|"IPC"| MAIN
    end

    subgraph SERVER["SERVER / C"]
        NET["Mạng / Giao thức<br/>TCP/TLS · select()<br/>Frame và hàng đợi"]
        ROUTER["Router / Handler<br/>Định tuyến yêu cầu"]

        AUTH["Auth<br/>Tài khoản và phiên"]
        EXAM["Rooms / Practice / Exam<br/>Đề · đáp án · chấm bài"]
        BANK["Question bank / Assets<br/>Kho câu hỏi và media"]
        HISTORY["History<br/>Lịch sử và kết quả"]
        REPO["Repository<br/>Truy vấn cơ sở dữ liệu"]
        FILES["Truy cập media<br/>Đọc và ghi tệp"]

        NET --> ROUTER
        ROUTER --> AUTH
        ROUTER --> EXAM
        ROUTER --> BANK
        ROUTER --> HISTORY
        AUTH --> REPO
        EXAM --> REPO
        BANK --> REPO
        HISTORY --> REPO
        BANK --> FILES
    end

    subgraph STORAGE["LƯU TRỮ"]
        DB[("SQLite<br/>Tài khoản · đề · bài làm")]
        MEDIA[("Thư mục media<br/>Tệp ảnh và âm thanh")]
    end

    MAIN <--> NET
    REPO <--> DB
    FILES <--> MEDIA

    %% Các liên kết ẩn dưới đây chỉ cân bằng vị trí khung Lưu trữ.
    AUTH ~~~ DB
    AUTH ~~~ DB
    HISTORY ~~~ MEDIA
    HISTORY ~~~ MEDIA
    HISTORY ~~~ MEDIA

    style CLIENT fill:#F2F6FC,stroke:#A7BCD8,color:#24364B,stroke-width:1.5px
    style SERVER fill:#F8FAFC,stroke:#A8B5C6,color:#24364B,stroke-width:1.5px
    style STORAGE fill:#FFFCF3,stroke:#D7C59C,color:#5B4928,stroke-width:1.5px
    classDef client fill:#E5EEFA,stroke:#7D9DC6,color:#1D3C61,stroke-width:1.2px
    classDef network fill:#E4F2F6,stroke:#7DA7B3,color:#234D5A,stroke-width:1.2px
    classDef service fill:#EDF5EF,stroke:#8BB19A,color:#2B503A,stroke-width:1.2px
    classDef storage fill:#FFF4D9,stroke:#C9AD70,color:#624D22,stroke-width:1.2px
    class UI,PRELOAD,MAIN client
    class NET,ROUTER network
    class AUTH,EXAM,BANK,HISTORY,REPO service
    class FILES,DB,MEDIA storage
    linkStyle default fill:none,stroke:#8493A5,stroke-width:1.3px
    %% Chỉ số 15-19 là các cạnh căn bố cục, không phải luồng dữ liệu.
    linkStyle 15,16,17,18,19 fill:none,stroke:none,stroke-width:0,opacity:0
```

Ở client, Renderer gọi các API cụ thể do Preload công bố qua `contextBridge`. Preload chuyển lời gọi tới Main bằng IPC; Main tiếp nhận, kiểm tra và gọi controller tương ứng. Chỉ Main quản lý socket TCP/TLS và token phiên. Kết quả hoặc sự kiện được chuyển ngược về Renderer để cập nhật giao diện.

Mũi tên trong server biểu diễn hướng xử lý chính của request; response đi ngược qua các tầng tương ứng. Event được server gửi chủ động qua cùng kết nối TCP/TLS. Bộ định thời trong vòng lặp server kiểm tra hết giờ và chốt bài, không cần client gửi yêu cầu nộp bài.

Giao dịch được service điều phối; repository thực hiện các truy vấn. SQLite lưu siêu dữ liệu media, còn nội dung nhị phân của ảnh và âm thanh nằm trong thư mục media. Client dùng dữ liệu lịch sử để dựng biểu đồ thống kê.

## Lời trình bày khoảng 3 phút

### 0:00–0:30 · Giới thiệu toàn bộ sơ đồ

“Đây là kiến trúc tổng quan của NihonQuiz, ứng dụng luyện tập và thi trắc nghiệm tiếng Nhật. Hệ thống gồm ba phần chính: client desktop ở trên, server C ở giữa và phần lưu trữ ở dưới. Nhiều client có thể kết nối tới cùng một server để luyện tập cá nhân hoặc tham gia phòng thi. Server chịu trách nhiệm xử lý nghiệp vụ và xác định trạng thái bài làm.”

### 0:30–1:10 · Client và giao tiếp mạng

“Phía client được xây dựng bằng Electron. React hiển thị các màn hình và nhận thao tác người dùng. Các thao tác đi qua Preload và IPC tới tiến trình Main. Main quản lý kết nối TCP/TLS, thông tin phiên và các yêu cầu đang chờ phản hồi.

Thông điệp được biểu diễn bằng JSON UTF-8, có bốn byte đầu ghi độ dài. Cách đóng khung này giúp bên nhận tách đúng thông điệp khi dữ liệu đến thiếu hoặc nhiều thông điệp đến cùng lúc. Ngoài phản hồi cho từng yêu cầu, server còn chủ động gửi event để cập nhật phòng và trạng thái bài làm.”

### 1:10–2:10 · Xử lý trên server

“Server sử dụng socket không chặn và hàm select để phục vụ nhiều kết nối trên một luồng. Mỗi kết nối có bộ đệm và hàng đợi riêng. Sau khi tách và kiểm tra thông điệp, router chuyển yêu cầu tới handler và service tương ứng.

Các service được chia thành bốn nhóm. Nhóm Auth quản lý tài khoản, phiên và phân quyền. Nhóm Rooms, Practice và Exam xử lý phòng thi, luyện tập, tạo đề, lưu đáp án và chấm bài. Hai chế độ luyện tập và thi phòng dùng chung lõi xử lý bài thi.

Nhóm Question bank và Assets phục vụ biên soạn câu hỏi, tải lên và cấp ảnh, âm thanh. Nhóm History cung cấp kết quả và lịch sử cá nhân để client hiển thị, tổng hợp thống kê. Việc truy cập dữ liệu đi qua repository bằng các truy vấn SQL có tham số.”

### 2:10–3:00 · Dữ liệu và một luồng minh họa

“SQLite lưu tài khoản, phiên, ngân hàng câu hỏi và dữ liệu bài làm. Khi cấp đề, server lưu snapshot nội dung để việc sửa ngân hàng sau đó không làm thay đổi bài đã cấp. Tệp ảnh và âm thanh được lưu riêng trong thư mục media.

Ví dụ, khi người dùng bấm lưu đáp án, yêu cầu đi từ giao diện qua Main tới server. Server kiểm tra phiên, quyền làm bài và thời hạn, sau đó ghi dữ liệu trong giao dịch và trả xác nhận. Client nhận xác nhận mới cập nhật đáp án đã lưu. Khi hết giờ, timer của server chốt bài theo các đáp án đó, kể cả khi client đã mất kết nối.”

## Các tệp để đối chiếu

| Khối                | Mã nguồn chính                                                                                         |
| -------------------- | --------------------------------------------------------------------------------------------------------- |
| Client               | `client/src/renderer/`, `client/src/preload/index.ts`, `client/src/main/`                           |
| Mạng và giao thức | `server/src/net/`, `server/src/protocol/`                                                             |
| Router               | `server/src/router.c`                                                                                   |
| Nghiệp vụ          | `server/src/auth/`, `rooms/`, `practice/`, `exam/`, `question_bank/`, `assets/`, `history/` |
| Lưu trữ            | `server/sql/schema.sql`, `server/sql/bank.sql`, các repository trong từng module                    |
