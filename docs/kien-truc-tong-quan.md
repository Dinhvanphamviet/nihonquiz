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

## Lời trình bày khoảng 3 phút cho 2 người

Việt nói từ 0:00 đến 1:30; Quân nói từ 1:30 đến 3:00. Chiếu sơ đồ đã render
và chỉ theo các khối ghi dưới đây. Các mốc là thời lượng dự kiến; hai người cần
tập với đồng hồ để điều chỉnh tốc độ nói và thời gian chỉ sơ đồ.

### Việt — 0:00–1:30: Tổng quan, client và giao thức

**Nhớ ba ý: Ba khối → ba phần client → giao tiếp mạng.**

#### 0:00–0:30 — Chỉ ba khối Client, Server, Lưu trữ

“Thưa thầy, đây là kiến trúc tổng quan của NihonQuiz. Hệ thống có ba phần:
client, server và lưu trữ. Client là ứng dụng người dùng thao tác. Server nhận
yêu cầu, kiểm tra và xử lý nghiệp vụ. Phần lưu trữ giữ tài khoản, câu hỏi và
bài làm. Nhiều client có thể kết nối tới cùng một server để luyện tập cá nhân
hoặc tham gia phòng thi.”

#### 0:30–1:00 — Chỉ Renderer → Preload → Main

“Client được xây dựng bằng Electron, gồm ba phần. Renderer dùng React để
hiển thị giao diện và nhận thao tác. Preload cung cấp các API làm cầu nối giữa
giao diện và Main thông qua IPC. Main quản lý kết nối TCP/TLS, phiên đăng nhập
và các yêu cầu đang chờ. Phản hồi từ server được Main chuyển ngược về
Renderer để cập nhật màn hình.”

#### 1:00–1:30 — Chỉ đường nối Main với tầng mạng server

“Client và server trao đổi JSON UTF-8 qua TCP/TLS. Vì TCP không giữ ranh giới
thông điệp, nhóm thêm bốn byte đầu ghi độ dài phần JSON. Bộ giải mã giữ dữ
liệu nhận thiếu và tách các thông điệp nhận cùng lúc. Mỗi yêu cầu có mã riêng
để ghép đúng phản hồi. Server cũng chủ động gửi sự kiện qua cùng kết nối.
Sau đây Quân trình bày phần server.”

### Quân — 1:30–3:00: Server, nghiệp vụ và lưu trữ

**Nhớ ba ý: Nhận và chuyển → chia nghiệp vụ → lưu và chốt bài.**

#### 1:30–2:00 — Chỉ Mạng/Giao thức → Router/Handler

“Server được viết bằng C, dùng socket không chặn và select để theo dõi nhiều
kết nối trên một luồng. Mỗi kết nối có bộ đệm nhận và hàng đợi gửi riêng.
Dữ liệu nhận thiếu được giữ lại; dữ liệu gửi chưa hết sẽ được gửi tiếp.
Khi nhận đủ thông điệp và kiểm tra hợp lệ, router chuyển yêu cầu tới handler
và service tương ứng.”

#### 2:00–2:30 — Chỉ bốn nhóm nghiệp vụ

“Các chức năng được chia thành bốn nhóm. Auth quản lý tài khoản, phiên và
phân quyền. Rooms, Practice và Exam quản lý phòng, tạo đề, lưu đáp án và
chấm bài; luyện tập và thi phòng dùng chung lõi làm bài. Question bank và
Assets quản lý câu hỏi, ảnh và âm thanh. History trả lịch sử và kết quả để
client hiển thị và vẽ biểu đồ.”

#### 2:30–3:00 — Chỉ Repository → SQLite và thư mục Media

“Service điều phối giao dịch, repository truy vấn SQLite. Database lưu tài
khoản, câu hỏi và bài làm; tệp ảnh, âm thanh lưu riêng trong thư mục media.
Đề đã cấp được lưu thành snapshot để việc sửa ngân hàng không đổi bài cũ.
Server quyết định hạn nộp và tự chốt bài khi hết giờ, kể cả client mất kết
nối. Sau đây nhóm em chuyển sang demo.”

## Các tệp để đối chiếu

| Khối                | Mã nguồn chính                                                                                         |
| -------------------- | --------------------------------------------------------------------------------------------------------- |
| Client               | `client/src/renderer/`, `client/src/preload/index.ts`, `client/src/main/`                           |
| Mạng và giao thức | `server/src/net/`, `server/src/protocol/`                                                             |
| Router               | `server/src/router.c`                                                                                   |
| Nghiệp vụ          | `server/src/auth/`, `rooms/`, `practice/`, `exam/`, `question_bank/`, `assets/`, `history/` |
| Lưu trữ            | `server/sql/schema.sql`, `server/sql/bank.sql`, các repository trong từng module                    |
