import { app, BrowserWindow, ipcMain } from 'electron'
import type { IpcMainInvokeEvent } from 'electron'
import { IPC_CHANNELS, ROOM_METHODS, ROOM_EVENTS, EXAM_METHODS, EXAM_EVENTS, HISTORY_METHODS, BANK_METHODS } from '@shared/channels'
import type { AppInfo } from '@shared/desktop'

import type { ConnectionController } from '../network/connection'
import type { AuthController } from '../auth/controller'
import { record, requestChecks } from '../network/wireValidation'
import type { RequestPayloads } from '../../shared/protocol'
import type { ConnectionSettingsStore } from '../connection-settings'
import type { AppError } from '../../shared/errors'
import { normalizeConnectionSettings } from '../../shared/validation'
import { serverIdentity } from '../auth/session-store'
import type { BankController, BankMethodAction } from '../bank/controller'
import type { RoomsController, RoomAction, ExamAction } from '../rooms/controller'
import type { HistoryController, HistoryAction } from '../history/controller'

function sameRendererDocument(actual: string, expected: string): boolean {
  try {
    const current = new URL(actual), trusted = new URL(expected)
    current.hash = ''
    trusted.hash = ''
    return current.href === trusted.href
  } catch { return false }
}

function trustedWindow(window: BrowserWindow | null, rendererUrl: string): window is BrowserWindow {
  return !!window && !window.isDestroyed() && !window.webContents.isDestroyed()
    && sameRendererDocument(window.webContents.mainFrame.url, rendererUrl)
}

export function assertTrustedIpcSender(event: IpcMainInvokeEvent, window: BrowserWindow | null, rendererUrl: string): void {
  if (!trustedWindow(window, rendererUrl) || event.sender !== window.webContents
    || event.senderFrame !== window.webContents.mainFrame) throw new Error('Invalid IPC sender')
}

