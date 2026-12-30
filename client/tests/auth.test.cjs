const assert = require('node:assert/strict')
const fs = require('node:fs')
const os = require('node:os')
const path = require('node:path')
const { EventEmitter } = require('node:events')
const { test } = require('node:test')
const tls = require('node:tls')
const ts = require('typescript')

function clock() {
  let now = 0, id = 0
  const timers = new Map()
  return {
    now: () => now,
    setTimeout(fn, delay) { const key = ++id; timers.set(key, { fn, at: now + delay }); return key },
    clearTimeout(key) { timers.delete(key) },
    async advance(ms) {
      const target = now + ms
      for (let n = 0; ; ++n) {
        assert.ok(n < 10000, 'timer loop progresses')
        const next = [...timers].filter(([, value]) => value.at <= target).sort((a, b) => a[1].at - b[1].at)[0]
        if (!next) break
        now = next[1].at; timers.delete(next[0]); next[1].fn(); await flush()
      }
      now = target; await flush()
    },
    count: () => timers.size,
  }
}

async function flush() { for (let n = 0; n < 25; ++n) await Promise.resolve() }

function loader(time = clock(), mocks = {}) {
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
      if (name === 'node:perf_hooks') return { performance: { now: time.now } }
      if (name.startsWith('@shared/')) return load(`shared/${name.slice(8)}.ts`)
      if (name.startsWith('.')) return load(path.resolve(path.dirname(file), `${name}.ts`))
      return require(name)
    }
    new Function('exports', 'require', 'module', 'setTimeout', 'clearTimeout', source)(
      module.exports, localRequire, module, time.setTimeout, time.clearTimeout)
    return module.exports
  }
}

const encryption = {
  isAsyncEncryptionAvailable: async () => true,
  getSelectedStorageBackend: () => 'gnome_libsecret',
  encryptStringAsync: async text => Buffer.from(`test-cipher:${Buffer.from(text).toString('base64')}`),
  decryptStringAsync: async bytes => {
    assert.ok(bytes.toString().startsWith('test-cipher:'))
    return { result: Buffer.from(bytes.toString().slice(12), 'base64').toString(), shouldReEncrypt: false }
  },
}
const config = { host: '127.0.0.1', port: 8443, serverName: 'localhost', ca: Buffer.from(tls.rootCertificates[0]) }
const user = { id: 1, username: 'viet', display_name: 'Việt', role: 'user' }
const credentials = { resume_token: 'a'.repeat(64), expires_at: 87400 }
const hello = { protocol_version: 1, max_frame_bytes: 1048576, heartbeat_interval_seconds: 20, idle_timeout_seconds: 60 }
const loginInput = { username: 'viet', password: 'password123' }

function storeSetup(t, secure = encryption, platform = 'win32') {
  const load = loader(), { SessionStore, serverIdentity } = load('main/auth/session-store.ts')
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'nihonquiz-auth-'))
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }))
  return { load, directory, SessionStore, store: new SessionStore(directory, secure, platform), identity: serverIdentity(config), serverIdentity }
}

function frame(message) {
  const payload = Buffer.from(JSON.stringify(message)), header = Buffer.alloc(4)
  header.writeUInt32BE(payload.length)
  return Buffer.concat([header, payload])
}

