import { join } from 'node:path'
import { app, BrowserWindow, Menu } from 'electron'
import { registerIpcHandlers } from './ipc/handlers'
import { loadConnectionConfig } from './config'
import { TcpClient } from './network/tcp-client'
import { RequestError } from './network/request'
import { ERROR_CODES } from '../shared/errors'

let network: TcpClient | undefined
let shuttingDown = false
const networkLogCodes = new Set<string>([...ERROR_CODES, 'CONFIGURATION_ERROR', 'TLS_ERROR', 'CONNECT_TIMEOUT',
  'CONNECTION_ERROR', 'CONNECTION_CLOSED', 'REQUEST_TIMEOUT', 'FRAME_TIMEOUT', 'PROTOCOL_ERROR', 'QUEUE_OVERFLOW', 'REQUEST_LIMIT'])

async function createWindow(): Promise<void> {
  const window = new BrowserWindow({
    width: 1180, height: 800, minWidth: 900, minHeight: 650,
    title: 'NihonQuiz', backgroundColor: '#f7f7f5', show: false,
    webPreferences: {
      preload: join(__dirname, '../preload/index.js'),
      contextIsolation: true, nodeIntegration: false, sandbox: true,
    },
  })
  window.once('ready-to-show', () => window.show())
  window.webContents.setWindowOpenHandler(() => ({ action: 'deny' }))
  window.webContents.on('will-navigate', (event) => event.preventDefault())
  if (!app.isPackaged && process.env.ELECTRON_RENDERER_URL) {
    await window.loadURL(process.env.ELECTRON_RENDERER_URL)
  } else {
    await window.loadFile(join(__dirname, '../renderer/index.html'))
  }
}

app.whenReady().then(async () => {
  Menu.setApplicationMenu(null)
  registerIpcHandlers()
  await createWindow()
  if (shuttingDown) return
  network = new TcpClient({ client_name: 'NihonQuiz', client_version: app.getVersion() })
  const reportFailure = (error: unknown): void => {
    if (!shuttingDown) console.error('Client network:', error instanceof RequestError && networkLogCodes.has(error.code) ? error.code : 'CONNECTION_ERROR')
  }
  try {
    const config = loadConnectionConfig(process.env, join(app.isPackaged ? app.getPath('userData') : app.getAppPath(), '.env'))
    if (config) {
      void network.connectTransport(config).then(async () => {
        await network!.sendRequest('PING', {})
        console.info('Client network: HELLO/PING ready')
      }).catch(reportFailure)
    }
  } catch (error) { reportFailure(error) }
  app.on('activate', () => {
    if (BrowserWindow.getAllWindows().length === 0) {
      void createWindow().catch(console.error)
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
  network?.dispose()
})
