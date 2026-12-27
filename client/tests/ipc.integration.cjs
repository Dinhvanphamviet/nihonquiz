const assert = require('node:assert/strict')
const fs = require('node:fs')
const os = require('node:os')
const path = require('node:path')
const { pathToFileURL } = require('node:url')
const { createServer } = require('node:net')
const ts = require('typescript')
const { app, BrowserWindow } = require('electron')

const profileDirectory = fs.mkdtempSync(path.join(os.tmpdir(), 'nihonquiz-ipc-'))
app.setPath('userData', profileDirectory)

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

async function waitFor(window, expression) {
  const end = Date.now() + 20000
  while (Date.now() < end) {
    if (await window.webContents.executeJavaScript(expression)) return
    await new Promise(resolve => setTimeout(resolve, 25))
  }
  throw new Error(`UI condition timed out: ${expression}`)
}

async function run() {
  const { loadConnectionConfig } = load('main/config.ts')
  const { TcpClient } = load('main/network/tcp-client.ts')
  const { ConnectionController } = load('main/network/connection-controller.ts')
  const { registerIpcHandlers } = load('main/ipc/ipc-handlers.ts')
  let config = loadConnectionConfig(process.env, path.join(__dirname, '../.env'))
  assert.ok(config, 'Configure client/.env and run the C server before this test')
  const validConfig = config
  const rendererUrl = pathToFileURL(path.join(__dirname, '../out/renderer/index.html')).href
  const options = {
    show: false, width: 1180, height: 800,
    webPreferences: { preload: path.join(__dirname, '../out/preload/index.js'),
      contextIsolation: true, nodeIntegration: false, sandbox: true },
  }
  const window = new BrowserWindow(options), network = new TcpClient({ client_name: 'T06 integration', client_version: '1' })
  const connection = new ConnectionController(network, () => config)
  // Keep this suite focused on connection behavior; real auth UI has its own C/TLS suite.
  const auth = { connect: () => connection.connect(), disconnect: () => connection.disconnect(),
    getAuthState: () => ({ status: 'unauthenticated', user: null }), onAuthState: () => () => {} }
  const settings = { get: () => ({ host: config.host, port: config.port }), loadConfig: () => config,
    save: value => { config = { ...config, ...value } } }
  const cleanup = registerIpcHandlers(connection, () => window, rendererUrl, auth, settings)
  let foreign
  try {
    await window.loadURL(rendererUrl)
    await window.webContents.executeJavaScript(`document.querySelector('[aria-label="Mở Cài đặt"]').click()`)
    await waitFor(window, `document.querySelector('[role="status"]')?.textContent.includes('Chưa kết nối')`)
    assert.deepEqual(await window.webContents.executeJavaScript('Object.keys(window.desktop).sort()'),
      ['connect', 'disconnect', 'getAppInfo', 'getAuthState', 'getConnectionSettings', 'getConnectionStatus', 'getProfile', 'login',
        'logout', 'onAuthState', 'onConnectionStatus', 'register', 'saveAndConnect', 'updateProfile',
        'listTopics', 'listQuestionTypes', 'createRoom', 'listRooms', 'joinRoom', 'getRoom', 'listRoomMembers', 'leaveRoom', 'startRoom', 'closeRoom',
        'onRoomListUpdated', 'onRoomUpdated', 'onExamStarted', 'onExamClosed', 'listBankTopics', 'getBankTypeCatalog', 'listBankQuestions', 'getBankQuestion', 'createBankQuestion', 'updateBankQuestion', 'setBankQuestionActive', 'listBankAssets', 'uploadBankAsset', 'previewBankAsset', 'cancelBankUpload', 'onBankUploadProgress', 'listMyExams', 'getHistory',
        'startPractice', 'getExam', 'getExamSection', 'getExamAnswers', 'updateAnswer', 'clearAnswer', 'submitExam', 'getRoomResults', 'downloadAsset', 'onAttemptUpdated', 'onAttemptSubmitted', 'onSectionChanged'].sort())
    assert.equal(await window.webContents.executeJavaScript('typeof window.require'), 'undefined')
    assert.equal(await window.webContents.executeJavaScript('typeof window.process'), 'undefined')
    assert.equal((await window.webContents.executeJavaScript('window.desktop.getAppInfo()')).name, 'NihonQuiz')
    await window.webContents.executeJavaScript(`
      globalThis.connectionEvents = [];
      globalThis.offConnection = window.desktop.onConnectionStatus((...args) => connectionEvents.push(args));
      Array.from(document.querySelectorAll('[role="dialog"] button')).find(node => node.textContent.trim() === 'Lưu và kết nối').click();
    `)
    await waitFor(window, `document.querySelector('[role="status"]')?.textContent.includes('Đã kết nối')`)
    assert.equal(network.state, 'connected')
    assert.deepEqual(await network.sendRequest('PING', {}), {})
    assert.equal((await window.webContents.executeJavaScript('window.desktop.getAuthState()')).status, 'unauthenticated')
    const events = await window.webContents.executeJavaScript('connectionEvents')
    assert.deepEqual(events.map(args => args[0].state), ['connecting', 'connected'])
    assert.equal(events.every(args => args.length === 1), true)
    await window.webContents.executeJavaScript('offConnection(); offConnection();')
    await window.webContents.executeJavaScript(`Array.from(document.querySelectorAll('[role="dialog"] button')).find(node => node.textContent.trim() === 'Ngắt kết nối').click()`)
    await waitFor(window, `document.querySelector('[role="status"]')?.textContent.includes('Chưa kết nối')`)
    assert.equal((await window.webContents.executeJavaScript('connectionEvents')).length, 2)
    const results = await window.webContents.executeJavaScript('Promise.all([window.desktop.connect(), window.desktop.connect()])')
    assert.equal(results.every(result => result.ok), true)
    const readStatus = connection.getConnectionStatus.bind(connection)
    let failInitialRead = true
    connection.getConnectionStatus = () => {
      if (failInitialRead) { failInitialRead = false; throw new Error('Simulated initial status read failure') }
      return readStatus()
    }
    window.webContents.reload()
    await new Promise(resolve => window.webContents.once('did-finish-load', resolve))
    await window.webContents.executeJavaScript(`document.querySelector('[aria-label="Mở Cài đặt"]').click()`)
    await waitFor(window, `document.querySelector('[data-sonner-toast][data-type="error"]')?.textContent.includes('Không thể kiểm tra kết nối')`)
    assert.equal(network.state, 'connected')
    await window.webContents.executeJavaScript(`
      globalThis.recoveryEvents = [];
      globalThis.offRecovery = window.desktop.onConnectionStatus(status => recoveryEvents.push(status));
      Array.from(document.querySelectorAll('[role="dialog"] button')).find(node => node.textContent.trim() === 'Lưu và kết nối').click();
    `)
    await waitFor(window, `document.querySelector('[role="status"]')?.textContent.includes('Đã kết nối')`)
    assert.deepEqual(await window.webContents.executeJavaScript('recoveryEvents'), [])
    await window.webContents.executeJavaScript('offRecovery()')
    assert.equal(await window.webContents.executeJavaScript(`document.querySelector('[role="alert"]') === null`), true)
    connection.getConnectionStatus = readStatus
    foreign = new BrowserWindow(options)
    await foreign.loadURL(rendererUrl)
    assert.equal(await foreign.webContents.executeJavaScript(`window.desktop.getConnectionStatus().then(() => false, () => true)`), true)
    // Kết nối thành công đã tự đóng cài đặt; mở lại trước khi kiểm tra lỗi kết nối.
    await window.webContents.executeJavaScript(`document.querySelector('[aria-label="Mở Cài đặt"]').click()`)
    await waitFor(window, `!!document.getElementById('connection-port')`)
    await window.webContents.executeJavaScript('window.desktop.disconnect()')
    const probe = createServer()
    await new Promise((resolve, reject) => { probe.once('error', reject); probe.listen(0, '127.0.0.1', resolve) })
    const closedPort = probe.address().port
    await new Promise((resolve, reject) => probe.close(error => error ? reject(error) : resolve()))
    config = { ...validConfig, host: '127.0.0.1', port: closedPort }
    const refused = await window.webContents.executeJavaScript('window.desktop.connect()')
    assert.equal(refused.error.code, 'CONNECTION_ERROR')
    await waitFor(window, `document.querySelector('[data-sonner-toast][data-type="error"]')?.textContent.includes('kiểm tra mạng')`)
    assert.doesNotMatch(await window.webContents.executeJavaScript(`document.querySelector('[data-sonner-toast][data-type="error"]').textContent`), /chứng chỉ/)
    config = { ...validConfig, serverName: 'wrong.nihonquiz.invalid' }
    const failure = await window.webContents.executeJavaScript('window.desktop.connect()')
    assert.equal(failure.error.code, 'TLS_ERROR')
    await waitFor(window, `document.querySelector('[data-sonner-toast][data-type="error"]')?.textContent.includes('xác minh máy chủ')`)
    config = validConfig
    await window.webContents.executeJavaScript(`Array.from(document.querySelectorAll('[role="dialog"] button')).find(node => node.textContent.trim() === 'Lưu và kết nối').click()`)
    await waitFor(window, `document.querySelector('[role="status"]')?.textContent.includes('Đã kết nối')`)
    if (process.env.NIHONQUIZ_IPC_SCREENSHOT) {
      fs.writeFileSync(process.env.NIHONQUIZ_IPC_SCREENSHOT, (await window.webContents.capturePage()).toPNG())
    }
    network.handleTransportFailure(new Error('private transport details'))
    await waitFor(window, `document.querySelector('[role="status"]')?.textContent.includes('Chưa kết nối')`)
    assert.doesNotMatch(await window.webContents.executeJavaScript('document.body.textContent'), /private transport details/)
    console.log('T06 Renderer → sandboxed Preload → trusted IPC → Main → C: TLS/HELLO, UI buttons, events/unsubscribe, recovery from failed initial read without a new event, foreign sender, connection refusal vs TLS failure/retry and network loss OK')
  } finally {
    cleanup(); connection.dispose(); network.dispose()
    foreign?.destroy(); window.destroy()
  }
}

app.whenReady().then(run).then(() => app.quit(), error => {
  console.error('T06 Electron IPC integration failed:', error.name, error.message)
  app.exit(1)
})

app.once('quit', () => {
  if (profileDirectory.startsWith(path.join(os.tmpdir(), 'nihonquiz-ipc-'))) {
    try { fs.rmSync(profileDirectory, { recursive: true, force: true }) } catch { /* Chromium can retain temporary cache files on Windows. */ }
  }
})