function setup(t, initialCredentials = null, secure = encryption, fileSystem = fs) {
  const time = clock(), sockets = [], requests = [], responses = new Map(), handlers = new Map()
  const listeners = new EventEmitter()
  let connectError, currentConfig = config, connectionAttempts = 0
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'nihonquiz-auth-net-'))
  class Socket extends EventEmitter {
    authorized = true
    writableLength = 0
    writes = []
    destroyed = false
    setNoDelay() {}
    destroy() { this.destroyed = true }
    write(bytes, callback) {
      this.writes.push(Buffer.from(bytes))
      const request = JSON.parse(bytes.subarray(4).toString()); requests.push({ socket: this, ...request })
      queueMicrotask(() => {
        callback?.()
        const next = responses.get(request.action)?.shift()
        if (next === 'drop') return
        if (typeof next === 'function') { next(this, request); return }
        const payload = next ?? (request.action === 'HELLO' ? hello
          : request.action === 'LOGIN' ? { user, session: credentials }
          : request.action === 'RESUME_SESSION' ? { user, session: { expires_at: credentials.expires_at } }
          : ['REGISTER', 'GET_PROFILE', 'UPDATE_PROFILE'].includes(request.action) ? { user } : {})
        const failure = payload?.error
        this.emit('data', frame({ version: 1, type: 'response', request_id: request.request_id,
          action: request.action, ok: !failure, server_time: 1000 + Math.floor(time.now() / 1000),
          ...(failure ? { error: failure } : { payload }) }))
      })
      return true
    }
  }
  const windowFrame = { url: 'http://localhost:5173/' }
  const window = { isDestroyed: () => false, webContents: { isDestroyed: () => false, mainFrame: windowFrame,
    send: (channel, data) => listeners.emit(channel, { hidden: true }, data) } }
  const load = loader(time, {
    'node:fs': fileSystem,
    'node:tls': { ...tls, connect: () => {
      ++connectionAttempts
      if (connectError) throw connectError
      const socket = new Socket(); sockets.push(socket)
      queueMicrotask(() => socket.emit('secureConnect'))
      return socket
    } },
    electron: { app: { getVersion: () => 'test' }, ipcMain: {
      handle: (channel, handler) => handlers.set(channel, handler), removeHandler: channel => handlers.delete(channel),
    }, contextBridge: { exposeInMainWorld() {} }, ipcRenderer: {
      invoke: (channel, ...args) => Promise.resolve().then(() => handlers.get(channel)(
        { sender: window.webContents, senderFrame: windowFrame }, ...args)),
      on: (...args) => listeners.on(...args), removeListener: (...args) => listeners.removeListener(...args),
    } },
  })
  const { TcpClient } = load('main/network/tcp-client.ts')
  const { ConnectionController } = load('main/network/connection-controller.ts')
  const { AuthController } = load('main/auth/auth-controller.ts')
  const { SessionStore, serverIdentity } = load('main/auth/session-store.ts')
  const network = new TcpClient({ client_name: 'Test', client_version: '1' })
  const connection = new ConnectionController(network, () => currentConfig)
  const store = new SessionStore(directory, secure, 'win32')
  const identity = serverIdentity(config)
  if (initialCredentials) store.saveSessionCredentials(identity, initialCredentials)
  const auth = new AuthController(network, connection, store)
  const { registerIpcHandlers } = load('main/ipc/ipc-handlers.ts')
  const cleanup = registerIpcHandlers(connection, () => window, windowFrame.url, auth)
  const { createDesktopApi } = load('preload/index.ts'), api = createDesktopApi()
  t.after(async () => {
    cleanup(); auth.dispose(); connection.dispose(); network.dispose()
    await store.dispose()
    assert.equal(time.count(), 0)
    fs.rmSync(directory, { recursive: true, force: true })
  })
  return { auth, network, connection, store, api, time, sockets, requests, identity, directory, handlers, window,
    listeners, responses, load, queue(action, ...items) { responses.set(action, [...(responses.get(action) ?? []), ...items]) },
    async open() { const result = await auth.connect(); await flush(); return result },
    async lose() { sockets.at(-1).emit('error', { code: 'ECONNRESET' }); await flush() },
    setConfig(value) { currentConfig = value }, setConnectError(value) { connectError = value },
    connectionAttempts: () => connectionAttempts,
    event(reason, socket = sockets.at(-1)) {
      socket.emit('data', frame({ version: 1, type: 'event', event: 'SESSION_ENDED',
        server_time: 1000 + Math.floor(time.now() / 1000), payload: { reason } }))
    },
  }
}

test('server identity includes host, port, TLS name and CA contents', t => {
  const env = storeSetup(t), id = env.identity
  assert.equal(env.serverIdentity({ ...config, serverName: 'LOCALHOST' }), id)
  for (const change of [{ host: 'localhost' }, { port: 9443 }, { serverName: 'other' }, { ca: Buffer.from('other-ca') }]) {
    assert.notEqual(env.serverIdentity({ ...config, ...change }), id)
  }
})

test('encrypted session persists across store instances, checks identity, clears disk and returns copies', async t => {
  const env = storeSetup(t)
  await env.store.saveSessionCredentials(env.identity, credentials)
  const file = path.join(env.directory, `${env.identity}.bin`)
  assert.doesNotMatch(fs.readFileSync(file).toString(), new RegExp(credentials.resume_token))
  const fresh = new env.SessionStore(env.directory, encryption, 'win32')
  const loaded = await fresh.loadSessionCredentials(env.identity); assert.deepEqual(loaded, credentials)
  loaded.resume_token = 'b'.repeat(64)
  assert.deepEqual(await fresh.loadSessionCredentials(env.identity), credentials)
  const other = 'b'.repeat(64)
  fs.copyFileSync(file, path.join(env.directory, `${other}.bin`))
  assert.equal(await fresh.loadSessionCredentials(other), null)
  await fresh.clearSessionCredentials(env.identity)
  assert.equal(await fresh.loadSessionCredentials(env.identity), null); assert.equal(fs.existsSync(file), false)
  assert.throws(() => fresh.loadSessionCredentials('../outside'))
})

test('unavailable or basic_text backend and encryption failure keep credentials only in RAM', async t => {
  for (const secure of [{ ...encryption, isAsyncEncryptionAvailable: async () => false },
    { ...encryption, getSelectedStorageBackend: () => 'basic_text' },
    { ...encryption, async encryptStringAsync() { throw new Error('private'); } }]) {
    const env = storeSetup(t, secure, 'linux')
    await env.store.saveSessionCredentials(env.identity, credentials)
    assert.deepEqual(await env.store.loadSessionCredentials(env.identity), credentials)
    assert.deepEqual(fs.readdirSync(env.directory), [])
    assert.equal(await new env.SessionStore(env.directory, secure, 'linux').loadSessionCredentials(env.identity), null)
  }
})

