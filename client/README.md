# NihonQuiz Desktop

Ứng dụng desktop sử dụng Electron, React, TypeScript, Vite, Tailwind CSS và shadcn/ui. Việt phụ trách phần client.

## Cài đặt và chạy

Yêu cầu Node.js 22.12 trở lên và npm. Chạy từ thư mục `client/`:

Client dùng Node/Electron trên Windows; server dùng Ubuntu WSL2. Xem [môi trường T00](../docs/development.md) để cài và build dự án.

```sh
npm ci
npm run dev
```

| Lệnh | Chức năng |
| --- | --- |
| `npm run dev` | Mở ứng dụng Electron với Vite và hot reload |
| `npm run typecheck` | Kiểm tra TypeScript của Main, Preload và Renderer |
| `npm run build` | Kiểm tra kiểu và build vào `out/` |
| `npm start` | Mở bản đã build |

## Cấu trúc thư mục

```text
src/
├── main/
│   ├── network/            # TCP client, codec, ghép request/response
│   └── ipc/                # Xử lý yêu cầu từ giao diện
├── preload/                # Cung cấp API cho Renderer
├── renderer/
│   ├── app/                # Khởi tạo React, router và providers
│   ├── features/
│   │   ├── auth/           # Đăng ký, đăng nhập
│   │   ├── account/        # Thông tin tài khoản
│   │   ├── home/           # Trang chủ sau xác thực
│   │   ├── rooms/          # Danh sách, tạo phòng, phòng chờ
│   │   ├── exam/           # Làm bài dùng chung cho hai chế độ
│   │   ├── practice/       # Thiết lập luyện tập
│   │   ├── results/        # Kết quả cá nhân và phòng thi
│   │   ├── history/        # Lịch sử và biểu đồ Chart.js
│   │   └── questions/      # Ngân hàng câu hỏi
│   ├── components/
│   │   ├── ui/             # Component shadcn/ui
│   │   └── layout/         # Sidebar, header, bố cục
│   ├── hooks/              # React hooks dùng chung
│   ├── lib/                # Hàm tiện ích
│   ├── styles/             # CSS toàn cục và Tailwind
│   └── assets/             # Ảnh, biểu tượng, tài nguyên
└── shared/                 # Kiểu dữ liệu và tên kênh IPC
```

## Phân chia trách nhiệm

| Phần | Trách nhiệm |
| --- | --- |
| Main | Quản lý cửa sổ Electron, kết nối TCP, gửi request, nhận phản hồi và sự kiện |
| Preload | Cung cấp API cụ thể cho giao diện qua `contextBridge` |
| Renderer | Hiển thị giao diện, nhận thao tác và cập nhật trạng thái màn hình |
| Shared | Kiểu dữ liệu giao thức, mô hình dữ liệu và tên kênh IPC dùng chung trong client |

Luồng giao tiếp:

```text
React → Preload API → IPC → Electron Main → TCP → Server C
```

Renderer hiện gọi `register()`, `login()`, `logout()`, `getProfile()` và `updateProfile()` cùng API trạng thái kết nối/tài khoản. API phòng thi/làm bài triển khai ở các task sau. TCP được quản lý tại Main. Preload chỉ cung cấp các thao tác cụ thể; giữ `contextIsolation` bật và `nodeIntegration` tắt cho Renderer.

Server C quản lý phiên, kiểm tra quyền, thời hạn làm bài và chấm điểm. Trạng thái đăng nhập phía giao diện chỉ phục vụ hiển thị.

## Quy ước tổ chức mã nguồn

Các file được đặt theo trách nhiệm:

| Vị trí | File |
| --- | --- |
| `main/` | `index.ts`, `config.ts` |
| `main/network/` | `tcp-client.ts`, `codec.ts`, `request.ts` |
| `main/ipc/` | `handlers.ts` |
| `preload/` | `index.ts` |
| `renderer/` | `main.tsx` |
| `renderer/app/` | `App.tsx`, `router.tsx`, `providers.tsx` |
| `shared/` | `channels.ts`, `desktop.ts`, `ipc.ts`, `protocol.ts`, `models.ts`, `errors.ts`, `validation.ts` |

Mỗi chức năng gom các trang, component, API và hooks liên quan vào cùng thư mục. Ví dụ:

