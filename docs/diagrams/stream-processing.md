# Xử lý truyền dòng

## Demo trực tiếp trên server C

Từ thư mục gốc repo trong WSL, chạy `make -C server test-stream-demo` để build
server nếu cần và chạy riêng 9 ca truyền dòng. Script có comment tiếng Việt tại
`server/tests/stream_demo_test.py`, in thao tác gửi, phản hồi, mong đợi và PASS/FAIL.
Mỗi lần chạy dùng server, cổng, SQLite, media và chứng chỉ tạm, không dùng DB runtime.

Khi bảo vệ, có thể chọn 4 ca đầu và dừng trước từng ca:

```bash
python3 -B server/tests/stream_demo_test.py --case 1 2 3 4 --pause --show-json
```

Ca 1–5 kiểm tra chia/ghép frame và UTF-8; ca 6–7 kiểm độ dài lỗi; ca 8 kiểm
ngắt giữa frame và tách trạng thái giữa client; ca 9 phân biệt lỗi payload với
lỗi framing. `--list` liệt kê ca mà không khởi động server. Có FAIL thì exit code
khác 0. Chia/gộp các lần `sendall` không cam kết ranh giới gói TCP/TLS hoặc `recv`;
các ca giữ lại byte còn thiếu và kiểm tra chưa có phản hồi trước khi gửi nốt.

Quy ước frame: **header 4 byte uint32 big-endian + payload JSON UTF-8**. Header ghi số byte payload, không gồm header; payload từ 1 byte đến 1 MiB. Mỗi kết nối có decoder riêng.

```mermaid
%%{init: {"theme": "base", "flowchart": {"nodeSpacing": 24, "rankSpacing": 28, "curve": "linear"}, "themeVariables": {"fontFamily": "Segoe UI, Arial, sans-serif", "fontSize": "16px", "primaryTextColor": "#1e293b", "textColor": "#1e293b", "titleColor": "#334155", "clusterBkg": "#f8fafc", "clusterBorder": "#cbd5e1", "lineColor": "#94a3b8", "edgeLabelBackground": "#f8fafc"}}}%%
flowchart TB
    subgraph FRAME["CẤU TRÚC FRAME — 4 + N BYTE"]
        direction LR
        HEADER["HEADER · 4 byte<br/>Số nguyên không dấu, big-endian<br/>Lưu độ dài N của payload"]
        PAYLOAD["PAYLOAD · N byte<br/>Nội dung JSON mã hóa UTF-8<br/>Từ 1 byte đến 1 MiB"]
        HEADER --> PAYLOAD
    end


    FRAME 

    style FRAME fill:#f8fafc,stroke:#cbd5e1,color:#334155,stroke-width:1px
    linkStyle default stroke:#94a3b8,stroke-width:1.5px;
    classDef header fill:#eaf2fc,stroke:#7da4d0,color:#1e293b,stroke-width:1.2px;
    classDef payload fill:#f1f5f9,stroke:#b3c0ce,color:#334155,stroke-width:1px;
    class HEADER,BYTES header;
    class PAYLOAD,JSON payload;
```

## 1. Client gửi request đến server

