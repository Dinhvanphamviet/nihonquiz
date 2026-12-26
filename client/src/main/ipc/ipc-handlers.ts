/**
 * @file ipc-handlers.ts
 * @brief Công bố API IPC cố định và kiểm tra nguồn gọi trước khi chuyển đến controller.
 */
import { app, BrowserWindow, ipcMain } from 'electron'
import type { IpcMainInvokeEvent } from 'electron'
import { IPC_CHANNELS, ROOM_METHODS, ROOM_EVENTS, EXAM_METHODS, EXAM_EVENTS, HISTORY_METHODS, BANK_METHODS } from '@shared/channels'
import type { AppInfo } from '@shared/desktop'

import type { ConnectionController } from '../network/connection-controller'
import type { AuthController } from '../auth/auth-controller'
import { record, requestChecks } from '../network/wire-validation'
import type { RequestPayloads } from '../../shared/protocol'
import type { ConnectionSettingsStore } from '../connection-settings'
import type { AppError } from '../../shared/errors'
import { normalizeConnectionSettings } from '../../shared/validation'
import { serverIdentity } from '../auth/session-store'
import type { BankController, BankMethodAction } from '../bank/bank-controller'
import type { RoomsController, RoomAction } from '../rooms/rooms-controller'
import type { ExamController, ExamAction } from '../exam/exam-controller'
import type { HistoryController, HistoryAction } from '../history/history-controller'

/**
 * @brief So sánh tài liệu Renderer với URL tin cậy, bỏ qua hash định tuyến.
 * @param actual URL thực tế của main frame.
 * @param expected URL Renderer tin cậy do Main chọn.
 * @return true nếu URL trùng sau khi bỏ hash; false nếu URL sai định dạng.
 */
function sameRendererDocument(actual: string, expected: string): boolean {
  // Bước 1: Phân tích hai URL, xóa hash rồi so sánh href đầy đủ; lỗi phân tích trả false.
  try {
    const current = new URL(actual), trusted = new URL(expected)
    current.hash = ''
    trusted.hash = ''
    return current.href === trusted.href
  } catch { return false } // URL không phân tích được thì từ chối nguồn gọi thay vì so sánh chuỗi chưa chuẩn hóa.
}

/**
 * @brief Kiểm tra cửa sổ còn sống và đang hiển thị tài liệu Renderer được phép.
 * @param window Cửa sổ chính cần kiểm tra nguồn gọi hoặc gửi sự kiện.
 * @param rendererUrl URL tài liệu giao diện được Main tin cậy.
 * @return Type guard BrowserWindow khi cửa sổ/webContents hợp lệ và URL đúng.
 */
function trustedWindow(window: BrowserWindow | null, rendererUrl: string): window is BrowserWindow {
  // Bước 1: Kiểm tra vòng đời cửa sổ, webContents và URL mainFrame.
  return !!window && !window.isDestroyed() && !window.webContents.isDestroyed()
    && sameRendererDocument(window.webContents.mainFrame.url, rendererUrl)
}

/**
 * @brief Từ chối IPC không xuất phát từ main frame của cửa sổ tin cậy.
 * @param event Sự kiện IPC chứa webContents và frame gửi yêu cầu.
 * @param window Cửa sổ chính cần kiểm tra nguồn gọi hoặc gửi sự kiện.
 * @param rendererUrl URL tài liệu giao diện được Main tin cậy.
 */
export function assertTrustedIpcSender(event: IpcMainInvokeEvent, window: BrowserWindow | null, rendererUrl: string): void {
  // Bước 1: Đối chiếu cửa sổ, sender và senderFrame; ném lỗi khi bất kỳ ranh giới nào không khớp.
  // Từ chối cả iframe và cửa sổ lạ trước khi giải mã tham số, ngay cả khi chúng gửi đúng tên kênh.
  if (!trustedWindow(window, rendererUrl) || event.sender !== window.webContents
    || event.senderFrame !== window.webContents.mainFrame) throw new Error('Invalid IPC sender')
}