```text
features/rooms/
├── pages/
├── components/
├── rooms.api.ts
└── rooms.hooks.ts
```

- `pages/` chứa các màn hình của chức năng.
- `components/` chứa các thành phần chỉ phục vụ chức năng đó.
- `*.api.ts` gọi API qua Preload.
- `*.hooks.ts` xử lý trạng thái và đăng ký sự kiện; hủy đăng ký khi rời màn hình.
- Component dùng chung giữa nhiều chức năng đặt trong `renderer/components/`.
- Các page mới đặt tên camelCase, ví dụ `loginPage.tsx`, `registerPage.tsx`.
- Thi phòng và luyện tập cùng sử dụng giao diện làm bài trong `features/exam/`.

## Client auth

Giao diện lấy từ bản FE prototype; auth chạy qua Main/Preload và server C thật. `features/auth/hooks/useAuth.tsx` là nguồn trạng thái tài khoản của Renderer, đọc snapshot + event từ Main; không tạo mock session hoặc lưu token trong trình duyệt. Hash routes gồm trang chào, đăng nhập/đăng ký và `/app` cần xác thực. Trang chủ/menu tài khoản dùng User từ server; hồ sơ cho đổi tên hiển thị.

Chạy `npm install` rồi `npm run dev` sau khi cấu hình TLS/server trong `.env`. `npm run test:auth:ui` kiểm tra hook/validation; `npm run build` rồi `npm run test:auth:ui:electron` kiểm UI tới server C bằng DB/chứng chỉ/tài khoản thử riêng (cần build server trước). Hướng dẫn đầy đủ trong [development.md](../docs/development.md#giao-diện-auth-và-tích-hợp-server-c-t08).

Dialog Cài đặt có `Địa chỉ máy chủ`, `Cổng` và `Lưu và kết nối`. Mở app không tự kết nối. Lần đầu hai ô để trống, placeholder chỉ minh họa. IP/cổng đã lưu ở Main trong `userData/connection-settings.json` chỉ được điền lại cho người dùng xác nhận/sửa trước khi bấm kết nối. CA và tên xác minh chứng chỉ vẫn chuẩn bị qua cấu hình Main; UI không tắt xác minh TLS hoặc chọn CA. Các trang phòng thi/luyện tập/lịch sử chỉ thông báo chưa hoàn thiện, chưa dùng mock hoặc gọi API của các task đó.
- Chỉ đưa kiểu dữ liệu cần dùng ở nhiều phần client vào `shared/`.

## Kết nối TLS T05

Main có TLS transport và request broker, dùng codec T03 để gửi HELLO/PING tới server C T04 sau thao tác kết nối chủ động. Sao chép `.env.example` thành `.env`, chuẩn bị CA/tên xác minh theo [hướng dẫn T05](../docs/development.md#6-client-network-t05), rồi chạy `npm run dev`. Người dùng nhập/kiểm tra IP/cổng trong dialog Cài đặt và bấm kết nối. Main giữ reconnect/heartbeat trong quá trình sử dụng và đóng transport khi thoát; không tự mở socket hoặc thử lại chỉ vì app vừa khởi động.

T06 đã nối IPC/Preload và màn hình kết nối thật: ứng dụng tự thử kết nối lúc khởi động, có nút kết nối/thử lại, hủy/ngắt và báo lỗi. Main giữ cấu hình và một transport; Renderer chỉ nhận DTO, không nhận socket/token. Connected chỉ sau TLS/HELLO, chưa có đăng nhập hoặc tự reconnect/resume T08.

Chạy `npm run test:network` và `npm run test:ipc` để kiểm tra độc lập. `npm run test:network:integration` và `npm run test:network:electron` kiểm tra Node/Electron Main với server C đang chạy. Sau `npm run build`, chạy `npm run test:ipc:electron` để kiểm tra cả Renderer production/Preload sandbox/IPC/UI với server C. Hướng dẫn chạy và bàn giao ở [development.md](../docs/development.md#7-ipcpreload-và-ui-kết-nối-t06) và [implementation-plan.md](../docs/implementation-plan.md#bàn-giao-t06--ipcpreload-và-màn-hình-kết-nối-của-việt).
