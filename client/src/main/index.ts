/**
 * @file index.ts
 * @brief Khởi tạo Electron Main, cửa sổ, các controller và vòng đời ứng dụng.
 */
import { join } from 'node:path'
import { pathToFileURL } from 'node:url'
import { app, BrowserWindow, Menu, safeStorage } from 'electron'
import { registerIpcHandlers } from './ipc/ipc-handlers'
import { ConnectionSettingsStore } from './connection-settings'
import { TcpClient } from './network/tcp-client'
import { ConnectionController } from './network/connection-controller'
import { AuthController } from './auth/auth-controller'
import { SessionStore } from './auth/session-store'
import { RoomExamRequests } from './rooms/room-exam-requests'
import { ExamController } from './exam/exam-controller'
import { RoomsController } from './rooms/rooms-controller'
import { BankController } from './bank/bank-controller'
import { HistoryController } from './history/history-controller'

let network: TcpClient | undefined
let connection: ConnectionController | undefined
let auth: AuthController | undefined
let roomExamRequests: RoomExamRequests | undefined
let history: HistoryController | undefined
let bank: BankController | undefined
let mainWindow: BrowserWindow | null = null
let unregisterIpc: (() => void) | undefined
let shuttingDown = false

/**
 * @brief Tạo cửa sổ chính với Preload và giới hạn điều hướng của Renderer.
 * @param rendererUrl URL trang giao diện được phép tải vào cửa sổ chính.
 * @return Promise hoàn tất sau khi tải URL giao diện; bị từ chối nếu tải thất bại.
 */
async function createWindow(rendererUrl: string): Promise<void> {
  // Bước 1: Tạo BrowserWindow với context isolation, sandbox và tắt Node.js trong Renderer.
  const window = new BrowserWindow({
    width: 1180, height: 800, minWidth: 900, minHeight: 650,
    title: 'NihonQuiz', backgroundColor: '#f7f7f5', show: false,
    webPreferences: {
      preload: join(__dirname, '../preload/index.js'),
      contextIsolation: true, nodeIntegration: false, sandbox: true,
    },
  })
  // Bước 2: Lưu cửa sổ hiện tại, đăng ký sự kiện đóng/hiện và chặn mở trang ngoài.
  mainWindow = window
  window.once('closed', () => { if (mainWindow === window) mainWindow = null })
  window.once('ready-to-show', () => window.show())
  window.webContents.setWindowOpenHandler(() => ({ action: 'deny' }))
  window.webContents.on('will-navigate', (event) => event.preventDefault())
  // Bước 3: Tải trang Renderer từ địa chỉ đã chọn khi khởi động.
  await window.loadURL(rendererUrl)
}

/**
 * @brief Khởi động các dịch vụ Main sau khi Electron sẵn sàng.
 * @details Chỉ tạo một TCP client dùng chung; cửa sổ chỉ gọi các API IPC đã đăng ký.
 */
app.whenReady().then(async () => {
  // Bước 1: Bỏ menu mặc định và chọn URL Renderer theo môi trường dev hoặc bản đóng gói.
  Menu.setApplicationMenu(null)
  const rendererUrl = !app.isPackaged && process.env.ELECTRON_RENDERER_URL
    ? new URL(process.env.ELECTRON_RENDERER_URL).href
    : pathToFileURL(join(__dirname, '../renderer/index.html')).href
  // Bước 2: Tạo TCP client và kho endpoint; tách cấu hình lưu theo userData của từng client.
  network = new TcpClient({ client_name: 'NihonQuiz', client_version: app.getVersion() })
  const settings = new ConnectionSettingsStore(join(app.getPath('userData'), 'connection-settings.json'),
    join(app.isPackaged ? app.getPath('userData') : app.getAppPath(), '.env'))
  // Bước 3: Ghép quản lý kết nối, kho phiên mã hóa và các controller nghiệp vụ phía client.
  connection = new ConnectionController(network, () => settings.loadConfig())
  auth = new AuthController(network, connection, new SessionStore(join(app.getPath('userData'), 'sessions'), safeStorage))
  roomExamRequests = new RoomExamRequests(network, auth)
  const rooms = new RoomsController(roomExamRequests)
  const exam = new ExamController(roomExamRequests)
  history = new HistoryController(network, auth)
  bank = new BankController(network, auth)
  // Bước 4: Đăng ký IPC trước khi tải cửa sổ để Renderer có thể gọi API ngay khi khởi tạo.
  unregisterIpc = registerIpcHandlers(connection, () => mainWindow, rendererUrl, auth, settings, { rooms, exam }, history, bank)
  await createWindow(rendererUrl)
  // Bước 5: Chỉ đăng ký mở lại cửa sổ khi ứng dụng chưa đi vào quá trình thoát.
  if (shuttingDown) return
  app.on('activate', () => {
    if (BrowserWindow.getAllWindows().length === 0) {
      // Lỗi mở lại cửa sổ được ghi log riêng, không chạy lại toàn bộ bước khởi tạo kết nối.
      void createWindow(rendererUrl).catch(console.error)
    }
  })
}).catch((error: unknown) => {
  // Bước 1: Ghi nhận lỗi khởi động và yêu cầu Electron thoát để chạy luồng dọn tài nguyên.
  // Nếu khởi tạo ban đầu thất bại, thoát để tránh giữ Main chạy với các dịch vụ chưa sẵn sàng.
  console.error(error)
  app.quit()
})

/** @brief Thoát ứng dụng khi đóng hết cửa sổ trên các nền tảng ngoài macOS. */
app.on('window-all-closed', () => {
  // Bước 1: Giữ hành vi mở lại cửa sổ của macOS; các nền tảng khác gọi app.quit().
  if (process.platform !== 'darwin') app.quit()
})

/** @brief Ngừng các đăng ký IPC, tác vụ tính năng, phiên và transport trước khi Electron thoát. */
app.on('before-quit', () => {
  // Bước 1: Đánh dấu đang thoát và gỡ IPC để không tiếp nhận thao tác mới từ Renderer.
  shuttingDown = true
  unregisterIpc?.()
  // Bước 2: Vô hiệu hóa yêu cầu nghiệp vụ, gỡ listener và dọn credentials/timer trong bộ nhớ.
  roomExamRequests?.dispose()
  history?.dispose(); bank?.dispose()
  auth?.dispose()
  // Bước 3: Đóng kết nối và giải phóng các listener/bộ đệm còn giữ trong TCP client.
  connection?.dispose()
  network?.dispose()
})