test('corrupt and oversized encrypted files are discarded, invalid credentials never persist', async t => {
  const env = storeSetup(t), file = path.join(env.directory, `${env.identity}.bin`)
  for (const bytes of [Buffer.from('broken'), Buffer.alloc(17000)]) {
    fs.writeFileSync(file, bytes)
    assert.equal(await env.store.loadSessionCredentials(env.identity), null)
    assert.equal(fs.existsSync(file), false)
  }
  assert.throws(() => env.store.saveSessionCredentials(env.identity, { ...credentials, resume_token: 'bad' }))
})

test('logout during asynchronous token encryption revokes the confirmed session on its socket exactly once', async t => {
  let finishEncryption
  const secure = { ...encryption, encryptStringAsync: text => new Promise(resolve => {
    finishEncryption = async () => resolve(await encryption.encryptStringAsync(text))
  }) }
  const env = setup(t, null, secure); await env.open()
  const login = env.api.login(loginInput); await flush()
  assert.equal(typeof finishEncryption, 'function')
  assert.equal(env.auth.getAuthState().status, 'unauthenticated')
  const logout = env.api.logout(); await flush()
  const logouts = env.requests.filter(request => request.action === 'LOGOUT')
  await finishEncryption(); await flush()
  assert.equal(logouts.length, 1)
  assert.equal(logouts[0].socket, env.requests.find(request => request.action === 'LOGIN').socket)
  assert.equal((await login).ok, false); assert.equal((await logout).ok, true)
  assert.equal(await env.store.loadSessionCredentials(env.identity), null)
  assert.deepEqual(fs.readdirSync(env.directory), [])
  assert.equal(env.auth.getAuthState().status, 'unauthenticated')
  await env.time.advance(60000)
  assert.equal(env.requests.filter(request => request.action === 'LOGOUT').length, 1)
  assert.equal(env.sockets.length, 1)
})

test('clearing a token while decrypting does not restore it into RAM or disk', async t => {
  const env = storeSetup(t)
  await env.store.saveSessionCredentials(env.identity, credentials)
  let finishDecryption
  const fresh = new env.SessionStore(env.directory, { ...encryption,
    decryptStringAsync: bytes => new Promise(resolve => {
      finishDecryption = async () => resolve(await encryption.decryptStringAsync(bytes))
    }) }, 'win32')
  const loading = fresh.loadSessionCredentials(env.identity); await flush()
  const clearing = fresh.clearSessionCredentials(env.identity)
  await finishDecryption()
  assert.equal(await loading, null); await clearing
  assert.equal(await fresh.loadSessionCredentials(env.identity), null)
  assert.deepEqual(fs.readdirSync(env.directory), [])
})

test('temporarily unavailable key provider preserves ciphertext; key rotation keeps validated credentials usable', async t => {
  const env = storeSetup(t)
  await env.store.saveSessionCredentials(env.identity, credentials)
  const file = path.join(env.directory, `${env.identity}.bin`)
  const unavailable = new env.SessionStore(env.directory, { ...encryption, async decryptStringAsync() {
    throw Object.assign(new Error('key unavailable'), { isTemporarilyUnavailable: true })
  } }, 'win32')
  assert.equal(await unavailable.loadSessionCredentials(env.identity), null)
  assert.equal(fs.existsSync(file), true)
  let rotated = 0
  const rotating = new env.SessionStore(env.directory, { ...encryption, async decryptStringAsync(bytes) {
    return { ...await encryption.decryptStringAsync(bytes), shouldReEncrypt: true }
  }, async encryptStringAsync(text) { ++rotated; return encryption.encryptStringAsync(text) } }, 'win32')
  assert.deepEqual(await rotating.loadSessionCredentials(env.identity), credentials)
  assert.equal(rotated, 1)
})

test('a failed disk deletion reports a fixed error and prevents reloading the token in the current process', async t => {
  const env = storeSetup(t)
  await env.store.saveSessionCredentials(env.identity, credentials)
  const load = loader(clock(), { 'node:fs': { ...fs, unlinkSync() {
    throw Object.assign(new Error('private path and token'), { code: 'EACCES' })
  } } })
  const { SessionStore } = load('main/auth/session-store.ts')
  const store = new SessionStore(env.directory, encryption, 'win32')
  await assert.rejects(store.clearSessionCredentials(env.identity), { message: 'Cannot clear stored session' })
  assert.equal(await store.loadSessionCredentials(env.identity), null)
})