export function registerIpcHandlers(connection: ConnectionController, getWindow: () => BrowserWindow | null,
  rendererUrl: string, auth?: AuthController, settings?: ConnectionSettingsStore, rooms?: RoomsController,
  history?: HistoryController, bank?: BankController): () => void {
  let switching = false
  const failure = (code: string, message: string): { ok: false; error: AppError } => ({ ok: false, error: { code, message, details: {} } })
  const handlers: Record<string, (...args: unknown[]) => unknown> = {
    [IPC_CHANNELS.getAppInfo]: (): AppInfo => ({ name: 'NihonQuiz', version: app.getVersion() }),
    [IPC_CHANNELS.connect]: () => switching ? failure('INVALID_STATE', 'Đang kết nối. Vui lòng chờ hoặc hủy để thử lại.') : auth ? auth.connect() : connection.connect(),
    [IPC_CHANNELS.disconnect]: () => auth ? auth.disconnect() : connection.disconnect(),
    [IPC_CHANNELS.getConnectionStatus]: () => connection.getConnectionStatus(),
  }
  handlers[IPC_CHANNELS.getConnectionSettings] = () => {
    try {
      return settings ? { ok: true, data: settings.get() }
        : failure('CONFIGURATION_ERROR', 'Chưa thể đọc cài đặt kết nối. Vui lòng thử lại.')
    } catch { return failure('SETTINGS_STORAGE_ERROR', 'Không thể đọc cài đặt kết nối đã lưu. Bạn có thể nhập lại địa chỉ và cổng.') }
  }
  handlers[IPC_CHANNELS.saveAndConnect] = async input => {
    const normalized = normalizeConnectionSettings(input)
    if (!normalized.ok) return failure('INVALID_PAYLOAD', 'Vui lòng nhập địa chỉ máy chủ hợp lệ và cổng từ 1 đến 65535.')
    if (!settings) return failure('CONFIGURATION_ERROR', 'Chưa thể lưu cài đặt kết nối. Vui lòng thử lại.')
    if (switching) return failure('INVALID_STATE', 'Đang kết nối. Vui lòng chờ hoặc hủy để thử lại.')
    switching = true
    try {
      try { settings.save(normalized.value) } catch { return failure('SETTINGS_STORAGE_ERROR', 'Không thể lưu cài đặt kết nối. Vui lòng thử lại.') }
      let alreadyConnected = false
      try {
        const config = settings.loadConfig()
        alreadyConnected = !!config && connection.getConnectionStatus().state === 'connected'
          && connection.getServerIdentity() === serverIdentity(config)
      } catch { /* The normal connection path reports configuration errors safely. */ }
      if (auth) { if (!alreadyConnected) auth.disconnect(); return await auth.connect() }
      if (!alreadyConnected) connection.disconnect()
      return await connection.connect()
    } finally { switching = false }
  }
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
  const roomInputs = new Map<string, RoomAction | ExamAction>()
  if (rooms) for (const [method, action] of Object.entries({ ...ROOM_METHODS, ...EXAM_METHODS })) {
    const channel = IPC_CHANNELS[method as keyof typeof ROOM_METHODS | keyof typeof EXAM_METHODS]
    roomInputs.set(channel, action)
    handlers[channel] = input => action === 'GET_EXAM' || action === 'START_PRACTICE'
      ? rooms.callTimed(action, input as RequestPayloads[typeof action])
      : rooms.call(action, input as RequestPayloads[typeof action])
  }
  if (rooms) handlers[IPC_CHANNELS.downloadAsset] = input => rooms.downloadAsset(input)
  const historyInputs = new Map<string, HistoryAction>()
  if (history) for (const [method, action] of Object.entries(HISTORY_METHODS)) {
    const channel = IPC_CHANNELS[method as keyof typeof HISTORY_METHODS]
    historyInputs.set(channel, action)
    handlers[channel] = input => history.call(action, input as RequestPayloads[typeof action])
  }
  const bankInputs = new Map<string, BankMethodAction>()
  if (bank) {
    for (const [method, action] of Object.entries(BANK_METHODS)) {
      const channel = IPC_CHANNELS[method as keyof typeof BANK_METHODS]
      bankInputs.set(channel, action)
      handlers[channel] = input => bank.call(action, input as RequestPayloads[typeof action])
    }
    handlers[IPC_CHANNELS.uploadBankAsset] = input => bank.uploadAsset(input)
    handlers[IPC_CHANNELS.previewBankAsset] = input => bank.previewAsset(input)
    handlers[IPC_CHANNELS.cancelBankUpload] = () => bank.cancelUpload()
  }
  for (const [channel, handler] of Object.entries(handlers)) {
    ipcMain.handle(channel, (event, ...args: unknown[]) => {
      assertTrustedIpcSender(event, getWindow(), rendererUrl)
      const roomAction = roomInputs.get(channel) ?? historyInputs.get(channel) ?? bankInputs.get(channel)
      if (roomAction) {
        if (args.length !== 1 || !requestChecks[roomAction](args[0])) return failure('INVALID_PAYLOAD', 'Vui lòng kiểm tra lại thông tin đã nhập.')
        return handler(args[0])
      }
      if (channel === IPC_CHANNELS.downloadAsset || channel === IPC_CHANNELS.uploadBankAsset || channel === IPC_CHANNELS.previewBankAsset) {
        if (args.length !== 1) return failure('INVALID_PAYLOAD', 'Vui lòng kiểm tra dữ liệu media.')
        return handler(args[0])
      }
      const action = inputs.get(channel)
      if (channel === IPC_CHANNELS.saveAndConnect) {
        if (args.length !== 1) return failure('INVALID_PAYLOAD', 'Vui lòng nhập địa chỉ máy chủ và cổng.')
        return handler(args[0])
      }
      if (!action) {
        if (args.length !== 0) throw new Error('Invalid IPC arguments')
        return handler()
      }
      const empty = action === 'LOGOUT' || action === 'GET_PROFILE'
      const input = empty && args.length === 0 ? {} : args[0]
      if (args.length > 1 || (!empty && args.length !== 1) || !requestChecks[action](input) || !record(input)) {
        return { ok: false, error: { code: 'INVALID_PAYLOAD', message: 'Vui lòng kiểm tra lại thông tin đã nhập.', details: {} } }
      }
      const clean = action === 'LOGIN' ? { username: input.username, password: input.password }
        : action === 'REGISTER' ? { username: input.username, password: input.password, display_name: input.display_name }
        : action === 'UPDATE_PROFILE' ? { display_name: input.display_name } : {}
      return handler(clean)
    })
  }
  const unsubscribe = connection.onConnectionStatus(status => {
    const window = getWindow()
    if (trustedWindow(window, rendererUrl)) {
      try { window.webContents.send(IPC_CHANNELS.connectionStatusChanged, status) } catch { /* Window may close during delivery. */ }
    }
  })
  const unsubscribeAuth = auth?.onAuthState(state => {
    const window = getWindow()
    if (trustedWindow(window, rendererUrl)) {
      try { window.webContents.send(IPC_CHANNELS.authStateChanged, state) } catch {}
    }
  })
  const unsubscribeBank = bank?.onProgress(progress => {
    const window = getWindow()
    if (trustedWindow(window, rendererUrl)) { try { window.webContents.send(IPC_CHANNELS.bankUploadProgress, progress) } catch {} }
  })
  let registered = true
  const roomUnsubscribes = rooms ? Object.entries({ ...ROOM_EVENTS, ...EXAM_EVENTS }).map(([channel, name]) => rooms.onEvent(name, payload => {
    const window = getWindow()
    if (trustedWindow(window, rendererUrl)) {
      try { window.webContents.send(IPC_CHANNELS[channel as keyof typeof ROOM_EVENTS | keyof typeof EXAM_EVENTS], payload) } catch {}
    }
  })) : []
  return () => {
    if (!registered) return
    registered = false; unsubscribeBank?.()
    unsubscribe()
    unsubscribeAuth?.()
    roomUnsubscribes.forEach(unsubscribe => unsubscribe())
    for (const channel of Object.keys(handlers)) ipcMain.removeHandler(channel)
  }
}
