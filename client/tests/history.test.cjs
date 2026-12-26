const assert = require('node:assert/strict')
const { test } = require('node:test')
const { EventEmitter } = require('node:events')
const fs = require('node:fs'), path = require('node:path'), ts = require('typescript')
function loader(mocks = {}) {
  const cache = new Map()
  return function load(file) {
    file = path.resolve(__dirname, '../src', file)
    if (cache.has(file)) return cache.get(file).exports
    const module = { exports: {} }; cache.set(file, module)
    const source = ts.transpileModule(fs.readFileSync(file, 'utf8'), { compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 } }).outputText
    const localRequire = name => name in mocks ? mocks[name] : name.startsWith('@shared/') ? load(`shared/${name.slice(8)}.ts`)
      : name.startsWith('.') ? load(path.resolve(path.dirname(file), `${name}.ts`)) : require(name)
    new Function('exports', 'require', 'module', source)(module.exports, localRequire, module); return module.exports
  }
}
const user = { id: 1, username: 'viet', display_name: 'Việt', role: 'user' }
function fixture() {
  const events = new EventEmitter(), calls = [], failures = [], load = loader()
  let state = { status: 'authenticated', user }
  const auth = { getAuthState: () => state, onAuthState(fn) { events.on('auth', fn); return () => events.off('auth', fn) },
    handleAuthenticatedRequestFailure: (...args) => failures.push(args) }
  const network = { state: 'connected', connectionGeneration: 1, sendRequest(action, input) {
    return new Promise((resolve, reject) => calls.push({ action, input, resolve, reject }))
  } }
  const { HistoryController } = load('main/history/history-controller.ts')
  return { history: new HistoryController(network, auth), network, calls, failures, events,
    RequestError: load('main/network/request-broker.ts').RequestError, setAuth(next) { state = next; events.emit('auth', next) } }
}
const page = { items: [], limit: 20, offset: 0, has_more: false }

test('history Main validates authentication and pagination before sending', async () => {
  const e = fixture(); e.setAuth({ status: 'unauthenticated', user: null })
  assert.equal((await e.history.sendHistoryRequest('GET_HISTORY', {})).error.code, 'AUTH_REQUIRED')
  e.setAuth({ status: 'authenticated', user })
  for (const input of [{ limit: 0 }, { limit: null }, { limit: 101 }, { offset: -1 }, { mode: 'bad' }, { offset: NaN }]) {
    assert.equal((await e.history.sendHistoryRequest('GET_HISTORY', input)).error.code, 'INVALID_PAYLOAD')
  }
  assert.equal((await e.history.sendHistoryRequest('LIST_MY_EXAMS', { status: null })).error.code, 'INVALID_PAYLOAD')
  assert.equal(e.calls.length, 0); e.network.state = 'disconnected'
  assert.equal((await e.history.sendHistoryRequest('LIST_MY_EXAMS', {})).error.code, 'CONNECTION_CLOSED'); e.history.dispose()
})

test('history Main preserves paging/filter payloads, nullable room code and early submitted running attempts', async () => {
  const e = fixture()
  const read = e.history.sendHistoryRequest('LIST_MY_EXAMS', { status: 'running', limit: 1, offset: 0 })
  assert.deepEqual(e.calls[0].input, { status: 'running', limit: 1, offset: 0 })
  const data = { ...page, items: [{ exam_id: 5, mode: 'practice', room_code: null, status: 'running', started_at: 1, deadline_at: 100, submitted_at: 2 }] }
  e.calls[0].resolve(data); assert.deepEqual(await read, { ok: true, data })
  const next = e.history.sendHistoryRequest('GET_HISTORY', { mode: 'room', limit: 100, offset: 100 })
  assert.deepEqual(e.calls[1].input, { mode: 'room', limit: 100, offset: 100 })
  e.calls[1].resolve(page); assert.equal((await next).ok, true); e.history.dispose()
})

test('old history responses and failures cannot update a new connection or account', async () => {
  const e = fixture()
  const first = e.history.sendHistoryRequest('GET_HISTORY', {}); ++e.network.connectionGeneration
  e.calls[0].resolve(page); assert.equal((await first).error.code, 'CONNECTION_CLOSED')
  const next = e.history.sendHistoryRequest('LIST_MY_EXAMS', {})
  e.setAuth({ status: 'authenticated', user: { ...user, id: 2 } })
  e.calls[1].reject(new e.RequestError('INVALID_SESSION', 'old session'))
  assert.equal((await next).error.code, 'CONNECTION_CLOSED'); assert.equal(e.failures.length, 0); e.history.dispose()
})