test('Main/Preload register, login and profile expose User only, validate IPC and clean listeners', async t => {
  const env = setup(t), observed = []
  assert.equal((await env.open()).ok, true)
  const off = env.api.onAuthState(state => observed.push(state))
  for (const password of ['abcdef1!', 'abcdefgh!', 'abcdefgh1', 'あいうえおか1!']) {
    assert.equal((await env.api.register({ username: 'viet', display_name: 'Việt', password })).error.code, 'INVALID_PAYLOAD')
  }
  assert.equal(env.requests.filter(request => request.action === 'REGISTER').length, 0)
  assert.equal((await env.api.register({ ...loginInput, password: 'abcdefg1!', display_name: 'Việt' })).ok, true)
  assert.equal(env.auth.getAuthState().status, 'unauthenticated')
  assert.equal(await env.store.loadSessionCredentials(env.identity), null)
  env.queue('LOGIN', { user: { ...user, extra: 'secret-in-user' }, session: credentials, unknown: 'secret' })
  const logged = await env.api.login({ ...loginInput, role: 'admin', other: 'private' })
  assert.deepEqual(logged, { ok: true, data: user })
  const wire = env.requests.find(request => request.action === 'LOGIN')
  assert.deepEqual(wire.payload, loginInput)
  assert.deepEqual((await env.api.getProfile()).data, { user })
  env.queue('UPDATE_PROFILE', { user: { ...user, display_name: 'Tên mới' } })
  assert.equal((await env.api.updateProfile({ display_name: 'Tên mới' })).ok, true)
  assert.equal(env.auth.getAuthState().user.display_name, 'Tên mới')
  const state = env.auth.getAuthState(); state.user.role = 'admin'
  assert.equal(env.auth.getAuthState().user.role, 'user')
  assert.doesNotMatch(JSON.stringify([observed, logged]), /resume_token|expires_at|secret|password/)
  assert.equal((await env.api.login({ username: 'viet' })).error.code, 'INVALID_PAYLOAD')
  const handler = env.handlers.get('auth:login')
  assert.throws(() => handler({ sender: {}, senderFrame: {} }, loginInput), /Invalid IPC sender/)
  off(); assert.equal(env.listeners.listenerCount('auth:state-changed'), 0)
  assert.equal(Object.hasOwn(env.api, 'resumeSession'), false)
  assert.equal(Object.hasOwn(env.api, 'sendRequest'), false)
})

test('authentication failures are sanitized and not retried; registration does not replay', async t => {
  const env = setup(t); await env.open()
  env.queue('LOGIN', { error: { code: 'INVALID_CREDENTIALS', message: 'password secret', details: { token: 'private' } } })
  const result = await env.api.login(loginInput)
  assert.equal(result.error.code, 'INVALID_CREDENTIALS')
  assert.doesNotMatch(JSON.stringify(result), /secret|private|token|requestId/)
  assert.equal(await env.store.loadSessionCredentials(env.identity), null)
  assert.equal((await env.api.getProfile()).error.code, 'AUTH_REQUIRED')
  assert.equal(env.requests.filter(request => request.action === 'LOGIN').length, 1)
})

test('authenticated request rejection clears the session and never resumes the rejected token', async t => {
  for (const code of ['AUTH_REQUIRED', 'INVALID_SESSION']) {
    const env = setup(t); await env.open(); await env.api.login(loginInput)
    const observed = []
    const off = env.api.onAuthState(state => observed.push(state))
    env.queue('GET_PROFILE', { error: { code, message: 'private', details: {} } })
    assert.equal((await env.api.getProfile()).error.code, code)
    await flush()
    assert.deepEqual(env.auth.getAuthState(), { status: 'unauthenticated', user: null })
    assert.ok(observed.some(state => state.status === 'unauthenticated' && state.user === null))
    assert.equal(await env.store.loadSessionCredentials(env.identity), null)
    assert.equal(env.network.state, 'disconnected')
    const attempts = env.connectionAttempts()
    await env.time.advance(60000)
    assert.equal(env.connectionAttempts(), attempts)
    await env.open()
    assert.equal(env.auth.getAuthState().status, 'unauthenticated')
    assert.equal(env.requests.filter(request => request.action === 'RESUME_SESSION').length, 0)
    off()
  }
})

test('authentication failures from an old connection cannot log out the current session', async t => {
  const env = setup(t); await env.open(); await env.api.login(loginInput)
  const generation = env.network.connectionGeneration
  await env.lose(); await env.time.advance(1500)
  const { RequestError } = env.load('main/network/request-broker.ts')
  for (const code of ['AUTH_REQUIRED', 'INVALID_SESSION']) {
    env.auth.handleAuthenticatedRequestFailure(new RequestError(code, ''), generation)
    assert.equal(env.auth.getAuthState().status, 'authenticated')
    assert.deepEqual(await env.store.loadSessionCredentials(env.identity), credentials)
  }
})

test('one reconnect resumes using the same token and runs recovery hooks without recreating resources', async t => {
  const env = setup(t); await env.open(); await env.api.login(loginInput)
  let recovered = 0
  env.auth.registerRecoveryHook(() => { ++recovered })
  env.auth.registerRecoveryHook(() => { throw new Error('feature unavailable') })
  await env.lose()
  assert.equal(env.auth.getAuthState().status, 'restoring')
  assert.equal(env.connection.getConnectionStatus().state, 'reconnecting')
  await env.time.advance(1500)
  assert.equal(env.sockets.length, 2)
  assert.equal(env.auth.getAuthState().status, 'authenticated')
  assert.equal(recovered, 1)
  assert.deepEqual(env.requests.filter(request => request.action === 'RESUME_SESSION').map(request => request.payload),
    [{ resume_token: credentials.resume_token }])
  assert.equal(env.requests.filter(request => request.action === 'LOGIN').length, 1)
  assert.ok(env.requests.every(request => ['HELLO', 'LOGIN', 'RESUME_SESSION'].includes(request.action)))
})

