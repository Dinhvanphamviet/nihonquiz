const assert = require('node:assert/strict')
const fs = require('node:fs')
const os = require('node:os')
const path = require('node:path')
const { rootCertificates } = require('node:tls')
const { test } = require('node:test')
const ts = require('typescript')

function loader(mocks = {}) {
  const modules = new Map()
  return function load(file) {
    file = path.resolve(__dirname, '../src', file)
    if (modules.has(file)) return modules.get(file).exports
    const module = { exports: {} }; modules.set(file, module)
    const code = ts.transpileModule(fs.readFileSync(file, 'utf8'), {
      compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 },
    }).outputText
    const requireLocal = name => Object.hasOwn(mocks, name) ? mocks[name]
      : name.startsWith('@shared/') ? load(`shared/${name.slice(8)}.ts`)
      : name.startsWith('.') ? load(path.resolve(path.dirname(file), `${name}.ts`)) : require(name)
    new Function('require', 'module', 'exports', code)(requireLocal, module, module.exports)
    return module.exports
  }
}
function setup(t, io) {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'nihonquiz-settings-'))
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }))
  fs.writeFileSync(path.join(directory, 'ca.pem'), rootCertificates[0])
  const file = path.join(directory, 'connection-settings.json'), envFile = path.join(directory, '.env')
  const environment = { NIHONQUIZ_HOST: 'env.example', NIHONQUIZ_PORT: '8443' }
  fs.writeFileSync(envFile, 'NIHONQUIZ_HOST=file.example\nNIHONQUIZ_PORT=9443\nNIHONQUIZ_CA_PATH=./ca.pem\nNIHONQUIZ_SERVER_NAME=localhost\n')
  const load = loader(io ? { 'node:fs': io } : {})
  const { ConnectionSettingsStore } = load('main/connection-settings.ts')
  return { directory, file, envFile, environment, load, ConnectionSettingsStore,
    store: new ConnectionSettingsStore(file, envFile, environment) }
}

test('endpoint validation accepts IP/DNS/IPv6 and rejects URLs, malformed IPs, noninteger ports and extra TLS fields', () => {
  const { normalizeConnectionSettings: normalize } = loader()('shared/validation.ts')
  for (const host of ['127.0.0.1', '192.168.1.10', 'localhost', 'quiz.local', '::1', '2001:db8::1']) {
    assert.deepEqual(normalize({ host: ` ${host} `, port: 8443 }), { ok: true, value: { host, port: 8443 } })
  }
  for (const host of ['', 'https://localhost', 'localhost:8443', '999.1.2.3', '127.00.0.1', '-host', 'a/b', 'host\0name', '[::1]']) {
    assert.equal(normalize({ host, port: 8443 }).ok, false)
  }
  for (const port of [0, 65536, -1, 1.5, NaN, Infinity, '8443', null]) assert.equal(normalize({ host: 'localhost', port }).ok, false)
  for (const extra of [{ rejectUnauthorized: false }, { ca: 'private' }, { serverName: 'other' }, { resume_token: 'secret' }]) {
    assert.equal(normalize({ host: 'localhost', port: 8443, ...extra }).ok, false)
  }
})

test('UI endpoint persists across instances, overrides only host/port and leaves TLS/environment untouched', t => {
  const env = setup(t), original = fs.readFileSync(env.envFile, 'utf8')
  assert.equal(env.store.get(), null)
  env.store.save({ host: ' 192.168.1.10 ', port: 12345 })
  const fresh = new env.ConnectionSettingsStore(env.file, env.envFile, env.environment)
  assert.deepEqual(fresh.get(), { host: '192.168.1.10', port: 12345 })
  assert.deepEqual(JSON.parse(fs.readFileSync(env.file, 'utf8')), fresh.get())
  const config = fresh.loadConfig()
  assert.equal(config.host, '192.168.1.10'); assert.equal(config.port, 12345)
  assert.equal(config.serverName, 'localhost'); assert.deepEqual(config.ca, Buffer.from(rootCertificates[0]))
  assert.equal(fs.readFileSync(env.envFile, 'utf8'), original)
  assert.deepEqual(env.environment, { NIHONQUIZ_HOST: 'env.example', NIHONQUIZ_PORT: '8443' })
  assert.deepEqual(Object.keys(fresh.get()).sort(), ['host', 'port'])
})