/**
 * @brief Đăng ký API IPC cố định, kiểm tra đầu vào và chuyển sự kiện đến Renderer tin cậy.
 *
 * @par Liên kết nghiệp vụ
 * Tra tên phương thức trong shared/channels.ts rồi tìm action trong server/src/router.c.
 * Các sơ đồ tại controller liệt kê các hàm chính theo thứ tự xử lý. Một số hàm dùng chung được lược bớt.
 * Quy ước phía C là handle_* nhận yêu cầu, service_* xử lý nghiệp vụ và repo_*_tx truy cập dữ liệu trong
 * giao dịch.
 *
 * @param connection Controller trạng thái kết nối dùng chung.
 * @param getWindow Hàm lấy cửa sổ chính hiện tại để kiểm tra nguồn và đích IPC.
 * @param rendererUrl URL tài liệu Renderer được phép gọi API.
 * @param auth Controller quản lý trạng thái đăng nhập.
 * @param settings Kho endpoint đã lưu, nếu được khởi tạo.
 * @param controllers Hai controller dùng chung phiên và khóa ghi cho phòng và bài thi.
 * @param history Controller truy vấn lịch sử/lượt thi cá nhân.
 * @param bank Controller quản trị kho và upload media.
 * @return Hàm dọn tất cả handler và listener đã đăng ký; gọi nhiều lần vẫn an toàn.
 */
