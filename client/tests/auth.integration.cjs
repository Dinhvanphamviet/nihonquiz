const assert = require('node:assert/strict')
const fs = require('node:fs')
const os = require('node:os')
const path = require('node:path')
const { pathToFileURL } = require('node:url')
const { performance } = require('node:perf_hooks')
const { rootCertificates } = require('node:tls')
const ts = require('typescript')
const { app, BrowserWindow, safeStorage } = require('electron')

const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'nihonquiz-t08-electron-'))
app.setPath('userData', directory)
const modules = new Map()
function load(file) {
  file = path.resolve(__dirname, '../src', file)
  if (modules.has(file)) return modules.get(file).exports
  const module = { exports: {} }; modules.set(file, module)
  const source = ts.transpileModule(fs.readFileSync(file, 'utf8'), {
    compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 },
  }).outputText
  const localRequire = name => name.startsWith('@shared/') ? load(`shared/${name.slice(8)}.ts`)
    : name.startsWith('.') ? load(path.resolve(path.dirname(file), `${name}.ts`)) : require(name)
  new Function('exports', 'require', 'module', source)(module.exports, localRequire, module)
  return module.exports
}

async function run() {
  const { AuthController } = load('main/auth/auth-controller.ts')
  const { SessionStore, serverIdentity } = load('main/auth/session-store.ts')
  const { ConnectionController } = load('main/network/connection-controller.ts')
  const { registerIpcHandlers } = load('main/ipc/ipc-handlers.ts')
  const config = { host: 'localhost', port: 8443, serverName: 'localhost', ca: Buffer.from(rootCertificates[0]) }
  const credentials = { resume_token: 'b'.repeat(64), expires_at: 87400 }
  const user = { id: 1, username: 'viet', display_name: 'Việt', role: 'user' }
  const listeners = new Set(), requests = []
  const network = {
    state: 'disconnected', connectionGeneration: 0, serverTime: 1000,
    subscribeStatus(listener) { listeners.add(listener); return () => listeners.delete(listener) },
    subscribeEvent() { return () => {} },
    async connectTransport() {
      ++this.connectionGeneration; this.state = 'connected'
      for (const listener of [...listeners]) listener(this.state)
      return {}
    },
    disconnectTransport() {
      ++this.connectionGeneration; this.state = 'disconnected'
      for (const listener of [...listeners]) listener(this.state)
    },
    async sendRequest(action, payload) {
      requests.push({ action, payload })
      if (action === 'LOGIN') return { user: { ...user, private_field: 'secret' }, session: credentials }
      if (action === 'RESUME_SESSION') return { user, session: { expires_at: credentials.expires_at } }
      return action === 'LOGOUT' ? {} : { user }
    },
  }
  const storeDirectory = path.join(directory, 'sessions')
  const store = new SessionStore(storeDirectory, safeStorage)
  const connection = new ConnectionController(network, () => config)
  const auth = new AuthController(network, connection, store)
  const rendererUrl = pathToFileURL(path.join(__dirname, '../out/renderer/index.html')).href
  const window = new BrowserWindow({ show: false, webPreferences: {
    preload: path.join(__dirname, '../out/preload/index.js'), contextIsolation: true, nodeIntegration: false, sandbox: true,
  } })
  const cleanup = registerIpcHandlers(connection, () => window, rendererUrl, auth)
  try {
    await window.loadURL(rendererUrl)
    await window.webContents.executeJavaScript(`globalThis.authEvents = []; globalThis.offAuth = window.desktop.onAuthState(s => authEvents.push(s)); void 0`)
    assert.equal((await window.webContents.executeJavaScript('window.desktop.connect()')).ok, true)
    const initialDeadline = performance.now() + 3000
    while (auth.getAuthState().status === 'restoring' && performance.now() < initialDeadline) {
      await new Promise(resolve => setTimeout(resolve, 10))
    }
    const registered = await window.webContents.executeJavaScript(`window.desktop.register({username:'viet',display_name:'Việt',password:'password123!'})`)
    assert.deepEqual(registered, { ok: true, data: user })
    assert.equal(auth.getAuthState().status, 'unauthenticated')
    const result = await window.webContents.executeJavaScript(`window.desktop.login({username:'viet',password:'password123!'})`)
    assert.deepEqual(result, { ok: true, data: user })
    const state = await window.webContents.executeJavaScript('window.desktop.getAuthState()')
    assert.deepEqual(state, { status: 'authenticated', user })
    assert.doesNotMatch(JSON.stringify([result, state, await window.webContents.executeJavaScript('authEvents')]), /resume_token|expires_at|secret|password/)
    const identity = serverIdentity(config), file = path.join(storeDirectory, `${identity}.bin`)
    if (process.platform === 'win32' && await safeStorage.isAsyncEncryptionAvailable()) assert.equal(fs.existsSync(file), true)
    if (fs.existsSync(file)) {
      assert.doesNotMatch(fs.readFileSync(file).toString(), new RegExp(credentials.resume_token))
      assert.deepEqual(await new SessionStore(storeDirectory, safeStorage).loadSessionCredentials(identity), credentials)
    }
    await window.webContents.executeJavaScript('window.desktop.disconnect()')
    await window.webContents.executeJavaScript('window.desktop.connect()')
    const deadline = performance.now() + 3000
    while (auth.getAuthState().status !== 'authenticated' && performance.now() < deadline) {
      await new Promise(resolve => setTimeout(resolve, 10))
    }
    assert.equal(auth.getAuthState().status, 'authenticated')
    assert.equal(requests.filter(request => request.action === 'LOGIN').length, 1)
    assert.equal(requests.filter(request => request.action === 'RESUME_SESSION').length, 1)
    assert.equal((await window.webContents.executeJavaScript('window.desktop.logout()')).ok, true)
    assert.equal(fs.existsSync(file), false)
    assert.equal(await window.webContents.executeJavaScript(`typeof window.desktop.resumeSession`), 'undefined')
    await window.webContents.executeJavaScript('offAuth(); offAuth()')
    console.log('T08 Electron: native trusted IPC, sandboxed Preload, account DTOs without token, safeStorage round trip, resume and logout OK (fake network; not C auth integration)')
  } finally {
    cleanup(); auth.dispose(); await store.dispose(); connection.dispose(); window.destroy()
  }
}

app.once('quit', () => {
  try { fs.rmSync(directory, { recursive: true, force: true }) } catch { /* Windows may still hold Chromium profile files. */ }
})
app.whenReady().then(run).then(() => app.quit(), error => {
  console.error('T08 native IPC integration failed:', error.name,
    String(error.message).replace(/[a-f0-9]{64}/g, '[redacted]').replaceAll('password123!', '[redacted]'))
  app.exit(1)
})