test('bad/corrupted settings can be replaced explicitly, while missing trust material still prevents TLS connections', t => {
  const env = setup(t)
  for (const content of ['{', JSON.stringify({ host: 'localhost', port: 8443, ca: 'fake' }), 'x'.repeat(4097)]) {
    fs.writeFileSync(env.file, content)
    assert.throws(() => env.store.get(), { code: 'CONFIGURATION_ERROR' })
    env.store.save({ host: 'localhost', port: 8443 }); assert.equal(env.store.get().host, 'localhost')
  }
  fs.unlinkSync(path.join(env.directory, 'ca.pem'))
  assert.throws(() => env.store.loadConfig(), { code: 'CONFIGURATION_ERROR' })
  assert.deepEqual(env.store.get(), { host: 'localhost', port: 8443 })
})

test('failed atomic save keeps the previous endpoint and removes temporary files', t => {
  let failRename = false
  const env = setup(t, { ...fs, renameSync(...args) { if (failRename) throw Object.assign(new Error('private path'), { code: 'EACCES' }); return fs.renameSync(...args) } })
  env.store.save({ host: 'first.example', port: 8443 }); failRename = true
  assert.throws(() => env.store.save({ host: 'second.example', port: 9443 }), { code: 'EACCES' })
  assert.deepEqual(env.store.get(), { host: 'first.example', port: 8443 })
  assert.equal(fs.readdirSync(env.directory).some(name => name.endsWith('.tmp')), false)
})

test('settings IPC validates sender/payload, saves before reconnect and rejects overlapping switches', async t => {
  const handlers = new Map(), calls = []
  const frame = { url: 'file:///app/index.html#/login' }
  const window = { isDestroyed: () => false, webContents: { mainFrame: frame, isDestroyed: () => false, send() {} } }
  const event = { sender: window.webContents, senderFrame: frame }
  let finish
  const auth = { onAuthState: () => () => {}, disconnect() { calls.push('disconnect') },
    connect() { calls.push('connect'); return new Promise(resolve => { finish = resolve }) } }
  const connection = { getConnectionStatus: () => ({ state: 'connected', message: null }), onConnectionStatus: () => () => {} }
  const settings = { get: () => ({ host: 'localhost', port: 8443 }), save(value) { calls.push(value) } }
  const load = loader({ electron: { app: { getVersion: () => 'test' }, ipcMain: {
    handle: (channel, handler) => handlers.set(channel, handler), removeHandler: channel => handlers.delete(channel),
  } } })
  t.after(load('main/ipc/ipc-handlers.ts').registerIpcHandlers(connection, () => window, 'file:///app/index.html', auth, settings))
  const get = handlers.get('connection:get-settings'), save = handlers.get('connection:save-and-connect')
  assert.deepEqual(get(event), { ok: true, data: { host: 'localhost', port: 8443 } })
  assert.throws(() => get({ ...event, sender: {} }), /Invalid IPC sender/)
  assert.throws(() => save({ ...event, senderFrame: { url: frame.url } }, { host: 'localhost', port: 8443 }), /Invalid IPC sender/)
  for (const input of [undefined, { host: 'localhost', port: 0 }, { host: 'localhost', port: 8443, ca: 'fake' }]) {
    assert.equal((await save(event, input)).error.code, 'INVALID_PAYLOAD')
  }
  assert.equal(calls.length, 0)
  const pending = save(event, { host: ' 192.168.1.10 ', port: 9443 })
  assert.deepEqual(calls, [{ host: '192.168.1.10', port: 9443 }, 'disconnect', 'connect'])
  assert.equal((await save(event, { host: 'other.example', port: 9443 })).error.code, 'INVALID_STATE')
  assert.equal(handlers.get('connection:connect')(event).error.code, 'INVALID_STATE')
  handlers.get('connection:disconnect')(event)
  assert.equal(calls.at(-1), 'disconnect')
  finish({ ok: true, data: { state: 'connected', message: null } }); assert.equal((await pending).ok, true)
  const config = { host: '192.168.1.10', port: 9443, serverName: 'localhost', ca: Buffer.from(rootCertificates[0]) }
  settings.loadConfig = () => config
  connection.getServerIdentity = () => load('main/auth/session-store.ts').serverIdentity(config)
  calls.length = 0
  const same = save(event, { host: config.host, port: config.port })
  assert.deepEqual(calls, [{ host: config.host, port: config.port }, 'connect'])
  finish({ ok: true, data: { state: 'connected', message: null } }); await same
  settings.save = () => { throw new Error('private filesystem path') }
  calls.length = 0
  const failed = await save(event, { host: 'other.example', port: 9443 })
  assert.equal(failed.error.code, 'SETTINGS_STORAGE_ERROR'); assert.deepEqual(calls, [])
  assert.doesNotMatch(JSON.stringify(failed), /private|filesystem|path/)
})