test('resume timeout closes uncertain socket and retries only resume on a new connection', async t => {
  const env = setup(t, credentials)
  env.queue('RESUME_SESSION', 'drop')
  await env.open()
  assert.equal(env.auth.getAuthState().status, 'restoring')
  await env.time.advance(15000)
  assert.equal(env.sockets[0].destroyed, true)
  await env.time.advance(1500)
  assert.equal(env.sockets.length, 2)
  assert.equal(env.auth.getAuthState().status, 'authenticated')
  assert.equal(env.requests.filter(request => request.action === 'RESUME_SESSION').length, 2)
  assert.deepEqual(await env.store.loadSessionCredentials(env.identity), credentials)
})

test('SERVER_BUSY retries resume, invalid session clears credentials and stops retry', async t => {
  const env = setup(t, credentials)
  env.queue('RESUME_SESSION', { error: { code: 'SERVER_BUSY', message: 'busy', details: {} } },
    { error: { code: 'INVALID_SESSION', message: 'bad', details: {} } })
  await env.open(); await env.time.advance(1500)
  assert.equal(env.auth.getAuthState().status, 'unauthenticated')
  assert.equal(await env.store.loadSessionCredentials(env.identity), null)
  await env.time.advance(60000)
  assert.equal(env.sockets.length, 2)
})

test('TLS and protocol failures stop automatic reconnect and retain the token', async t => {
  for (const failure of [{ code: 'CERT_HAS_EXPIRED' }, { code: 'ERR_TLS_CERT_ALTNAME_INVALID' }]) {
    const env = setup(t, credentials); env.setConnectError(failure)
    assert.equal((await env.open()).error.code, 'TLS_ERROR')
    await env.time.advance(60000)
    assert.equal(env.sockets.length, 0)
    assert.deepEqual(await env.store.loadSessionCredentials(env.identity), credentials)
  }
  const env = setup(t, credentials)
  env.queue('RESUME_SESSION', { user, session: { expires_at: credentials.expires_at + 1 } })
  await env.open(); await env.time.advance(60000)
  assert.equal(env.sockets.length, 1); assert.equal(env.auth.getAuthState().status, 'unauthenticated')
})

test('TLS failure during reconnect exits restoring without deleting the valid token or retrying', async t => {
  const env = setup(t); await env.open(); await env.api.login(loginInput); await env.lose()
  env.setConnectError({ code: 'CERT_HAS_EXPIRED' })
  await env.time.advance(1500)
  assert.equal(env.auth.getAuthState().status, 'unauthenticated')
  assert.deepEqual(await env.store.loadSessionCredentials(env.identity), credentials)
  env.setConnectError(null); await env.time.advance(60000)
  assert.equal(env.sockets.length, 1)
})

test('an expired saved token is discarded against HELLO server time without attempting resume', async t => {
  const env = setup(t, { ...credentials, expires_at: 999 })
  await env.open(); await flush()
  assert.equal(await env.store.loadSessionCredentials(env.identity), null)
  assert.equal(env.requests.filter(request => request.action === 'RESUME_SESSION').length, 0)
  assert.equal(env.auth.getAuthState().status, 'unauthenticated')
})

test('SESSION_ENDED expired/revoked clears token; replaced stops retry without deleting it', async t => {
  for (const reason of ['expired', 'revoked', 'replaced']) {
    const env = setup(t); await env.open(); await env.api.login(loginInput)
    env.event(reason); await flush(); await env.time.advance(60000)
    assert.equal(env.auth.getAuthState().status, 'unauthenticated')
    assert.equal(env.sockets.length, 1)
    assert.deepEqual(await env.store.loadSessionCredentials(env.identity), reason === 'replaced' ? credentials : null)
  }
})

test('logout online is confirmed, offline clears locally without claiming server revocation', async t => {
  const online = setup(t); await online.open(); await online.api.login(loginInput)
  assert.deepEqual(await online.api.logout(), { ok: true, data: {} })
  assert.equal(online.requests.filter(request => request.action === 'LOGOUT').length, 1)
  assert.equal(await online.store.loadSessionCredentials(online.identity), null)
  await online.time.advance(60000); assert.equal(online.sockets.length, 1)
  const offline = setup(t); await offline.open(); await offline.api.login(loginInput); await offline.lose()
  const offlineResult = await offline.api.logout()
  assert.equal(offlineResult.error.code, 'CONNECTION_CLOSED')
  assert.match(offlineResult.error.message, /Đã đăng xuất trên máy này/)
  assert.match(offlineResult.error.message, /Chưa thể xác nhận đăng xuất với máy chủ/)
  assert.equal(await offline.store.loadSessionCredentials(offline.identity), null)
  await offline.time.advance(60000); assert.equal(offline.sockets.length, 1)
  assert.equal(offline.requests.filter(request => request.action === 'LOGOUT').length, 0)
})

