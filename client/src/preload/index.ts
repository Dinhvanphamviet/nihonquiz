import { contextBridge, ipcRenderer } from 'electron'
import { IPC_CHANNELS } from '@shared/channels'
import type { DesktopAPI } from '@shared/desktop'
import type { ConnectionStatus } from '@shared/ipc'

export function createDesktopApi(): DesktopAPI {
  return {
    getAppInfo: () => ipcRenderer.invoke(IPC_CHANNELS.getAppInfo),
    connect: () => ipcRenderer.invoke(IPC_CHANNELS.connect),
    disconnect: () => ipcRenderer.invoke(IPC_CHANNELS.disconnect),
    getConnectionStatus: () => ipcRenderer.invoke(IPC_CHANNELS.getConnectionStatus),
    onConnectionStatus: listener => {
      if (typeof listener !== 'function') throw new TypeError('Expected a connection status listener')
      const receive = (_event: Electron.IpcRendererEvent, status: ConnectionStatus): void => { listener(status) }
      ipcRenderer.on(IPC_CHANNELS.connectionStatusChanged, receive)
      return () => { ipcRenderer.removeListener(IPC_CHANNELS.connectionStatusChanged, receive) }
    },
  }
}

contextBridge.exposeInMainWorld('desktop', createDesktopApi())
