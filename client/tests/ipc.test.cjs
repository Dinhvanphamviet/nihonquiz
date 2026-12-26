const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')
const ts = require('typescript')
const { EventEmitter } = require('node:events')
const { test } = require('node:test')

function loader(mocks = {}) {
  const modules = new Map()
  return function load(file) {
    file = path.resolve(__dirname, '../src', file)
    if (modules.has(file)) return modules.get(file).exports
    const module = { exports: {} }; modules.set(file, module)
    const source = ts.transpileModule(fs.readFileSync(file, 'utf8'), {
      compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 },
    }).outputText
    const localRequire = name => {
      if (Object.hasOwn(mocks, name)) return mocks[name]
      if (name.startsWith('@shared/')) return load(`shared/${name.slice(8)}.ts`)
      if (name.startsWith('.')) return load(path.resolve(path.dirname(file), `${name}.ts`))
      return require(name)
    }
    new Function('exports', 'require', 'module', source)(module.exports, localRequire, module)
    return module.exports
  }
}

function setup(t, config = () => ({ host: 'private-host', ca: Buffer.from('private-ca') })) {
  const load = loader()
  const { ConnectionController } = load('main/network/connection-controller.ts')
  const { RequestError } = load('main/network/request-broker.ts')
  const listeners = new Set(), opens = []
  let closed = 0
  const emit = (state, error) => { for (const listener of [...listeners]) listener(state, error) }
  const network = {
    subscribeStatus(listener) { listeners.add(listener); return () => listeners.delete(listener) },
    connectTransport() {
      return new Promise((resolve, reject) => { opens.push({ resolve, reject }); emit('connecting') })
    },
    disconnectTransport() { ++closed; emit('disconnected', new RequestError('CONNECTION_CLOSED', 'private-reason')) },
  }
  const controller = new ConnectionController(network, config)
  t.after(() => controller.dispose())
  const succeed = (index = opens.length - 1) => { emit('connected'); opens[index].resolve({}) }
  return { controller, opens, emit, succeed, listeners, RequestError, load, closed: () => closed }
}

test('one opening is shared, status snapshots are independent, connected connect is idempotent', async t => {
  const env = setup(t), events = []
  env.controller.onConnectionStatus(status => events.push(status))
  const first = env.controller.connect(), second = env.controller.connect()
  assert.equal(first, second)
  await Promise.resolve()
  assert.equal(env.opens.length, 1)
  assert.equal(env.controller.getConnectionStatus().state, 'connecting')
  env.succeed()
  assert.deepEqual(await first, { ok: true, data: { state: 'connected', message: null } })
  const snapshot = env.controller.getConnectionStatus(); snapshot.state = 'disconnected'
  assert.equal((await env.controller.connect()).data.state, 'connected')
  assert.equal(env.opens.length, 1)
  assert.deepEqual(events.map(item => item.state), ['connecting', 'connected'])
})

test('missing or invalid configuration produces a sanitized DTO and permits retry with fresh config', async t => {
  let mode = 'missing', reads = 0
  const env = setup(t, () => {
    ++reads
    if (mode === 'missing') return null
    if (mode === 'invalid') throw new Error('secret path and CA')
    return {}
  })
  let result = await env.controller.connect()
  assert.equal(result.ok, false); assert.equal(result.error.code, 'CONFIGURATION_ERROR')
  mode = 'invalid'; result = await env.controller.connect()
  assert.equal(result.error.code, 'CONNECTION_ERROR')
  assert.doesNotMatch(JSON.stringify(result), /secret|private|stack/)
  mode = 'valid'; const retry = env.controller.connect(); await Promise.resolve(); env.succeed()
  assert.equal((await retry).ok, true); assert.equal(reads, 3)
})

test('transport errors use fixed public messages, never library details, tokens or request metadata', async t => {
  const env = setup(t)
  const opening = env.controller.connect(); await Promise.resolve()
  const error = new env.RequestError('TLS_ERROR', 'secret-token', true,
    { requestId: 'private-id', action: 'LOGIN', generation: 1 }, { certificate: 'private-ca' })
  env.emit('disconnected', error); env.opens[0].reject(error)
  const result = await opening
  assert.equal(result.error.code, 'TLS_ERROR'); assert.deepEqual(result.error.details, {})
  assert.doesNotMatch(JSON.stringify([result, env.controller.getConnectionStatus()]), /secret|private|requestId|outcomeUnknown/)
  const retry = env.controller.connect(); await Promise.resolve(); env.succeed(); await retry
  env.emit('disconnected', new env.RequestError('FRAME_TIMEOUT', 'private-reason'))
  assert.match(env.controller.getConnectionStatus().message, /gián đoạn/)
})