test('online logout still revokes its session when removing ciphertext fails and reports the storage error', async t => {
  let failDeletion = false
  const env = setup(t, null, encryption, { ...fs, unlinkSync(file) {
    if (failDeletion && file.endsWith('.bin')) throw Object.assign(new Error('private filesystem path'), { code: 'EACCES' })
    return fs.unlinkSync(file)
  } })
  await env.open(); await env.api.login(loginInput)
  failDeletion = true
  const result = await env.api.logout()
  assert.equal(result.error.code, 'SESSION_STORAGE_ERROR')
  assert.deepEqual(result.error.details, {})
  assert.doesNotMatch(JSON.stringify(result), /private|filesystem|resume_token|password/)
  const logouts = env.requests.filter(request => request.action === 'LOGOUT')
  assert.equal(logouts.length, 1)
  assert.equal(logouts[0].socket, env.requests.find(request => request.action === 'LOGIN').socket)
  assert.equal(fs.existsSync(path.join(env.directory, `${env.identity}.bin`)), true)
  assert.equal(await env.store.loadSessionCredentials(env.identity), null)
  assert.equal(env.auth.getAuthState().status, 'unauthenticated')
  assert.equal(env.network.state, 'disconnected')
  await env.time.advance(60000); assert.equal(env.sockets.length, 1)
})

test('a LOGIN confirmed on a lost generation is not treated as an online session during logout', async t => {
  let finishEncryption
  const env = setup(t, null, { ...encryption, encryptStringAsync: text => new Promise(resolve => {
    finishEncryption = async () => resolve(await encryption.encryptStringAsync(text))
  }) })
  await env.open()
  const login = env.api.login(loginInput); await flush(); await env.lose()
  const logout = env.api.logout(); await flush()
  await finishEncryption(); await flush()
  assert.equal((await login).ok, false)
  assert.equal((await logout).error.code, 'CONNECTION_CLOSED')
  assert.equal(env.requests.filter(request => request.action === 'LOGOUT').length, 0)
  assert.equal(await env.store.loadSessionCredentials(env.identity), null)
  await env.time.advance(60000); assert.equal(env.sockets.length, 1)
})

test('logout after confirmed resume revokes the resumed socket even when triggered by an auth event', async t => {
  const env = setup(t, credentials)
  let logout
  const off = env.auth.onAuthState(state => {
    if (state.status === 'authenticated' && !logout) logout = env.auth.logout()
  })
  await env.open(); await flush()
  assert.equal((await logout).ok, true)
  const resumes = env.requests.filter(request => request.action === 'RESUME_SESSION')
  const logouts = env.requests.filter(request => request.action === 'LOGOUT')
  assert.equal(resumes.length, 1); assert.equal(logouts.length, 1)
  assert.equal(resumes[0].socket, logouts[0].socket)
  assert.equal(await env.store.loadSessionCredentials(env.identity), null)
  assert.equal(env.auth.getAuthState().status, 'unauthenticated')
  off()
})

test('logout after reconnect revokes only the new generation confirmed by resume', async t => {
  const env = setup(t); await env.open(); await env.api.login(loginInput)
  const original = env.sockets[0]
  await env.lose(); await env.time.advance(1500)
  assert.equal(env.auth.getAuthState().status, 'authenticated')
  const current = env.sockets.at(-1)
  assert.notEqual(current, original)
  assert.equal((await env.api.logout()).ok, true)
  const logouts = env.requests.filter(request => request.action === 'LOGOUT')
  assert.equal(logouts.length, 1); assert.equal(logouts[0].socket, current)
  assert.equal(await env.store.loadSessionCredentials(env.identity), null)
})

test('logout never sends to or closes a replacement generation created during local cleanup', async t => {
  const env = setup(t); await env.open(); await env.api.login(loginInput)
  const clear = env.store.clearSessionCredentials.bind(env.store)
  env.store.clearSessionCredentials = async identity => {
    const clearing = clear(identity)
    env.network.disconnectTransport()
    await env.network.connectTransport(config)
    await clearing
  }
  assert.equal((await env.api.logout()).error.code, 'CONNECTION_CLOSED')
  assert.equal(env.requests.filter(request => request.action === 'LOGOUT').length, 0)
  assert.equal(env.network.state, 'connected')
  assert.equal(env.sockets.at(-1).destroyed, false)
  assert.equal(env.auth.getAuthState().status, 'unauthenticated')
})

test('logout immediately after startup removes persisted credentials even before a successful connection', async t => {
  const env = setup(t, credentials)
  env.setConnectError({ code: 'ECONNREFUSED' })
  assert.equal((await env.open()).ok, false)
  assert.equal((await env.api.logout()).error.code, 'CONNECTION_CLOSED')
  assert.equal(await env.store.loadSessionCredentials(env.identity), null)
  assert.deepEqual(fs.readdirSync(env.directory), [])
  env.setConnectError(null)
  await env.open()
  assert.equal(env.auth.getAuthState().status, 'unauthenticated')
  assert.equal(env.requests.filter(request => request.action === 'RESUME_SESSION').length, 0)
})