```mermaid
%%{init: {"theme": "base", "themeVariables": {"fontFamily": "Segoe UI, Arial, sans-serif", "fontSize": "15px", "primaryColor": "#eaf2fc", "primaryTextColor": "#1e293b", "primaryBorderColor": "#7da4d0", "secondaryColor": "#f1f5f9", "tertiaryColor": "#f8fafc", "clusterBkg": "#f8fafc", "clusterBorder": "#cbd5e1", "titleColor": "#334155", "textColor": "#1e293b", "lineColor": "#94a3b8", "edgeLabelBackground": "#f8fafc"}}}%%
flowchart TD
    subgraph CLIENT["CLIENT — TypeScript / Node.js"]
        REQ["Tạo yêu cầu cần gửi đến server"]
        BROKER["RequestBroker.sendRequest()<br/>Tạo mã request và quản lý<br/>lời gọi chờ phản hồi"]
        ENCODE["encodeFrame()<br/>Kiểm tra yêu cầu và đóng gói JSON<br/>thành frame có header độ dài"]
        TRACK["Lưu request đang chờ và thời hạn<br/>trước khi chuyển frame sang tầng truyền"]
        SENT["RequestBroker.markSent()<br/>Đánh dấu bắt đầu gửi ngay trước khi ghi socket<br/>Bỏ frame nếu request đã hết hạn"]
        REQ --> BROKER --> ENCODE --> TRACK --> SENT
    end

    SENT -->|Request còn chờ| NET["Tầng mạng truyền qua TCP/TLS"]

    subgraph SERVER["SERVER — C"]
        CREATE["frame_decoder_create()<br/>Tạo decoder riêng khi tiếp nhận kết nối"]
        RECEIVE["Tầng mạng nhận một đợt byte<br/>sau giải mã TLS"]
        FEED["frame_decoder_feed()<br/>Ghép các đợt byte thành thông điệp<br/>và kiểm tra độ dài frame"]
        WAIT["Giữ header/payload dở<br/>Trả về chờ đợt byte tiếp theo"]
        FULL{"Đã đủ một frame?"}
        CALLBACK["consumer()<br/>Bàn giao nội dung thông điệp hoàn chỉnh<br/>cho phần tích hợp"]
        INTEGRATE["Phần tích hợp của Quân<br/>Điều phối thông điệp đến bước kiểm tra request"]
        PARSE["protocol_parse_request()<br/>Phân tích JSON và kiểm tra<br/>cấu trúc yêu cầu từ client"]
        VALID{"Request hợp lệ?"}
        BUSINESS["Bàn giao ProtocolRequest<br/>cho tầng nghiệp vụ"]
        REJECT["Trả lỗi cho tầng tích hợp xử lý"]
        NEXT["Tiếp tục tách frame kế tiếp<br/>nếu callback thành công và còn byte"]
        BAD["Lỗi frame hoặc bộ nhớ<br/>Dọn payload dở, khóa decoder<br/>Tầng tích hợp xử lý kết nối"]

        CREATE -.-> FEED
        RECEIVE --> FEED --> FULL
        WAIT --> RECEIVE
        FEED -->|Lỗi| BAD
        FULL -->|Chưa| WAIT
        FULL -->|Đủ| CALLBACK
        CALLBACK --> INTEGRATE --> PARSE --> VALID
        VALID -->|Có| BUSINESS
        VALID -->|Không| REJECT
        CALLBACK -.-> NEXT
        NEXT -.->|Còn byte| FEED
    end

    NET --> RECEIVE
    ENCODE -->|Kiểm tra hoặc serialize lỗi| SENDERR["Ném ProtocolError<br/>Không bàn giao frame để gửi"]

    style CLIENT fill:#f8fafc,stroke:#cbd5e1,color:#334155,stroke-width:1px
    style SERVER fill:#f8fafc,stroke:#cbd5e1,color:#334155,stroke-width:1px
    linkStyle default stroke:#94a3b8,stroke-width:1.5px;
    classDef viet fill:#eaf2fc,stroke:#7da4d0,color:#1e293b,stroke-width:1.2px;
    classDef common fill:#f1f5f9,stroke:#b3c0ce,color:#334155,stroke-width:1px;
    classDef error fill:#fff1f2,stroke:#d9a0a7,color:#881337,stroke-width:1px;
    class BROKER,ENCODE,TRACK,SENT,CREATE,FEED,WAIT,FULL,CALLBACK,PARSE,VALID,NEXT viet;
    class REQ,NET,RECEIVE,INTEGRATE,BUSINESS common;
    class REJECT,BAD,SENDERR error;
```

Nhánh nét đứt thể hiện decoder tiếp tục tách frame sau khi callback trả về; không có nghĩa decoder chờ nghiệp vụ hoàn tất.

## 2. Server gửi response về client

