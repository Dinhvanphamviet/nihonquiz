import { app, BrowserWindow, ipcMain } from 'electron'
import type { IpcMainInvokeEvent } from 'electron'
import { IPC_CHANNELS } from '@shared/channels'
import type { AppInfo } from '@shared/desktop'

import type { ConnectionController } from '../network/connection'

function trustedWindow(window: BrowserWindow | null, rendererUrl: string): window is BrowserWindow {
  return !!window && !window.isDestroyed() && !window.webContents.isDestroyed()
    && window.webContents.mainFrame.url === rendererUrl
}

export function assertTrustedIpcSender(event: IpcMainInvokeEvent, window: BrowserWindow | null, rendererUrl: string): void {
  if (!trustedWindow(window, rendererUrl) || event.sender !== window.webContents
    || event.senderFrame !== window.webContents.mainFrame) throw new Error('Invalid IPC sender')
}

export function registerIpcHandlers(connection: ConnectionController, getWindow: () => BrowserWindow | null,
  rendererUrl: string): () => void {
  const handlers = {
    [IPC_CHANNELS.getAppInfo]: (): AppInfo => ({ name: 'NihonQuiz', version: app.getVersion() }),
    [IPC_CHANNELS.connect]: () => connection.connect(),
    [IPC_CHANNELS.disconnect]: () => connection.disconnect(),
    [IPC_CHANNELS.getConnectionStatus]: () => connection.getConnectionStatus(),
  }
  for (const [channel, handler] of Object.entries(handlers)) {
    ipcMain.handle(channel, (event, ...args: unknown[]) => {
      assertTrustedIpcSender(event, getWindow(), rendererUrl)
      if (args.length !== 0) throw new Error('Invalid IPC arguments')
      return handler()
    })
  }
  const unsubscribe = connection.onConnectionStatus(status => {
    const window = getWindow()
    if (trustedWindow(window, rendererUrl)) {
      try { window.webContents.send(IPC_CHANNELS.connectionStatusChanged, status) } catch { /* Window may close during delivery. */ }
    }
  })
  let registered = true
  return () => {
    if (!registered) return
    registered = false
    unsubscribe()
    for (const channel of Object.keys(handlers)) ipcMain.removeHandler(channel)
  }
}