test('offline logout clears the newly attempted server after config changes without deleting other servers sessions', async t => {
  const env = setup(t, credentials)
  const { serverIdentity } = env.load('main/auth/session-store.ts')
  const nextConfig = { ...config, port: 9443 }, nextIdentity = serverIdentity(nextConfig)
  const unrelatedIdentity = serverIdentity({ ...config, port: 10443 })
  await env.store.saveSessionCredentials(nextIdentity, credentials)
  await env.store.saveSessionCredentials(unrelatedIdentity, credentials)
  env.setConfig(nextConfig); env.setConnectError({ code: 'ECONNREFUSED' })
  await env.open()
  assert.equal((await env.api.logout()).error.code, 'CONNECTION_CLOSED')
  assert.equal(await env.store.loadSessionCredentials(nextIdentity), null)
  assert.deepEqual(await env.store.loadSessionCredentials(env.identity), credentials)
  assert.deepEqual(await env.store.loadSessionCredentials(unrelatedIdentity), credentials)
  env.setConnectError(null); await env.open()
  assert.equal(env.auth.getAuthState().status, 'unauthenticated')
  assert.equal(env.requests.filter(request => request.action === 'RESUME_SESSION').length, 0)
})

test('logout before the first attempt uses current configuration; online logout uses the verified connected server', async t => {
  const env = setup(t, credentials)
  const { serverIdentity } = env.load('main/auth/session-store.ts')
  const nextConfig = { ...config, port: 9443 }, nextIdentity = serverIdentity(nextConfig)
  await env.store.saveSessionCredentials(nextIdentity, credentials)
  env.setConfig(nextConfig)
  await env.api.logout()
  assert.equal(await env.store.loadSessionCredentials(nextIdentity), null)
  assert.deepEqual(await env.store.loadSessionCredentials(env.identity), credentials)
  env.setConfig(config); await env.open()
  await env.store.saveSessionCredentials(nextIdentity, credentials)
  env.setConfig(nextConfig)
  assert.equal((await env.api.logout()).ok, true)
  assert.equal(await env.store.loadSessionCredentials(env.identity), null)
  assert.deepEqual(await env.store.loadSessionCredentials(nextIdentity), credentials)
})

test('logout during a pending connection clears its captured server even if configuration is edited again', async t => {
  const env = setup(t)
  const { serverIdentity } = env.load('main/auth/session-store.ts')
  const nextConfig = { ...config, port: 9443 }, nextIdentity = serverIdentity(nextConfig)
  const laterConfig = { ...config, port: 10443 }, laterIdentity = serverIdentity(laterConfig)
  await env.store.saveSessionCredentials(nextIdentity, credentials)
  await env.store.saveSessionCredentials(laterIdentity, credentials)
  env.setConfig(nextConfig); env.queue('HELLO', 'drop')
  const opening = env.auth.connect(); await flush()
  env.setConfig(laterConfig)
  await env.api.logout(); await opening
  assert.equal(await env.store.loadSessionCredentials(nextIdentity), null)
  assert.deepEqual(await env.store.loadSessionCredentials(laterIdentity), credentials)
})

test('manual disconnect and shutdown cancel reconnect; old socket cannot affect a newer login', async t => {
  const env = setup(t); await env.open(); await env.api.login(loginInput)
  const old = env.sockets[0]
  await env.lose(); env.auth.disconnect()
  await env.time.advance(60000); assert.equal(env.sockets.length, 1)
  await env.open(); assert.equal(env.auth.getAuthState().status, 'authenticated')
  env.event('revoked', old); old.emit('close'); await flush()
  assert.equal(env.auth.getAuthState().status, 'authenticated')
  await env.lose(); env.auth.dispose(); await env.time.advance(60000)
  assert.equal(env.sockets.length, 2)
})

test('stale login completion after logout cannot restore User or credentials', async t => {
  const env = setup(t); await env.open()
  let complete
  env.queue('LOGIN', (socket, request) => { complete = () => socket.emit('data', frame({ version: 1,
    type: 'response', request_id: request.request_id, action: 'LOGIN', ok: true, server_time: 1000,
    payload: { user, session: credentials } })) })
  const login = env.api.login(loginInput); await flush()
  await env.api.logout(); complete(); await flush()
  assert.equal((await login).ok, false)
  assert.equal(env.auth.getAuthState().status, 'unauthenticated')
  assert.equal(await env.store.loadSessionCredentials(env.identity), null)
  assert.equal(env.requests.filter(request => request.action === 'LOGOUT').length, 0)
})

test('switching server identity never sends another servers token', async t => {
  const env = setup(t); await env.open(); await env.api.login(loginInput)
  env.auth.disconnect(); env.setConfig({ ...config, port: 9443 }); await env.open()
  assert.equal(env.auth.getAuthState().status, 'unauthenticated')
  assert.equal(env.requests.filter(request => request.action === 'RESUME_SESSION').length, 0)
})