export function registerIpcHandlers(connection: ConnectionController, getWindow: () => BrowserWindow | null,
  rendererUrl: string, auth?: AuthController, settings?: ConnectionSettingsStore,
  controllers?: { rooms: RoomsController; exam: ExamController },
  history?: HistoryController, bank?: BankController): () => void {
  // Bước 1: Tạo trạng thái khóa đổi endpoint và các handler kết nối cơ bản.
  let switching = false
  /**
   * @brief Tạo kết quả IPC lỗi từ mã và thông báo công khai.
   * @param code Mã lỗi cố định dùng phân loại ở tầng gọi.
   * @param message Thông điệp hoặc nội dung lỗi cần xử lý theo kiểu tham số.
   * @return Đối tượng ok=false với details rỗng.
   */
  const failure = (code: string, message: string): { ok: false; error: AppError } => /* Bước 1: Tạo kết quả IPC lỗi từ mã và thông báo công khai. */ ({ ok: false, error: { code, message, details: {} } })
  const handlers: Record<string, (...args: unknown[]) => unknown> = {
    [IPC_CHANNELS.getAppInfo]: (): AppInfo => ({ name: 'NihonQuiz', version: app.getVersion() }),
    [IPC_CHANNELS.connect]: () => switching ? failure('INVALID_STATE', 'Đang kết nối. Vui lòng chờ hoặc hủy để thử lại.') : auth ? auth.connect() : connection.connect(),
    [IPC_CHANNELS.disconnect]: () => auth ? auth.disconnect() : connection.disconnect(),
    [IPC_CHANNELS.getConnectionStatus]: () => connection.getConnectionStatus(),
  }
  // Bước 2: Cấp API đọc cài đặt và lưu/kết nối; chỉ reconnect khi identity cấu hình thay đổi.
  handlers[IPC_CHANNELS.getConnectionSettings] = () => {
    try {
      // Nếu kho cài đặt lỗi, trả mã riêng để giao diện cho phép nhập lại địa chỉ.
      return settings ? { ok: true, data: settings.get() }
        : failure('CONFIGURATION_ERROR', 'Chưa thể đọc cài đặt kết nối. Vui lòng thử lại.')
    } catch { return failure('SETTINGS_STORAGE_ERROR', 'Không thể đọc cài đặt kết nối đã lưu. Bạn có thể nhập lại địa chỉ và cổng.') }
  }
  handlers[IPC_CHANNELS.saveAndConnect] = async input => {
    // Bước 1: Chuẩn hóa endpoint và chặn lưu/kết nối chồng nhau.
    const normalized = normalizeConnectionSettings(input)
    if (!normalized.ok) return failure('INVALID_PAYLOAD', 'Vui lòng nhập địa chỉ máy chủ hợp lệ và cổng từ 1 đến 65535.')
    if (!settings) return failure('CONFIGURATION_ERROR', 'Chưa thể lưu cài đặt kết nối. Vui lòng thử lại.')
    // Từ chối yêu cầu đổi địa chỉ thứ hai để hai lần lưu không ghi đè lẫn nhau.
    if (switching) return failure('INVALID_STATE', 'Đang kết nối. Vui lòng chờ hoặc hủy để thử lại.')
    switching = true
    try {
      // Bước 2: Lưu host/port trước; lỗi lưu được trả riêng, chưa ngắt kết nối đang dùng.
      // Dừng trước khi đổi kết nối nếu lưu cấu hình mới thất bại.
      try { settings.save(normalized.value) } catch { return failure('SETTINGS_STORAGE_ERROR', 'Không thể lưu cài đặt kết nối. Vui lòng thử lại.') }
      let alreadyConnected = false
      // Không đọc được định danh thì bỏ qua bước tái sử dụng socket và để luồng kết nối báo lỗi.
      try {
        // Bước 3: So identity cấu hình mới với server hiện tại để tránh reconnect không cần thiết.
        const config = settings.loadConfig()
        alreadyConnected = !!config && connection.getConnectionStatus().state === 'connected'
          && connection.getServerIdentity() === serverIdentity(config)
      } catch { /* The normal connection path reports configuration errors safely. */ }
      // Bước 4: Đi qua AuthController nếu có để điều phối phiên; luôn trả khóa switching trong finally.
      if (auth) { if (!alreadyConnected) auth.disconnect(); return await auth.connect() }
      if (!alreadyConnected) connection.disconnect()
      return await connection.connect()
    } finally { switching = false }
  }
  // Bước 3: Ánh xạ kênh tài khoản, phòng/bài thi, lịch sử và kho vào controller tương ứng.
  const inputs = new Map<string, 'LOGIN' | 'REGISTER' | 'UPDATE_PROFILE' | 'LOGOUT' | 'GET_PROFILE'>()
  if (auth) {
    handlers[IPC_CHANNELS.getAuthState] = () => auth.getAuthState()
    handlers[IPC_CHANNELS.login] = input => auth.login(input as RequestPayloads['LOGIN'])
    handlers[IPC_CHANNELS.register] = input => auth.register(input as RequestPayloads['REGISTER'])
    handlers[IPC_CHANNELS.logout] = () => auth.logout()
    handlers[IPC_CHANNELS.getProfile] = () => auth.getProfile()
    handlers[IPC_CHANNELS.updateProfile] = input => auth.updateProfile(input as RequestPayloads['UPDATE_PROFILE'])
    inputs.set(IPC_CHANNELS.login, 'LOGIN')
    inputs.set(IPC_CHANNELS.register, 'REGISTER')
    inputs.set(IPC_CHANNELS.updateProfile, 'UPDATE_PROFILE')
    inputs.set(IPC_CHANNELS.logout, 'LOGOUT')
    inputs.set(IPC_CHANNELS.getProfile, 'GET_PROFILE')
  }
  const roomExamInputs = new Map<string, RoomAction | ExamAction>()
  if (controllers) {
    const { rooms, exam } = controllers
    for (const [method, action] of Object.entries(ROOM_METHODS)) {
      const channel = IPC_CHANNELS[method as keyof typeof ROOM_METHODS]
      roomExamInputs.set(channel, action)
      handlers[channel] = input => rooms.sendRoomRequest(action, input as RequestPayloads[typeof action])
    }
    for (const [method, action] of Object.entries(EXAM_METHODS)) {
      const channel = IPC_CHANNELS[method as keyof typeof EXAM_METHODS]
      roomExamInputs.set(channel, action)
      handlers[channel] = input => action === 'GET_EXAM' || action === 'START_PRACTICE'
        ? exam.sendTimedExamRequest(action, input as RequestPayloads[typeof action])
        : exam.sendExamRequest(action, input as RequestPayloads[typeof action])
    }
    handlers[IPC_CHANNELS.downloadAsset] = input => exam.assets.downloadAsset(input)
  }
  const historyInputs = new Map<string, HistoryAction>()
  if (history) for (const [method, action] of Object.entries(HISTORY_METHODS)) {
    const channel = IPC_CHANNELS[method as keyof typeof HISTORY_METHODS]
    historyInputs.set(channel, action)
    handlers[channel] = input => history.sendHistoryRequest(action, input as RequestPayloads[typeof action])
  }
  const bankInputs = new Map<string, BankMethodAction>()
  if (bank) {
    for (const [method, action] of Object.entries(BANK_METHODS)) {
      const channel = IPC_CHANNELS[method as keyof typeof BANK_METHODS]
      bankInputs.set(channel, action)
      handlers[channel] = input => bank.sendBankRequest(action, input as RequestPayloads[typeof action])
    }
    handlers[IPC_CHANNELS.uploadBankAsset] = input => bank.uploadAsset(input)
    handlers[IPC_CHANNELS.previewBankAsset] = input => bank.previewAsset(input)
    handlers[IPC_CHANNELS.cancelBankUpload] = () => bank.cancelUpload()
  }
  // Bước 4: Đăng ký ipcMain.handle: kiểm tra nguồn gọi, số đối số, schema rồi chỉ chuyển trường cho phép.
  for (const [channel, handler] of Object.entries(handlers)) {
    ipcMain.handle(channel, (event, ...args: unknown[]) => {
      // Bước 1: Chặn nguồn ngoài main frame của tài liệu Renderer tin cậy.
      assertTrustedIpcSender(event, getWindow(), rendererUrl)
      // Bước 2: Với phòng/lịch sử/kho, kiểm tra đúng một payload và schema theo action.
      const featureAction = roomExamInputs.get(channel) ?? historyInputs.get(channel) ?? bankInputs.get(channel)
      if (featureAction) {
        // Không chuyển dữ liệu sai số đối số hoặc sai cấu trúc sang controller, tránh gửi request không hợp lệ.
        if (args.length !== 1 || !requestChecks[featureAction](args[0])) return failure('INVALID_PAYLOAD', 'Vui lòng kiểm tra lại thông tin đã nhập.')
        return handler(args[0])
      }
      // Bước 3: Các API media nhận một đối số; controller tương ứng kiểm tra metadata và bytes.
      if (channel === IPC_CHANNELS.downloadAsset || channel === IPC_CHANNELS.uploadBankAsset || channel === IPC_CHANNELS.previewBankAsset) {
        if (args.length !== 1) return failure('INVALID_PAYLOAD', 'Vui lòng kiểm tra dữ liệu media.')
        return handler(args[0])
      }
      // Bước 4: Phân biệt lưu endpoint, API không đối số và các yêu cầu tài khoản.
      const action = inputs.get(channel)
      if (channel === IPC_CHANNELS.saveAndConnect) {
        if (args.length !== 1) return failure('INVALID_PAYLOAD', 'Vui lòng nhập địa chỉ máy chủ và cổng.')
        return handler(args[0])
      }
      if (!action) {
        // Kênh không nhận tham số mà có dữ liệu đi kèm là lỗi sử dụng IPC, không gọi handler.
        if (args.length !== 0) throw new Error('Invalid IPC arguments')
        return handler()
      }
      const empty = action === 'LOGOUT' || action === 'GET_PROFILE'
      const input = empty && args.length === 0 ? {} : args[0]
      if (args.length > 1 || (!empty && args.length !== 1) || !requestChecks[action](input) || !record(input)) {
        return { ok: false, error: { code: 'INVALID_PAYLOAD', message: 'Vui lòng kiểm tra lại thông tin đã nhập.', details: {} } }
      }
      // Bước 5: Chỉ chuyển trường tài khoản cho phép, không chuyển nguyên object chưa tin cậy.
      const clean = action === 'LOGIN' ? { username: input.username, password: input.password }
        : action === 'REGISTER' ? { username: input.username, password: input.password, display_name: input.display_name }
        : action === 'UPDATE_PROFILE' ? { display_name: input.display_name } : {}
      return handler(clean)
    })
  }
  // Bước 5: Theo dõi trạng thái kết nối/auth, tiến độ upload và event phòng để gửi về đúng cửa sổ.
  const unsubscribe = connection.onConnectionStatus(status => {
    const window = getWindow()
    if (trustedWindow(window, rendererUrl)) {
      // Cửa sổ có thể đóng sau khi kiểm tra. Bỏ thông báo này để quá trình dọn kết nối vẫn tiếp tục.
      try { window.webContents.send(IPC_CHANNELS.connectionStatusChanged, status) } catch { /* Window may close during delivery. */ }
    }
  })
  const unsubscribeAuth = auth?.onAuthState(state => {
    const window = getWindow()
    if (trustedWindow(window, rendererUrl)) {
      // Nếu Renderer đã đóng, bỏ thông báo. Trạng thái đăng nhập vẫn do Main quản lý.
      try { window.webContents.send(IPC_CHANNELS.authStateChanged, state) } catch {}
    }
  })
  const unsubscribeBank = bank?.onProgress(progress => {
    const window = getWindow()
    // Mất cửa sổ nhận tiến độ không đồng nghĩa thao tác upload thất bại.
    if (trustedWindow(window, rendererUrl)) { try { window.webContents.send(IPC_CHANNELS.bankUploadProgress, progress) } catch {} }
  })
  let registered = true
  const roomUnsubscribes = controllers ? Object.entries({ ...ROOM_EVENTS, ...EXAM_EVENTS }).map(([channel, name]) => controllers.rooms.onEvent(name, payload => {
    const window = getWindow()
    if (trustedWindow(window, rendererUrl)) {
      // Lỗi gửi sự kiện đến cửa sổ vừa đóng không được lan ngược về bộ xử lý TCP.
      try { window.webContents.send(IPC_CHANNELS[channel as keyof typeof ROOM_EVENTS | keyof typeof EXAM_EVENTS], payload) } catch {}
    }
  })) : []
  // Bước 6: Trả hàm gỡ listener và removeHandler, tránh dọn lặp bằng cờ registered.
  return () => {
    if (!registered) return
    registered = false; unsubscribeBank?.()
    unsubscribe()
    unsubscribeAuth?.()
    roomUnsubscribes.forEach(unsubscribe => unsubscribe())
    for (const channel of Object.keys(handlers)) ipcMain.removeHandler(channel)
  }
}