test('connection and TLS failures keep distinct safe IPC messages and permit retry', async t => {
  const env = setup(t)
  for (const [code, expectedText] of [['CONNECTION_ERROR', /kiểm tra mạng/], ['TLS_ERROR', /xác minh máy chủ/],
    ['CONNECT_TIMEOUT', /thời gian chờ/]]) {
    const opening = env.controller.connect(); await Promise.resolve()
    const error = new env.RequestError(code, 'private host certificate details')
    env.emit('disconnected', error); env.opens.at(-1).reject(error)
    const result = await opening
    assert.equal(result.ok, false); assert.equal(result.error.code, code)
    assert.match(result.error.message, expectedText)
    assert.equal(env.controller.getConnectionStatus().message, result.error.message)
    assert.doesNotMatch(JSON.stringify(result), /private|certificate details/)
  }
  const retry = env.controller.connect(); await Promise.resolve(); env.succeed()
  assert.equal((await retry).ok, true); assert.equal(env.controller.getConnectionStatus().message, null)
})

test('reconnecting retains the latest connection failure until a new attempt starts', async t => {
  const env = setup(t)
  const opening = env.controller.connect(); await Promise.resolve()
  const failure = new env.RequestError('CONNECTION_ERROR', 'private detail')
  env.emit('disconnected', failure); env.opens[0].reject(failure); await opening
  const message = env.controller.getConnectionStatus().message
  env.controller.setReconnecting()
  assert.deepEqual(env.controller.getConnectionStatus(), { state: 'reconnecting', message })
  const retry = env.controller.connect(); await Promise.resolve(); env.succeed(); await retry
  assert.deepEqual(env.controller.getConnectionStatus(), { state: 'connected', message: null })
})

test('disconnect during opening and a new connect cannot be overwritten by the old completion', async t => {
  const env = setup(t)
  const old = env.controller.connect(); await Promise.resolve()
  assert.equal(env.controller.disconnect().data.message, null)
  const current = env.controller.connect(); await Promise.resolve()
  env.succeed(1); assert.equal((await current).ok, true)
  env.opens[0].reject(new env.RequestError('TLS_ERROR', 'stale'))
  assert.equal((await old).ok, false)
  assert.deepEqual(env.controller.getConnectionStatus(), { state: 'connected', message: null })
  env.controller.disconnect(); env.controller.disconnect()
  assert.equal(env.controller.getConnectionStatus().message, null)
})

test('cancel before the connect microtask avoids opening a socket; observers clean up and cannot break delivery', async t => {
  const env = setup(t), observed = []
  const off = env.controller.onConnectionStatus(status => observed.push(status.state))
  env.controller.onConnectionStatus(() => { throw new Error('observer') })
  const opening = env.controller.connect(); env.controller.disconnect()
  assert.equal((await opening).ok, false); assert.equal(env.opens.length, 0)
  off(); off()
  const retry = env.controller.connect(); await Promise.resolve(); env.succeed(); await retry
  assert.deepEqual(observed, ['connecting', 'disconnected'])
  env.controller.dispose(); assert.equal(env.listeners.size, 0)
  assert.equal((await env.controller.connect()).ok, false)
})

function ipcSetup(t) {
  const env = setup(t), handlers = new Map(), sends = []
  const frame = { url: 'file:///app/index.html' }
  const webContents = { mainFrame: frame, isDestroyed: () => false, send: (...args) => sends.push(args) }
  const window = { isDestroyed: () => false, webContents }
  let currentWindow = window
  const ipcMain = {
    handle(channel, handler) { assert.equal(handlers.has(channel), false); handlers.set(channel, handler) },
    removeHandler(channel) { handlers.delete(channel) },
  }
  const load = loader({ electron: { app: { getVersion: () => 'test' }, ipcMain } })
  const { registerIpcHandlers } = load('main/ipc/ipc-handlers.ts')
  const cleanup = registerIpcHandlers(env.controller, () => currentWindow, frame.url)
  t.after(cleanup)
  return { ...env, handlers, sends, frame, webContents, window,
    setWindow: next => { currentWindow = next }, cleanup,
    event: { sender: webContents, senderFrame: frame } }
}

