import { join } from 'node:path'
import { pathToFileURL } from 'node:url'
import { app, BrowserWindow, Menu, safeStorage } from 'electron'
import { registerIpcHandlers } from './ipc/handlers'
import { ConnectionSettingsStore } from './connection-settings'
import { TcpClient } from './network/tcp-client'
import { ConnectionController } from './network/connection'
import { AuthController } from './auth/controller'
import { SessionStore } from './auth/session-store'
import { RoomsController } from './rooms/controller'
import { BankController } from './bank/controller'
import { HistoryController } from './history/controller'

let network: TcpClient | undefined
let connection: ConnectionController | undefined
let auth: AuthController | undefined
let rooms: RoomsController | undefined
let history: HistoryController | undefined
let bank: BankController | undefined
let mainWindow: BrowserWindow | null = null
let unregisterIpc: (() => void) | undefined
let shuttingDown = false

async function createWindow(rendererUrl: string): Promise<void> {
  const window = new BrowserWindow({
    width: 1180, height: 800, minWidth: 900, minHeight: 650,
    title: 'NihonQuiz', backgroundColor: '#f7f7f5', show: false,
    webPreferences: {
      preload: join(__dirname, '../preload/index.js'),
      contextIsolation: true, nodeIntegration: false, sandbox: true,
    },
  })
  mainWindow = window
  window.once('closed', () => { if (mainWindow === window) mainWindow = null })
  window.once('ready-to-show', () => window.show())
  window.webContents.setWindowOpenHandler(() => ({ action: 'deny' }))
  window.webContents.on('will-navigate', (event) => event.preventDefault())
  await window.loadURL(rendererUrl)
}

app.whenReady().then(async () => {
  Menu.setApplicationMenu(null)
  const rendererUrl = !app.isPackaged && process.env.ELECTRON_RENDERER_URL
    ? new URL(process.env.ELECTRON_RENDERER_URL).href
    : pathToFileURL(join(__dirname, '../renderer/index.html')).href
  network = new TcpClient({ client_name: 'NihonQuiz', client_version: app.getVersion() })
  const settings = new ConnectionSettingsStore(join(app.getPath('userData'), 'connection-settings.json'),
    join(app.isPackaged ? app.getPath('userData') : app.getAppPath(), '.env'))
  connection = new ConnectionController(network, () => settings.loadConfig())
  auth = new AuthController(network, connection, new SessionStore(join(app.getPath('userData'), 'sessions'), safeStorage))
  rooms = new RoomsController(network, auth)
  history = new HistoryController(network, auth)
  bank = new BankController(network, auth)
  unregisterIpc = registerIpcHandlers(connection, () => mainWindow, rendererUrl, auth, settings, rooms, history, bank)
  await createWindow(rendererUrl)
  if (shuttingDown) return
  app.on('activate', () => {
    if (BrowserWindow.getAllWindows().length === 0) {
      void createWindow(rendererUrl).catch(console.error)
    }
  })
}).catch((error: unknown) => {
  console.error(error)
  app.quit()
})

app.on('window-all-closed', () => {
  if (process.platform !== 'darwin') app.quit()
})

app.on('before-quit', () => {
  shuttingDown = true
  unregisterIpc?.()
  rooms?.dispose()
  history?.dispose(); bank?.dispose()
  auth?.dispose()
  connection?.dispose()
  network?.dispose()
})
