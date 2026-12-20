import { contextBridge, ipcRenderer } from 'electron'
import { IPC_CHANNELS } from '@shared/channels'
import type { DesktopAPI } from '@shared/desktop'
import type { AuthState, ConnectionStatus } from '@shared/ipc'

export function createDesktopApi(): DesktopAPI {
  return {
    getAppInfo: () => ipcRenderer.invoke(IPC_CHANNELS.getAppInfo),
    connect: () => ipcRenderer.invoke(IPC_CHANNELS.connect),
    disconnect: () => ipcRenderer.invoke(IPC_CHANNELS.disconnect),
    getConnectionStatus: () => ipcRenderer.invoke(IPC_CHANNELS.getConnectionStatus),
    getConnectionSettings: () => ipcRenderer.invoke(IPC_CHANNELS.getConnectionSettings),
    saveAndConnect: input => ipcRenderer.invoke(IPC_CHANNELS.saveAndConnect, input),
    getAuthState: () => ipcRenderer.invoke(IPC_CHANNELS.getAuthState),
    register: input => ipcRenderer.invoke(IPC_CHANNELS.register, input),
    login: input => ipcRenderer.invoke(IPC_CHANNELS.login, input),
    logout: input => input === undefined ? ipcRenderer.invoke(IPC_CHANNELS.logout) : ipcRenderer.invoke(IPC_CHANNELS.logout, input),
    getProfile: input => input === undefined ? ipcRenderer.invoke(IPC_CHANNELS.getProfile) : ipcRenderer.invoke(IPC_CHANNELS.getProfile, input),
    updateProfile: input => ipcRenderer.invoke(IPC_CHANNELS.updateProfile, input),
    onAuthState: listener => {
      if (typeof listener !== 'function') throw new TypeError('Expected an auth state listener')
      const receive = (_event: Electron.IpcRendererEvent, state: AuthState): void => { listener(state) }
      ipcRenderer.on(IPC_CHANNELS.authStateChanged, receive)
      return () => { ipcRenderer.removeListener(IPC_CHANNELS.authStateChanged, receive) }
    },
    onConnectionStatus: listener => {
      if (typeof listener !== 'function') throw new TypeError('Expected a connection status listener')
      const receive = (_event: Electron.IpcRendererEvent, status: ConnectionStatus): void => { listener(status) }
      ipcRenderer.on(IPC_CHANNELS.connectionStatusChanged, receive)
      return () => { ipcRenderer.removeListener(IPC_CHANNELS.connectionStatusChanged, receive) }
    },
  }
}

contextBridge.exposeInMainWorld('desktop', createDesktopApi())
