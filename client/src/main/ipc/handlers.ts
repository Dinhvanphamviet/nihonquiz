import { app, BrowserWindow, ipcMain } from 'electron'
import type { IpcMainInvokeEvent } from 'electron'
import { IPC_CHANNELS } from '@shared/channels'
import type { AppInfo } from '@shared/desktop'

import type { ConnectionController } from '../network/connection'
import type { AuthController } from '../auth/controller'
import { record, requestChecks } from '../network/wireValidation'
import type { RequestPayloads } from '../../shared/protocol'

function trustedWindow(window: BrowserWindow | null, rendererUrl: string): window is BrowserWindow {
  return !!window && !window.isDestroyed() && !window.webContents.isDestroyed()
    && window.webContents.mainFrame.url === rendererUrl
}

export function assertTrustedIpcSender(event: IpcMainInvokeEvent, window: BrowserWindow | null, rendererUrl: string): void {
  if (!trustedWindow(window, rendererUrl) || event.sender !== window.webContents
    || event.senderFrame !== window.webContents.mainFrame) throw new Error('Invalid IPC sender')
}

export function registerIpcHandlers(connection: ConnectionController, getWindow: () => BrowserWindow | null,
  rendererUrl: string, auth?: AuthController): () => void {
  const handlers: Record<string, (...args: unknown[]) => unknown> = {
    [IPC_CHANNELS.getAppInfo]: (): AppInfo => ({ name: 'NihonQuiz', version: app.getVersion() }),
    [IPC_CHANNELS.connect]: () => auth ? auth.connect() : connection.connect(),
    [IPC_CHANNELS.disconnect]: () => auth ? auth.disconnect() : connection.disconnect(),
    [IPC_CHANNELS.getConnectionStatus]: () => connection.getConnectionStatus(),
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
  for (const [channel, handler] of Object.entries(handlers)) {
    ipcMain.handle(channel, (event, ...args: unknown[]) => {
      assertTrustedIpcSender(event, getWindow(), rendererUrl)
      const action = inputs.get(channel)
      if (!action) {
        if (args.length !== 0) throw new Error('Invalid IPC arguments')
        return handler()
      }
      const empty = action === 'LOGOUT' || action === 'GET_PROFILE'
      const input = empty && args.length === 0 ? {} : args[0]
      if (args.length > 1 || (!empty && args.length !== 1) || !requestChecks[action](input) || !record(input)) {
        return { ok: false, error: { code: 'INVALID_PAYLOAD', message: 'Thông tin tài khoản không hợp lệ.', details: {} } }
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
  let registered = true
  return () => {
    if (!registered) return
    registered = false
    unsubscribe()
    unsubscribeAuth?.()
    for (const channel of Object.keys(handlers)) ipcMain.removeHandler(channel)
  }
}
