const assert = require('node:assert/strict')
const fs = require('node:fs'), os = require('node:os'), path = require('node:path'), ts = require('typescript')
const { app, BrowserWindow } = require('electron')
const { pathToFileURL } = require('node:url')
const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'nihonquiz-history-ipc-'))
app.setPath('userData', path.join(directory, 'profile'))
app.on('window-all-closed', () => {})
const cache = new Map()
function load(file) {
  file = path.resolve(__dirname, '../src', file)
  if (cache.has(file)) return cache.get(file).exports
  const module = { exports: {} }; cache.set(file, module)
  const source = ts.transpileModule(fs.readFileSync(file, 'utf8'), { compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 } }).outputText
  const localRequire = name => name.startsWith('@shared/') ? load(`shared/${name.slice(8)}.ts`)
    : name.startsWith('.') ? load(path.resolve(path.dirname(file), `${name}.ts`)) : require(name)
  new Function('exports', 'require', 'module', source)(module.exports, localRequire, module); return module.exports
}
async function run() {
  const calls = [], listeners = new Set()
  let state = { status: 'authenticated', user: { id: 1, username: 'viet', display_name: 'Việt', role: 'user' } }
  let hold = false, release
  const payload = { items: [], limit: 20, offset: 0, has_more: false }
  const auth = { getAuthState: () => state, onAuthState(fn) { listeners.add(fn); return () => listeners.delete(fn) }, handleAuthenticatedRequestFailure() {} }
  const network = { state: 'connected', connectionGeneration: 1, async sendRequest(action, input) {
    calls.push({ action, input }); if (hold) await new Promise(resolve => { release = resolve }); return payload
  } }
  const setAuth = next => { state = next; for (const fn of listeners) fn(next) }
  const { HistoryController } = load('main/history/history-controller.ts')
  const history = new HistoryController(network, auth)
  const page = path.join(directory, 'probe.html'); fs.writeFileSync(page, '<!doctype html><title>History IPC test</title>')
  const options = { show: false, webPreferences: { preload: path.join(__dirname, '../out/preload/index.js'), contextIsolation: true, nodeIntegration: false, sandbox: true } }
  const window = new BrowserWindow(options)
  const cleanup = load('main/ipc/ipc-handlers.ts').registerIpcHandlers({ onConnectionStatus: () => () => {} }, () => window,
    pathToFileURL(page).href, undefined, undefined, undefined, history)
  let foreign
  try {
    await window.loadFile(page)
    assert.deepEqual(await window.webContents.executeJavaScript('window.desktop.listMyExams({status:"running",limit:1,offset:0})'), { ok: true, data: payload })
    assert.deepEqual(await window.webContents.executeJavaScript('window.desktop.getHistory({mode:"practice",limit:100,offset:0})'), { ok: true, data: payload })
    assert.deepEqual(calls.map(call => call.action), ['LIST_MY_EXAMS', 'GET_HISTORY'])
    assert.equal((await window.webContents.executeJavaScript('window.desktop.getHistory({limit:null})')).error.code, 'INVALID_PAYLOAD')
    assert.equal(calls.length, 2)
    assert.equal(await window.webContents.executeJavaScript('typeof window.require'), 'undefined')
    assert.equal(await window.webContents.executeJavaScript('typeof window.desktop.sendRequest'), 'undefined')
    foreign = new BrowserWindow(options); await foreign.loadFile(page)
    assert.match(await foreign.webContents.executeJavaScript('window.desktop.getHistory({}).then(()=>"unexpected",error=>error.message)'), /Invalid IPC sender/)
    hold = true
    const pending = window.webContents.executeJavaScript('window.desktop.getHistory({})')
    const deadline = Date.now() + 10000
    while (!release && Date.now() < deadline) await new Promise(resolve => setTimeout(resolve, 10))
    assert.equal(typeof release, 'function')
    setAuth({ status: 'unauthenticated', user: null }); release()
    assert.equal((await pending).error.code, 'CONNECTION_CLOSED')
    assert.equal((await window.webContents.executeJavaScript('window.desktop.getHistory({})')).error.code, 'AUTH_REQUIRED')
    assert.equal(calls.length, 3)
    console.log('T15.1 Electron → real Preload/IPC → HistoryController: fixed APIs, validation, foreign sender, stale auth and cleanup OK (mock transport; real C TLS coverage is in history-ui.integration.cjs)')
  } finally {
    foreign?.destroy(); window.destroy(); cleanup(); history.dispose(); assert.equal(listeners.size, 0)
  }
}
app.whenReady().then(run).then(() => app.quit(), error => { console.error(error); app.exit(1) })
app.once('quit', () => { try { fs.rmSync(directory, { recursive: true, force: true }) } catch {} })