```mermaid
%%{init: {"theme": "base", "themeVariables": {"fontFamily": "Segoe UI, Arial, sans-serif", "fontSize": "15px", "primaryColor": "#eaf2fc", "primaryTextColor": "#1e293b", "primaryBorderColor": "#7da4d0", "secondaryColor": "#f1f5f9", "tertiaryColor": "#f8fafc", "clusterBkg": "#f8fafc", "clusterBorder": "#cbd5e1", "titleColor": "#334155", "textColor": "#1e293b", "lineColor": "#94a3b8", "edgeLabelBackground": "#f8fafc"}}}%%
flowchart TD
    subgraph SERVER["SERVER — C"]
        RESULT["Tầng nghiệp vụ có kết quả xử lý request"]
        OK{"Nghiệp vụ thành công?"}
        SUCCESS["protocol_build_success()<br/>Tạo phản hồi thành công<br/>chứa kết quả xử lý yêu cầu"]
        FAILURE["protocol_build_error()<br/>Tạo phản hồi thất bại<br/>chứa thông tin lỗi của yêu cầu"]
        RESPONSE["ProtocolResponse trong bộ nhớ C"]
        JSON["protocol_response_encode()<br/>Chuyển phản hồi thành byte JSON UTF-8<br/>và kiểm tra kích thước"]
        FRAME["frame_encode()<br/>Thêm header độ dài vào trước JSON<br/>để tạo frame gửi về client"]
        BUILDERR["Trả mã lỗi cho tầng gọi<br/>Không gửi buffer đầu ra chưa hợp lệ"]

        RESULT --> OK
        OK -->|Có| SUCCESS
        OK -->|Không| FAILURE
        SUCCESS --> RESPONSE
        FAILURE --> RESPONSE
        RESPONSE --> JSON --> FRAME
        JSON -->|Lỗi| BUILDERR
        FRAME -->|Lỗi| BUILDERR
    end

    FRAME --> NET["Tầng mạng xếp hàng và truyền qua TCP/TLS"]

    subgraph CLIENT["CLIENT — TypeScript / Node.js"]
        RECEIVE["Nhận một đợt byte sau giải mã TLS"]
        FEED["FrameDecoder.feed()<br/>Ghép các đợt byte thành thông điệp<br/>và kiểm tra độ dài frame"]
        FULL{"Đã đủ một frame?"}
        WAIT["Giữ dữ liệu dở<br/>Chờ đợt byte tiếp theo"]
        CALLBACK["onFrame()<br/>Bàn giao nội dung thông điệp hoàn chỉnh<br/>để kiểm tra JSON"]
        PARSE["parseServerMessage()<br/>Phân tích JSON và kiểm tra<br/>cấu trúc phản hồi từ server"]
        BROKER["RequestBroker.handleResponse()<br/>Đối chiếu mã request, action<br/>và trạng thái đã gửi"]
        LATE{"Request còn chờ?"}
        SETTLE["Hoàn tất Promise đang chờ<br/>Trả payload hoặc lỗi từ server"]
        IGNORE["Ghi nhận phản hồi đến muộn<br/>Không hoàn tất lại Promise cũ"]
        TIMER["Bộ định thời request"]
        EXPIRE["RequestBroker.expirePendingRequests()<br/>Kết thúc lời gọi quá hạn<br/>Giữ thông tin request đã gửi để đối chiếu"]
        SENT{"Request đã bắt đầu gửi?"}
        UNSENT["Báo hết hạn trước khi gửi"]
        UNCERTAIN["Báo chưa xác định kết quả<br/>Không kết luận server chưa xử lý"]
        NEXT["Tiếp tục tách frame kế tiếp<br/>nếu callback cho phép và còn byte"]
        ERROR["Ném ProtocolError<br/>feed() dọn dữ liệu dở và khóa decoder<br/>Tầng gọi xử lý transport"]
        EOF["finish()<br/>Kiểm tra thông điệp còn dở<br/>khi kết nối kết thúc luồng"]
        PENDING{"Còn frame dở?"}
        END["Không có lỗi cắt frame<br/>Tầng mạng dọn kết nối"]

        RECEIVE --> FEED --> FULL
        FULL -->|Chưa| WAIT
        WAIT --> RECEIVE
        FULL -->|Đủ| CALLBACK --> PARSE --> BROKER --> LATE
        BROKER -->|ID, action hoặc trạng thái không khớp| ERROR
        LATE -->|Có| SETTLE
        LATE -->|Không, đã timeout| IGNORE
        TIMER --> EXPIRE --> SENT
        SENT -->|Chưa| UNSENT
        SENT -->|Rồi| UNCERTAIN
        CALLBACK -.-> NEXT
        NEXT -.-> FEED
        FEED -->|Độ dài sai hoặc lỗi xử lý| ERROR
        PARSE -->|Lỗi| ERROR
        EOF --> PENDING
        PENDING -->|Có| TRUNCATED["Bỏ dữ liệu dở, đánh dấu lỗi<br/>Báo EOF during frame"]
        PENDING -->|Không| END
    end

    NET --> RECEIVE

    style CLIENT fill:#f8fafc,stroke:#cbd5e1,color:#334155,stroke-width:1px
    style SERVER fill:#f8fafc,stroke:#cbd5e1,color:#334155,stroke-width:1px
    linkStyle default stroke:#94a3b8,stroke-width:1.5px;
    classDef viet fill:#eaf2fc,stroke:#7da4d0,color:#1e293b,stroke-width:1.2px;
    classDef common fill:#f1f5f9,stroke:#b3c0ce,color:#334155,stroke-width:1px;
    classDef error fill:#fff1f2,stroke:#d9a0a7,color:#881337,stroke-width:1px;
    class SUCCESS,FAILURE,RESPONSE,JSON,FRAME,FEED,FULL,WAIT,CALLBACK,PARSE,BROKER,LATE,SETTLE,IGNORE,EXPIRE,SENT,NEXT,PENDING,EOF viet;
    class RESULT,OK,NET,RECEIVE,TIMER,END common;
    class BUILDERR,ERROR,TRUNCATED,UNSENT,UNCERTAIN error;
```