test('hash routes keep trusted IPC and event delivery; other documents, queries and frames remain forbidden', t => {
  const env = ipcSetup(t), read = env.handlers.get('connection:get-status')
  for (const route of ['#/login', '#/register', '#/app', '#/app/history']) {
    env.frame.url = `file:///app/index.html${route}`
    assert.deepEqual(read(env.event), env.controller.getConnectionStatus())
    env.emit('connecting')
    assert.equal(env.sends.at(-1)[0], 'connection:status-changed')
  }
  for (const url of ['file:///app/other.html#/app', 'file:///app/index.html?untrusted=1#/app',
    'https://untrusted.invalid/index.html#/app', 'not a URL']) {
    env.frame.url = url
    assert.throws(() => read(env.event), /Invalid IPC sender/)
    const count = env.sends.length; env.emit('disconnected'); assert.equal(env.sends.length, count)
  }
  env.frame.url = 'file:///app/index.html#/login'
  assert.throws(() => read({ sender: {}, senderFrame: env.frame }), /Invalid IPC sender/)
  assert.throws(() => read({ sender: env.webContents, senderFrame: { url: env.frame.url } }), /Invalid IPC sender/)
})

test('all IPC handlers reject foreign windows, subframes, missing/destroyed windows and unexpected documents', t => {
  const env = ipcSetup(t)
  assert.equal(env.handlers.size, 6)
  for (const [channel, handler] of env.handlers) {
    assert.throws(() => handler({ sender: {}, senderFrame: env.frame }), /Invalid IPC sender/)
    assert.throws(() => handler({ sender: env.webContents, senderFrame: { url: env.frame.url } }), /Invalid IPC sender/)
    env.setWindow(null); assert.throws(() => handler(env.event), /Invalid IPC sender/)
    env.setWindow(env.window); env.frame.url = 'https://untrusted.invalid/'
    assert.throws(() => handler(env.event), /Invalid IPC sender/)
    env.frame.url = 'file:///app/index.html'; env.window.isDestroyed = () => true
    assert.throws(() => handler(env.event), /Invalid IPC sender/)
    env.window.isDestroyed = () => false; env.webContents.isDestroyed = () => true
    assert.throws(() => handler(env.event), /Invalid IPC sender/)
    env.webContents.isDestroyed = () => false
    if (channel !== 'connection:save-and-connect') assert.throws(() => handler(env.event, { token: 'private', host: 'untrusted' }), /Invalid IPC arguments/)
  }
  assert.equal(env.opens.length, 0)
})

test('IPC returns real results, only broadcasts to the trusted live window, and releases handlers/listeners', async t => {
  const env = ipcSetup(t)
  assert.deepEqual(env.handlers.get('app:get-info')(env.event), { name: 'NihonQuiz', version: 'test' })
  assert.deepEqual(env.handlers.get('connection:get-status')(env.event), { state: 'disconnected', message: null })
  const opening = env.handlers.get('connection:connect')(env.event); await Promise.resolve(); env.succeed()
  assert.equal((await opening).ok, true)
  assert.deepEqual(env.sends.map(([, status]) => status.state), ['connecting', 'connected'])
  env.setWindow(null); env.emit('disconnected', new env.RequestError('CONNECTION_ERROR', 'private'))
  assert.equal(env.sends.length, 2)
  env.setWindow(env.window)
  assert.deepEqual(env.handlers.get('connection:disconnect')(env.event), { ok: true, data: { state: 'disconnected', message: null } })
  env.cleanup(); assert.equal(env.handlers.size, 0)
  const count = env.sends.length; env.emit('connected'); assert.equal(env.sends.length, count)
})