test('history errors are sanitized and reads are not automatically retried', async () => {
  const e = fixture()
  for (const code of ['SERVER_BUSY', 'INVALID_SESSION', 'PAYLOAD_TOO_LARGE', 'REQUEST_TIMEOUT', 'UNKNOWN_FUTURE_ERROR']) {
    const index = e.calls.length, read = e.history.sendHistoryRequest('GET_HISTORY', {})
    e.calls[index].reject(new e.RequestError(code, 'SQL at C:/private/token', true))
    const result = await read
    assert.equal(result.error.code, code === 'UNKNOWN_FUTURE_ERROR' ? 'INTERNAL_ERROR' : code)
    assert.equal(result.error.message.includes('private'), false); assert.deepEqual(result.error.details, {})
    assert.equal(e.calls.length, index + 1)
  }
  assert.equal(e.failures.length, 5); e.history.dispose()
})

test('history disposal drops in-flight results and auth subscriptions', async () => {
  const e = fixture(), read = e.history.sendHistoryRequest('GET_HISTORY', {})
  e.history.dispose(); e.calls[0].resolve(page)
  assert.equal((await read).error.code, 'CONNECTION_CLOSED'); assert.equal(e.events.listenerCount('auth'), 0)
  assert.equal((await e.history.sendHistoryRequest('GET_HISTORY', {})).error.code, 'CONNECTION_CLOSED')
})

test('history IPC checks sender, argument count, filters and unregisters both channels', async () => {
  const handlers = new Map(), calls = []
  const frame = { url: 'file:///trusted/index.html#/app/history' }
  const webContents = { mainFrame: frame, isDestroyed: () => false, send() {} }
  const window = { isDestroyed: () => false, webContents }, event = { sender: webContents, senderFrame: frame }
  const load = loader({ electron: { app: { getVersion: () => '1' }, ipcMain: { handle: (name, fn) => handlers.set(name, fn), removeHandler: name => handlers.delete(name) } } })
  const history = { async sendHistoryRequest(...args) { calls.push(args); return { ok: true, data: page } } }
  const cleanup = load('main/ipc/ipc-handlers.ts').registerIpcHandlers({ onConnectionStatus: () => () => {} }, () => window, frame.url,
    undefined, undefined, undefined, history)
  for (const channel of ['history:list-my-exams', 'history:get']) {
    assert.throws(() => handlers.get(channel)({ ...event, senderFrame: {} }, {}), /Invalid IPC sender/)
    assert.equal((await handlers.get(channel)(event)).error.code, 'INVALID_PAYLOAD')
    assert.equal((await handlers.get(channel)(event, { limit: 0 })).error.code, 'INVALID_PAYLOAD')
    assert.equal((await handlers.get(channel)(event, {}, {})).error.code, 'INVALID_PAYLOAD')
    assert.equal((await handlers.get(channel)(event, {})).ok, true)
  }
  assert.deepEqual(calls, [['LIST_MY_EXAMS', {}], ['GET_HISTORY', {}]])
  cleanup(); assert.equal(handlers.size, 0)
})

test('Preload exposes fixed history methods without raw IPC, tokens or unsupported history methods', async () => {
  const calls = [], exposed = [], ipcRenderer = new EventEmitter()
  ipcRenderer.invoke = async (...args) => { calls.push(args); return { ok: true, data: page } }
  const load = loader({ electron: { ipcRenderer, contextBridge: { exposeInMainWorld: (_, api) => exposed.push(api) } } })
  load('preload/index.ts'); const api = exposed[0]
  await api.listMyExams({ status: 'waiting', offset: 0 }); await api.getHistory({ mode: 'practice', limit: 1 })
  assert.deepEqual(calls, [['history:list-my-exams', { status: 'waiting', offset: 0 }], ['history:get', { mode: 'practice', limit: 1 }]])
  for (const name of ['sendRequest', 'invoke', 'getHistorySeries', 'resumeSession', 'getToken']) assert.equal(api[name], undefined)
})