test('expiry uses verified server time, not the Windows wall clock', async t => {
  const env = setup(t)
  env.queue('LOGIN', { user, session: { ...credentials, expires_at: 1002 } })
  await env.open(); assert.equal((await env.api.login(loginInput)).ok, true)
  assert.equal(env.auth.getAuthState().status, 'authenticated')
  await env.time.advance(2000)
  assert.equal(env.auth.getAuthState().status, 'unauthenticated')
  assert.equal(await env.store.loadSessionCredentials(env.identity), null)
})

test('token expiring while offline is removed from RAM and disk and stops retries', async t => {
  const env = setup(t)
  env.queue('LOGIN', { user, session: { ...credentials, expires_at: 1002 } })
  await env.open(); await env.api.login(loginInput); await env.lose()
  env.setConnectError({ code: 'ECONNREFUSED' })
  await env.time.advance(2000)
  assert.equal(await env.store.loadSessionCredentials(env.identity), null)
  assert.deepEqual(fs.readdirSync(env.directory), [])
  assert.equal(env.auth.getAuthState().status, 'unauthenticated')
  assert.equal(env.connection.getConnectionStatus().state, 'disconnected')
  const attempts = env.connectionAttempts()
  await env.time.advance(60000)
  assert.equal(env.connectionAttempts(), attempts)
  env.setConnectError(null); await env.open()
  assert.equal(env.auth.getAuthState().status, 'unauthenticated')
  assert.equal(env.requests.filter(request => request.action === 'RESUME_SESSION').length, 0)
})

test('manual disconnect retains valid credentials but expiry still clears them without reconnect', async t => {
  const env = setup(t)
  env.queue('LOGIN', { user, session: { ...credentials, expires_at: 1002 } })
  await env.open(); await env.api.login(loginInput)
  env.auth.disconnect()
  assert.notEqual(await env.store.loadSessionCredentials(env.identity), null)
  const attempts = env.connectionAttempts()
  await env.time.advance(2000)
  assert.equal(await env.store.loadSessionCredentials(env.identity), null)
  assert.equal(env.connectionAttempts(), attempts)
})

test('a previous servers expiry timer cannot clear the new servers credentials or close its connection', async t => {
  const env = setup(t)
  env.queue('LOGIN', { user, session: { ...credentials, expires_at: 1002 } })
  await env.open(); await env.api.login(loginInput); env.auth.disconnect()
  const nextConfig = { ...config, port: 9443 }
  const { serverIdentity } = env.load('main/auth/session-store.ts')
  env.setConfig(nextConfig); await env.open(); await env.api.login(loginInput)
  await env.time.advance(2000)
  assert.equal(env.auth.getAuthState().status, 'authenticated')
  assert.equal(env.network.state, 'connected')
  assert.deepEqual(await env.store.loadSessionCredentials(serverIdentity(nextConfig)), credentials)
})

test('expiry of the old server does not cancel a pending HELLO to a different server', async t => {
  const env = setup(t)
  env.queue('LOGIN', { user, session: { ...credentials, expires_at: 1002 } })
  await env.open(); await env.api.login(loginInput); env.auth.disconnect()
  let finishHello
  env.setConfig({ ...config, port: 9443 })
  env.queue('HELLO', (socket, request) => {
    finishHello = () => socket.emit('data', frame({ version: 1, type: 'response',
      request_id: request.request_id, action: 'HELLO', ok: true, server_time: 1002, payload: hello }))
  })
  const opening = env.auth.connect(); await flush(); await env.time.advance(2000)
  assert.equal(await env.store.loadSessionCredentials(env.identity), null)
  assert.equal(env.network.state, 'connecting')
  assert.equal(env.sockets.at(-1).destroyed, false)
  finishHello(); assert.equal((await opening).ok, true); await flush()
  assert.equal((await env.api.login(loginInput)).ok, true)
  assert.equal(env.auth.getAuthState().status, 'authenticated')
})

test('reconnect scheduler has bounded exponential delay, jitter, one timer and reset', async () => {
  const time = clock(), load = loader(time)
  const { ReconnectScheduler } = load('main/network/reconnect-scheduler.ts')
  const scheduler = new ReconnectScheduler(() => 0.5)
  let calls = 0
  const task = async () => { ++calls }
  for (const delay of [1250, 2250, 4250, 8250, 15250, 15250]) {
    scheduler.scheduleReconnect(task); scheduler.scheduleReconnect(task)
    const before = calls
    await time.advance(delay - 1); assert.equal(calls, before)
    await time.advance(1); assert.equal(calls, before + 1)
  }
  scheduler.cancelReconnect(true); scheduler.scheduleReconnect(task)
  await time.advance(1250); assert.equal(calls, 7)
  scheduler.scheduleReconnect(task); scheduler.cancelReconnect()
  await time.advance(60000); assert.equal(calls, 7); assert.equal(time.count(), 0)
})