test('preload exposes implemented connection/auth APIs, strips IPC events and supports independent idempotent unsubscribe', async () => {
  const ipcRenderer = new EventEmitter(), calls = [], exposed = []
  ipcRenderer.invoke = async (...args) => { calls.push(args); return { state: 'connected', message: null } }
  const load = loader({ electron: { ipcRenderer, contextBridge: { exposeInMainWorld: (...args) => exposed.push(args) } } })
  load('preload/index.ts')
  assert.equal(exposed[0][0], 'desktop')
  const api = exposed[0][1]
  assert.deepEqual(Object.keys(api).sort(), ['connect', 'disconnect', 'getAppInfo', 'getAuthState', 'getConnectionSettings', 'getConnectionStatus',
    'getProfile', 'login', 'logout', 'onAuthState', 'onConnectionStatus', 'register', 'saveAndConnect', 'updateProfile',
    ...Object.keys(load('shared/channels.ts').ROOM_METHODS), ...Object.keys(load('shared/channels.ts').HISTORY_METHODS),
    ...Object.keys(load('shared/channels.ts').EXAM_METHODS), 'onSectionChanged', 'onAttemptUpdated', 'onAttemptSubmitted', 'downloadAsset',
    'onRoomListUpdated', 'onRoomUpdated', 'onExamStarted', 'onExamClosed', 'listBankTopics', 'getBankTypeCatalog', 'listBankQuestions', 'getBankQuestion', 'createBankQuestion', 'updateBankQuestion', 'setBankQuestionActive', 'listBankAssets', 'uploadBankAsset', 'previewBankAsset', 'cancelBankUpload', 'onBankUploadProgress'].sort())
  await api.connect({ token: 'secret', host: 'untrusted' }); await api.disconnect(); await api.getAppInfo(); await api.getConnectionStatus()
  assert.deepEqual(calls, [['connection:connect'], ['connection:disconnect'], ['app:get-info'], ['connection:get-status']])
  await api.getConnectionSettings(); await api.saveAndConnect({ host: '192.168.1.10', port: 8443 })
  assert.deepEqual(calls.slice(-2), [['connection:get-settings'], ['connection:save-and-connect', { host: '192.168.1.10', port: 8443 }]])
  const received = [], other = []
  const off = api.onConnectionStatus((...args) => received.push(args))
  const offOther = api.onConnectionStatus(status => other.push(status))
  const status = { state: 'connected', message: null }
  ipcRenderer.emit('connection:status-changed', { sender: 'private' }, status)
  assert.deepEqual(received, [[status]])
  off(); off(); ipcRenderer.emit('connection:status-changed', {}, status)
  assert.equal(received.length, 1); assert.equal(other.length, 2)
  offOther(); assert.equal(ipcRenderer.listenerCount('connection:status-changed'), 0)
  assert.throws(() => api.onConnectionStatus(null), TypeError)
})

function mountConnectionHook(t, desktop) {
  const states = [], refs = [], effects = []
  let stateIndex = 0, refIndex = 0, renderCount = 0
  const react = {
    useState(initial) {
      const index = stateIndex++
      if (!(index in states)) states[index] = initial
      return [states[index], value => { states[index] = value }]
    },
    useRef(initial) { const index = refIndex++; return refs[index] ??= { current: initial } },
    useEffect(effect) { if (renderCount === 0) effects.push(effect) },
  }
  const previous = global.window; global.window = { desktop }
  t.after(() => { if (previous === undefined) delete global.window; else global.window = previous })
  const { useConnectionStatus } = loader({ react })('renderer/hooks/useConnectionStatus.ts')
  const render = () => { stateIndex = refIndex = 0; const value = useConnectionStatus(); ++renderCount; return value }
  render(); const unmount = effects[0]()
  t.after(unmount)
  return { render, unmount, states }
}

test('renderer hook ignores a stale initial snapshot, cleans subscriptions and ignores stale actions after unmount', async t => {
  let listener, unsubscribeCount = 0, resolveInitial, resolveConnect
  const { render, unmount, states } = mountConnectionHook(t, {
    getConnectionStatus: () => new Promise(resolve => { resolveInitial = resolve }),
    onConnectionStatus: callback => { listener = callback; return () => { ++unsubscribeCount } },
    connect: () => new Promise(resolve => { resolveConnect = resolve }),
    disconnect: async () => ({ ok: true, data: { state: 'disconnected', message: null } }),
  })
  listener({ state: 'connected', message: null })
  resolveInitial({ state: 'disconnected', message: 'old snapshot' }); await Promise.resolve()
  assert.equal(render().status.state, 'connected')
  const opening = render().connect()
  await render().disconnect()
  resolveConnect({ ok: false, error: { code: 'TLS_ERROR', message: 'stale failure', details: {} } }); await opening
  assert.equal(render().error, null); assert.equal(render().pending, false)
  const before = [...states]
  unmount(); listener({ state: 'disconnected', message: 'after unmount' })
  assert.deepEqual(states, before); assert.equal(unsubscribeCount, 1)
})

test('hook recovers from failed initial read using an already-connected controller result without a new event', async t => {
  const env = setup(t), opening = env.controller.connect()
  await Promise.resolve(); env.succeed(); await opening
  let events = 0
  const { render } = mountConnectionHook(t, {
    getConnectionStatus: async () => { throw new Error('initial IPC read failed') },
    onConnectionStatus: listener => env.controller.onConnectionStatus(status => { ++events; listener(status) }),
    connect: () => env.controller.connect(),
    disconnect: async () => env.controller.disconnect(),
  })
  await Promise.resolve()
  assert.equal(render().status.state, 'disconnected'); assert.ok(render().error)
  await render().connect()
  assert.equal(events, 0); assert.equal(env.opens.length, 1)
  assert.deepEqual(render().status, env.controller.getConnectionStatus())
  assert.equal(render().status.state, 'connected')
  assert.equal(render().error, null); assert.equal(render().loading, false); assert.equal(render().pending, false)
})

test('hook uses successful connect/disconnect snapshots without events and ignores a later initial read', async t => {
  let resolveInitial
  const { render } = mountConnectionHook(t, {
    getConnectionStatus: () => new Promise(resolve => { resolveInitial = resolve }),
    onConnectionStatus: () => () => {},
    connect: async () => ({ ok: true, data: { state: 'connected', message: null } }),
    disconnect: async () => ({ ok: true, data: { state: 'disconnected', message: null } }),
  })
  await render().connect()
  assert.equal(render().status.state, 'connected'); assert.equal(render().loading, false)
  resolveInitial({ state: 'disconnected', message: 'stale initial read' }); await Promise.resolve()
  assert.deepEqual(render().status, { state: 'connected', message: null })
  await render().disconnect()
  assert.deepEqual(render().status, { state: 'disconnected', message: null })
})

test('a status event during an IPC action takes precedence over its later success, failure or rejection', async t => {
  let listener, resolveConnect, rejectConnect
  const { render } = mountConnectionHook(t, {
    getConnectionStatus: async () => ({ state: 'disconnected', message: null }),
    onConnectionStatus: callback => { listener = callback; return () => {} },
    connect: () => new Promise((resolve, reject) => { resolveConnect = resolve; rejectConnect = reject }),
    disconnect: async () => ({ ok: true, data: { state: 'disconnected', message: null } }),
  })
  await Promise.resolve()
  for (const outcome of ['success', 'failure', 'rejection']) {
    const operation = render().connect()
    const newer = { state: 'disconnected', message: `newer event: ${outcome}` }
    listener(newer)
    if (outcome === 'success') resolveConnect({ ok: true, data: { state: 'connected', message: null } })
    else if (outcome === 'failure') resolveConnect({ ok: false, error: { code: 'TLS_ERROR', message: 'stale error', details: {} } })
    else rejectConnect(new Error('stale IPC rejection'))
    await operation
    assert.deepEqual(render().status, newer)
    assert.equal(render().error, null); assert.equal(render().pending, false)
  }
  const operation = render().connect()
  resolveConnect({ ok: true, data: { state: 'connected', message: null } }); await operation
  assert.deepEqual(render().status, { state: 'connected', message: null })
})

test('successful IPC fallback cannot update after a newer action or after unmount', async t => {
  let resolveConnect
  const { render, unmount, states } = mountConnectionHook(t, {
    getConnectionStatus: async () => ({ state: 'disconnected', message: null }),
    onConnectionStatus: () => () => {},
    connect: () => new Promise(resolve => { resolveConnect = resolve }),
    disconnect: async () => ({ ok: true, data: { state: 'disconnected', message: null } }),
  })
  await Promise.resolve()
  let operation = render().connect()
  await render().disconnect()
  resolveConnect({ ok: true, data: { state: 'connected', message: null } }); await operation
  assert.equal(render().status.state, 'disconnected'); assert.equal(render().pending, false)
  operation = render().connect()
  unmount(); const before = [...states]
  resolveConnect({ ok: true, data: { state: 'connected', message: null } }); await operation
  assert.deepEqual(states, before)
})
