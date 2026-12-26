const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')
const os = require('node:os')
const { EventEmitter } = require('node:events')
const { test } = require('node:test')
const tls = require('node:tls')
const ts = require('typescript')

function clock() {
  let now = 0, id = 0
  const timers = new Map()
  return {
    now: () => now,
    setTimeout: (fn, delay) => { const key = ++id; timers.set(key, { fn, at: now + delay }); return key },
    clearTimeout: key => timers.delete(key),
    async advance(ms) {
      const target = now + ms
      let count = 0
      for (;;) {
        const next = [...timers.entries()].filter(([, timer]) => timer.at <= target).sort((a, b) => a[1].at - b[1].at)[0]
        if (!next) break
        assert.ok(++count < 10000, 'timer loop must make progress')
        now = next[1].at; timers.delete(next[0]); next[1].fn()
        await Promise.resolve(); await Promise.resolve()
      }
      now = target
      await Promise.resolve(); await Promise.resolve()
    },
    count: () => timers.size,
  }
}

class Socket extends EventEmitter {
  authorized = true
  destroyed = false
  writableLength = 0
  writable = true
  writes = []
  callbacks = []
  write(bytes, callback) {
    this.writes.push(Buffer.from(bytes)); this.callbacks.push(callback)
    if (!this.writable) this.writableLength += bytes.length
    return this.writable
  }
  setNoDelay() { return this }
  destroy() { this.destroyed = true; return this }
  drain() {
    this.writableLength = 0
    for (const callback of this.callbacks.splice(0)) callback()
    this.emit('drain')
  }
}

function setup(t, connectError) {
  const time = clock(), sockets = [], options = [], modules = new Map()
  function load(file) {
    file = path.resolve(file)
    if (modules.has(file)) return modules.get(file).exports
    const module = { exports: {} }; modules.set(file, module)
    const source = ts.transpileModule(fs.readFileSync(file, 'utf8'), {
      compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 },
    }).outputText
    const localRequire = name => {
      if (name.startsWith('.')) return load(path.resolve(path.dirname(file), `${name}.ts`))
      if (name === 'node:perf_hooks') return { performance: { now: time.now } }
      if (name === 'node:tls') return { ...tls, connect: config => {
        options.push(config)
        if (connectError) throw connectError
        const socket = new Socket(); sockets.push(socket); return socket
      } }
      return require(name)
    }
    new Function('exports', 'require', 'module', 'setTimeout', 'clearTimeout', source)(
      module.exports, localRequire, module, time.setTimeout, time.clearTimeout)
    return module.exports
  }
  const root = path.join(__dirname, '../src/main')
  const { TcpClient, MAX_UNCERTAIN_HISTORY } = load(path.join(root, 'network/tcp-client.ts'))
  const { RequestBroker, RequestError, MAX_TRACKED_REQUESTS } = load(path.join(root, 'network/request-broker.ts'))
  const { ProtocolError } = load(path.join(root, 'network/protocol-codec.ts'))
  const { loadConnectionConfig } = load(path.join(root, 'config.ts'))
  const client = new TcpClient({ client_name: 'Test', client_version: '1' })
  const config = { host: '127.0.0.1', port: 8443, ca: Buffer.from(tls.rootCertificates[0]), serverName: 'localhost' }
  t.after(() => { client.dispose(); assert.equal(time.count(), 0) })
  return { client, config, sockets, options, time, RequestBroker, RequestError, ProtocolError, loadConnectionConfig, MAX_UNCERTAIN_HISTORY, MAX_TRACKED_REQUESTS }
}

const hello = { protocol_version: 1, max_frame_bytes: 1048576, heartbeat_interval_seconds: 20, idle_timeout_seconds: 60 }
const user = { id: 1, username: 'viet', display_name: 'Việt', role: 'user' }
const request = (socket, index = socket.writes.length - 1) => JSON.parse(socket.writes[index].subarray(4).toString())
function frame(message) {
  const bytes = Buffer.from(JSON.stringify(message)), header = Buffer.alloc(4)
  header.writeUInt32BE(bytes.length)
  return Buffer.concat([header, bytes])
}
function response(req, payload = {}) {
  return { version: 1, type: 'response', request_id: req.request_id, action: req.action, ok: true, server_time: 100, payload }
}
const reply = (socket, req, payload = {}) => socket.emit('data', frame(response(req, payload)))

test('status observers follow verified HELLO, report remote failure once and ignore old sockets', async t => {
  const env = setup(t), states = []
  env.client.subscribeStatus(() => { throw new Error('observer failure') })
  const off = env.client.subscribeStatus((state, error) => states.push([state, error?.code]))
  const opening = env.client.connectTransport(env.config), socket = env.sockets.at(-1)
  assert.deepEqual(states, [['connecting', undefined]])
  socket.emit('secureConnect')
  assert.equal(states.length, 1)
  reply(socket, request(socket), hello); await opening
  assert.deepEqual(states.at(-1), ['connected', undefined])
  socket.emit('error', new Error('private TLS details'))
  assert.deepEqual(states.at(-1), ['disconnected', 'CONNECTION_ERROR'])
  const count = states.length
  socket.emit('close'); socket.emit('secureConnect'); assert.equal(states.length, count)
  await connect(env)
  socket.emit('error', new Error('stale')); assert.equal(states.at(-1)[0], 'connected')
  off(); off(); const after = states.length
  env.client.disconnectTransport(); assert.equal(states.length, after)
})

test('status observer can cancel opening or close after HELLO without retaining timers or decoding further', async t => {
  const env = setup(t)
  const off = env.client.subscribeStatus(state => { if (state === 'connecting') env.client.disconnectTransport() })
  await assert.rejects(env.client.connectTransport(env.config), { code: 'CONNECTION_CLOSED' })
  assert.equal(env.time.count(), 0); off()
  const opening = env.client.connectTransport(env.config), socket = env.sockets.at(-1)
  socket.emit('secureConnect')
  let events = 0
  env.client.subscribeEvent('ROOM_LIST_UPDATED', () => { ++events })
  env.client.subscribeStatus(state => { if (state === 'connected') env.client.disconnectTransport() })
  socket.emit('data', Buffer.concat([frame(response(request(socket), hello)), frame({
    version: 1, type: 'event', event: 'ROOM_LIST_UPDATED', server_time: 100, payload: {},
  })]))
  await assert.rejects(opening, { code: 'CONNECTION_CLOSED' })
  assert.equal(events, 0); assert.equal(env.time.count(), 0)
})

async function connect(env) {
  const opening = env.client.connectTransport(env.config), socket = env.sockets.at(-1)
  socket.emit('secureConnect')
  assert.equal(request(socket).action, 'HELLO')
  reply(socket, request(socket), hello)
  assert.deepEqual(await opening, hello)
  return socket
}

test('configuration requires valid host/port and explicit valid CA, including Windows paths', t => {
  const env = setup(t), directory = fs.mkdtempSync(path.join(os.tmpdir(), 'nihonquiz-t05-config-'))
  const file = path.join(directory, 'test-ca.pem')
  const load = values => env.loadConnectionConfig(values, path.join(directory, '.env'))
  t.after(() => { fs.unlinkSync(file); fs.rmdirSync(directory) })
  fs.writeFileSync(file, tls.rootCertificates[0])
  const cfg = load({ NIHONQUIZ_CA_PATH: file })
  assert.equal(cfg.host, 'localhost'); assert.equal(cfg.port, 8443); assert.equal(cfg.serverName, 'localhost')
  assert.deepEqual(cfg.ca, Buffer.from(tls.rootCertificates[0]))
  assert.equal(load({ NIHONQUIZ_CA_PATH: file, NIHONQUIZ_HOST: '::1', NIHONQUIZ_PORT: '9999',
    NIHONQUIZ_SERVER_NAME: 'localhost' }).port, 9999)
  for (const patch of [{ NIHONQUIZ_CA_PATH: undefined, NIHONQUIZ_HOST: 'localhost' }, { NIHONQUIZ_PORT: '0' }, { NIHONQUIZ_PORT: '65536' },
    { NIHONQUIZ_PORT: '1.5' }, { NIHONQUIZ_HOST: 'https://localhost' }, { NIHONQUIZ_SERVER_NAME: '' }]) {
    assert.throws(() => load({ NIHONQUIZ_CA_PATH: file, ...patch }), env.RequestError)
  }
  fs.writeFileSync(file, 'not a certificate')
  assert.throws(() => load({ NIHONQUIZ_CA_PATH: file }), env.RequestError)
})

test('.env is optional, resolves relative CA paths and gives process environment precedence without mutation', t => {
  const env = setup(t), directory = fs.mkdtempSync(path.join(os.tmpdir(), 'nihonquiz-t05-env-'))
  const file = path.join(directory, '.env'), ca = path.join(directory, 'CA with spaces.pem')
  t.after(() => { fs.unlinkSync(file); fs.unlinkSync(ca); fs.rmdirSync(directory) })
  assert.equal(env.loadConnectionConfig({}, file), null)
  fs.writeFileSync(ca, tls.rootCertificates[0])
  fs.writeFileSync(file, '# Local connection\nNIHONQUIZ_HOST=127.0.0.1\nNIHONQUIZ_PORT=9000\nNIHONQUIZ_SERVER_NAME=localhost\nNIHONQUIZ_CA_PATH="CA with spaces.pem"\n')
  const loaded = env.loadConnectionConfig({}, file)
  assert.equal(loaded.port, 9000); assert.equal(loaded.serverName, 'localhost')
  assert.deepEqual(loaded.ca, Buffer.from(tls.rootCertificates[0]))
  const variables = { NIHONQUIZ_PORT: '8443' }
  assert.equal(env.loadConnectionConfig(variables, file).port, 8443)
  assert.deepEqual(variables, { NIHONQUIZ_PORT: '8443' })
  assert.throws(() => env.loadConnectionConfig({ NIHONQUIZ_PORT: '' }, file), env.RequestError)
  assert.throws(() => env.loadConnectionConfig({}, directory), env.RequestError)
  fs.writeFileSync(file, 'NIHONQUIZ_HOST=localhost\n')
  assert.throws(() => env.loadConnectionConfig({}, file), env.RequestError)
  fs.writeFileSync(file, '# No configuration\n')
  assert.equal(env.loadConnectionConfig({}, file), null)
})

test('verified TLS then HELLO are mandatory, with one connection and no early credentials', async t => {
  const env = setup(t), opening = env.client.connectTransport(env.config), socket = env.sockets[0]
  await assert.rejects(env.client.sendRequest('LOGIN', { username: 'viet', password: 'secret-value' }), { code: 'INVALID_STATE' })
  await assert.rejects(env.client.connectTransport(env.config), { code: 'INVALID_STATE' })
  assert.equal(socket.writes.length, 0)
  assert.equal(env.options[0].rejectUnauthorized, true)
  assert.equal(env.options[0].servername, 'localhost')
  assert.equal(env.options[0].minVersion, 'TLSv1.2')
  socket.emit('secureConnect')
  await assert.rejects(env.client.sendRequest('PING', {}), { code: 'INVALID_STATE' })
  reply(socket, request(socket), hello); await opening
  await assert.rejects(env.client.sendRequest('HELLO', { client_name: 'Test', client_version: '1' }), { code: 'INVALID_STATE' })
  const ping = env.client.sendRequest('PING', {}); reply(socket, request(socket)); assert.deepEqual(await ping, {})
})

test('TLS failure and both TLS/HELLO timeout reject opening and clean all timers', async t => {
  const env = setup(t)
  let opening = env.client.connectTransport(env.config)
  let rejected = assert.rejects(opening, { code: 'CONNECT_TIMEOUT' })
  await env.time.advance(15000); await rejected
  assert.equal(env.sockets[0].destroyed, true)
  opening = env.client.connectTransport(env.config)
  rejected = assert.rejects(opening, { code: 'TLS_ERROR' })
  env.sockets.at(-1).authorized = false; env.sockets.at(-1).emit('secureConnect'); await rejected
  opening = env.client.connectTransport(env.config)
  rejected = assert.rejects(opening, { code: 'REQUEST_TIMEOUT' })
  env.sockets.at(-1).emit('secureConnect')
  await env.time.advance(15000); await rejected
  assert.equal(env.client.state, 'disconnected')
  assert.equal(env.time.count(), 0)
})

test('network and DNS failures before verified TLS are connection errors, not certificate failures', async t => {
  const env = setup(t), observed = []
  env.client.subscribeStatus((state, error) => { if (error) observed.push(error.code) })
  const failures = ['ECONNREFUSED', 'ENOTFOUND', 'EAI_AGAIN', 'ENETUNREACH', 'EHOSTUNREACH', 'ECONNRESET', 'EPIPE', undefined]
  for (const code of failures) {
    const opening = env.client.connectTransport(env.config), socket = env.sockets.at(-1)
    const rejected = assert.rejects(opening, error => error.code === 'CONNECTION_ERROR'
      && !error.outcomeUnknown && !error.message.includes('private'))
    socket.emit('error', Object.assign(new Error('private host and certificate'), { code }))
    await rejected
    assert.equal(socket.writes.length, 0); assert.equal(socket.destroyed, true)
    assert.equal(env.client.state, 'disconnected'); assert.equal(env.time.count(), 0)
  }
  const opening = env.client.connectTransport(env.config), rejected = assert.rejects(opening, { code: 'CONNECTION_ERROR' })
  env.sockets.at(-1).emit('error', new AggregateError([
    Object.assign(new Error('private IPv4'), { code: 'ECONNREFUSED' }),
    Object.assign(new Error('private IPv6'), { code: 'ENETUNREACH' }),
  ]))
  await rejected
  assert.equal(observed.every(code => code === 'CONNECTION_ERROR'), true)
  await connect(env)
})

test('certificate, hostname and TLS negotiation errors remain TLS_ERROR before and after secureConnect', async t => {
  const env = setup(t)
  const codes = ['CERT_HAS_EXPIRED', 'CERT_NOT_YET_VALID', 'DEPTH_ZERO_SELF_SIGNED_CERT',
    'SELF_SIGNED_CERT_IN_CHAIN', 'UNABLE_TO_GET_ISSUER_CERT_LOCALLY', 'UNABLE_TO_VERIFY_LEAF_SIGNATURE',
    'INVALID_CA', 'HOSTNAME_MISMATCH', 'ERR_TLS_CERT_ALTNAME_INVALID', 'ERR_TLS_CERT_ALTNAME_FORMAT',
    'ERR_SSL_WRONG_VERSION_NUMBER', 'ERR_OSSL_PEM_NO_START_LINE']
  for (const secure of [false, true]) {
    for (const code of codes) {
      const opening = env.client.connectTransport(env.config), socket = env.sockets.at(-1)
      const rejected = assert.rejects(opening, error => error.code === 'TLS_ERROR'
        && !error.message.includes('private') && !error.outcomeUnknown)
      if (secure) socket.emit('secureConnect')
      socket.emit('error', Object.assign(new Error('private certificate details'), { code }))
      await rejected
      assert.equal(socket.destroyed, true); assert.equal(env.client.state, 'disconnected')
      assert.equal(env.time.count(), 0)
    }
  }
})

test('system timeout during opening stays CONNECT_TIMEOUT, but a later socket timeout is a connection error', async t => {
  const env = setup(t)
  const opening = env.client.connectTransport(env.config), rejected = assert.rejects(opening, { code: 'CONNECT_TIMEOUT' })
  env.sockets.at(-1).emit('error', Object.assign(new Error('private endpoint'), { code: 'ETIMEDOUT' }))
  await rejected
  const socket = await connect(env), ping = env.client.sendRequest('PING', {})
  const failed = assert.rejects(ping, { code: 'CONNECTION_ERROR', outcomeUnknown: true })
  socket.emit('error', Object.assign(new Error('private endpoint'), { code: 'ETIMEDOUT' }))
  await failed
  assert.equal(env.time.count(), 0)
})

test('synchronous TLS setup and connection errors use the same safe classification', async t => {
  for (const [code, expected] of [['ERR_OSSL_PEM_NO_START_LINE', 'TLS_ERROR'], ['ECONNREFUSED', 'CONNECTION_ERROR'],
    ['ETIMEDOUT', 'CONNECT_TIMEOUT'], [undefined, 'CONNECTION_ERROR']]) {
    const env = setup(t, Object.assign(new Error('private CA and host'), { code }))
    await assert.rejects(env.client.connectTransport(env.config), error => error.code === expected
      && !error.message.includes('private') && !error.outcomeUnknown)
    assert.equal(env.client.state, 'disconnected'); assert.equal(env.time.count(), 0)
    assert.equal(env.sockets.length, 0)
  }
})

test('interleaved events and responses correlate by ID/action, including remote errors', async t => {
  const env = setup(t), socket = await connect(env), received = []
  env.client.subscribeEvent('ROOM_UPDATED', payload => received.push(payload.exam_id))
  const ping = env.client.sendRequest('PING', {}), pingId = request(socket)
  const profile = env.client.sendRequest('GET_PROFILE', {}), profileId = request(socket)
  socket.emit('data', Buffer.concat([
    frame(response(profileId, { user })),
    frame({ version: 1, type: 'event', server_time: 100, event: 'ROOM_UPDATED', payload: { exam_id: 7 } }),
    frame(response(pingId)),
  ]))
  assert.deepEqual(await profile, { user }); assert.deepEqual(await ping, {}); assert.deepEqual(received, [7])
  const failed = env.client.sendRequest('GET_PROFILE', {})
  const rejected = assert.rejects(failed, error => error.code === 'FUTURE_ERROR' && !error.outcomeUnknown && error.details.extra === 1)
  socket.emit('data', frame({ ...response(request(socket)), ok: false, payload: undefined,
    error: { code: 'FUTURE_ERROR', message: 'Failure', details: { extra: 1 } } }))
  await rejected; assert.equal(env.client.state, 'connected')
})

test('unknown ID, wrong action and duplicate response close the connection', async t => {
  const env = setup(t)
  for (const kind of ['unknown', 'action', 'duplicate']) {
    const socket = await connect(env)
    const pending = env.client.sendRequest('PING', {}), req = request(socket)
    const rejected = kind === 'duplicate' ? null : assert.rejects(pending, { code: 'PROTOCOL_ERROR', outcomeUnknown: true })
    if (kind === 'duplicate') { reply(socket, req); await pending }
    socket.emit('data', frame({ ...response(req), ...(kind === 'unknown' ? { request_id: 'never-sent' } : kind === 'action' ? { action: 'LOGOUT' } : {}) }))
    if (rejected) await rejected
    assert.equal(env.client.state, 'disconnected')
  }
})

test('request timeout remains unknown, late response is recognized and cannot settle a new request', async t => {
  const env = setup(t), socket = await connect(env)
  const old = env.client.sendRequest('GET_PROFILE', {}), oldReq = request(socket)
  const rejected = assert.rejects(old, error => error.code === 'REQUEST_TIMEOUT' && error.outcomeUnknown &&
    error.request.requestId === oldReq.request_id && !JSON.stringify(error).includes('password'))
  await env.time.advance(15000); await rejected
  assert.equal(env.client.getUncertainRequests().length, 1)
  const next = env.client.sendRequest('GET_PROFILE', {}), nextReq = request(socket)
  assert.notEqual(oldReq.request_id, nextReq.request_id)
  reply(socket, oldReq, { user })
  assert.equal(env.client.state, 'connected')
  reply(socket, nextReq, { user }); assert.deepEqual(await next, { user })
  assert.equal(env.client.getUncertainRequests().length, 0)
})

test('backpressure waits for drain without resending the accepted frame', async t => {
  const env = setup(t), socket = await connect(env)
  socket.writable = false
  const first = env.client.sendRequest('PING', {}), firstReq = request(socket)
  const count = socket.writes.length
  const second = env.client.sendRequest('GET_PROFILE', {})
  assert.equal(socket.writes.length, count)
  socket.writable = true; socket.drain()
  assert.equal(socket.writes.length, count + 1)
  const secondReq = request(socket)
  assert.equal(secondReq.action, 'GET_PROFILE')
  reply(socket, firstReq); reply(socket, secondReq, { user })
  assert.deepEqual(await first, {}); assert.deepEqual(await second, { user })
})

test('unsent expired requests are not written after drain and are not classified as unknown', async t => {
  const env = setup(t), socket = await connect(env)
  socket.writable = false
  const first = env.client.sendRequest('PING', {}), firstReq = request(socket)
  const second = env.client.sendRequest('GET_PROFILE', {}), count = socket.writes.length
  const firstFailure = assert.rejects(first, { code: 'REQUEST_TIMEOUT', outcomeUnknown: true })
  const secondFailure = assert.rejects(second, { code: 'REQUEST_TIMEOUT', outcomeUnknown: false })
  await env.time.advance(15000); await Promise.all([firstFailure, secondFailure])
  socket.writable = true; socket.drain()
  assert.equal(socket.writes.length, count)
  reply(socket, firstReq); assert.equal(env.client.state, 'connected')
})

test('4 MiB limit includes Node buffers and queued frames, closes and rejects all pending', async t => {
  const env = setup(t), socket = await connect(env)
  socket.writable = false
  const promises = []
  for (let i = 0; i < 5; ++i) promises.push(env.client.sendRequest('PING', { padding: 'x'.repeat(900000) }))
  const results = await Promise.allSettled(promises)
  assert.equal(env.client.state, 'disconnected'); assert.equal(socket.destroyed, true)
  assert.equal(results.every(result => result.status === 'rejected' && result.reason.code === 'QUEUE_OVERFLOW'), true)
  assert.equal(results[0].reason.outcomeUnknown, true)
  assert.equal(results.slice(1).every(result => !result.reason.outcomeUnknown), true)
})

test('old socket callbacks cannot change a newer connection or apply old responses', async t => {
  const env = setup(t), oldSocket = await connect(env)
  const pending = env.client.sendRequest('GET_PROFILE', {}), oldReq = request(oldSocket)
  const rejected = assert.rejects(pending, { code: 'CONNECTION_CLOSED', outcomeUnknown: true })
  env.client.disconnectTransport(); await rejected
  const socket = await connect(env)
  for (const event of ['error', 'close', 'end', 'drain', 'secureConnect']) oldSocket.emit(event, new Error('stale'))
  reply(oldSocket, oldReq, { user })
  for (const callback of oldSocket.callbacks) callback(new Error('stale write'))
  assert.equal(env.client.state, 'connected')
  const ping = env.client.sendRequest('PING', {}); reply(socket, request(socket)); await ping
  assert.equal(env.client.getUncertainRequests().some(item => item.requestId === oldReq.request_id), true)
})

test('partial frame deadline starts at first byte and is not extended by more bytes', async t => {
  const env = setup(t), socket = await connect(env)
  env.client.stopHeartbeat()
  socket.emit('data', Buffer.from([0])); await env.time.advance(1000)
  const pending = env.client.sendRequest('PING', {}), rejected = assert.rejects(pending, { code: 'FRAME_TIMEOUT' })
  await env.time.advance(9000)
  socket.emit('data', Buffer.from([0])); await env.time.advance(5000); await rejected
  assert.equal(env.client.state, 'disconnected')
})

test('split/coalesced frames reset the next incomplete frame deadline, EOF never leaves pending', async t => {
  const env = setup(t), socket = await connect(env)
  env.client.stopHeartbeat()
  const pending = env.client.sendRequest('PING', {}), bytes = frame(response(request(socket)))
  socket.emit('data', bytes.subarray(0, 2)); await env.time.advance(5000)
  socket.emit('data', Buffer.concat([bytes.subarray(2), Buffer.from([0])]))
  await pending; await env.time.advance(10000)
  assert.equal(env.client.state, 'connected')
  const next = env.client.sendRequest('PING', {}), rejected = assert.rejects(next, { code: 'CONNECTION_CLOSED', outcomeUnknown: true })
  socket.emit('end'); await rejected
  assert.equal(env.time.count(), 0)
})

test('heartbeat follows outgoing idle, stays single and disconnects if PING times out', async t => {
  const env = setup(t), socket = await connect(env)
  env.client.startHeartbeat(); env.client.startHeartbeat()
  await env.time.advance(19000)
  const ping = env.client.sendRequest('PING', {}); reply(socket, request(socket)); await ping
  const count = socket.writes.length
  await env.time.advance(19000); assert.equal(socket.writes.length, count)
  await env.time.advance(1000); assert.equal(socket.writes.length, count + 1)
  assert.equal(request(socket).action, 'PING')
  await env.time.advance(15000)
  assert.equal(env.client.state, 'disconnected'); assert.equal(env.time.count(), 0)
})

test('unknown events are ignored, listener errors isolated and unsubscribe is idempotent', async t => {
  const env = setup(t), socket = await connect(env), received = []
  env.client.subscribeEvent('ROOM_UPDATED', () => { throw new Error('listener') })
  env.client.subscribeEvent('ROOM_UPDATED', async () => { throw new Error('async listener') })
  const unsubscribe = env.client.subscribeEvent('ROOM_LIST_UPDATED', () => {})
  unsubscribe()
  env.client.subscribeEvent('ROOM_LIST_UPDATED', () => received.push('list'))
  unsubscribe()
  env.client.subscribeEvent('ROOM_UPDATED', payload => received.push(payload.exam_id))
  const event = (name, payload) => frame({ version: 1, type: 'event', server_time: 100, event: name, payload })
  socket.emit('data', Buffer.concat([event('FUTURE_EVENT', {}), event('ROOM_UPDATED', { exam_id: 2 }), event('ROOM_LIST_UPDATED', {})]))
  await Promise.resolve(); assert.deepEqual(received, [2, 'list'])
  const ping = env.client.sendRequest('PING', {}); reply(socket, request(socket)); await ping
  assert.equal(env.client.state, 'connected')
})

test('malformed protocol stops the rest of the current batch and rejects pending', async t => {
  const env = setup(t), socket = await connect(env), received = []
  env.client.subscribeEvent('ROOM_UPDATED', payload => received.push(payload))
  const pending = env.client.sendRequest('PING', {}), rejected = assert.rejects(pending, { code: 'PROTOCOL_ERROR' })
  socket.emit('data', Buffer.concat([
    frame({ ...response(request(socket)), server_time: '100' }),
    frame({ version: 1, type: 'event', event: 'ROOM_UPDATED', server_time: 100, payload: { exam_id: 1 } }),
  ]))
  await rejected; assert.deepEqual(received, []); assert.equal(env.client.state, 'disconnected')
})

test('disconnect during TLS rejects opening and ignores a late secureConnect callback', async t => {
  const env = setup(t), opening = env.client.connectTransport(env.config), old = env.sockets[0]
  const rejected = assert.rejects(opening, { code: 'CONNECTION_CLOSED' })
  env.client.disconnectTransport(); await rejected
  const next = env.client.connectTransport(env.config), socket = env.sockets.at(-1)
  old.emit('secureConnect'); old.emit('error', new Error('old TLS failure'))
  assert.equal(old.writes.length, 0); assert.equal(env.client.state, 'connecting')
  socket.emit('secureConnect'); reply(socket, request(socket), hello); await next
  assert.equal(env.client.state, 'connected')
})

test('HELLO response and an event in the same chunk finish handshake before event dispatch', async t => {
  const env = setup(t), received = []
  env.client.subscribeEvent('ROOM_UPDATED', payload => {
    assert.equal(env.client.state, 'connected'); received.push(payload.exam_id)
  })
  const opening = env.client.connectTransport(env.config), socket = env.sockets[0]
  socket.emit('secureConnect')
  socket.emit('data', Buffer.concat([
    frame(response(request(socket), hello)),
    frame({ version: 1, type: 'event', event: 'ROOM_UPDATED', server_time: 100, payload: { exam_id: 3 } }),
  ]))
  await opening; assert.deepEqual(received, [3])
})

test('invalid/oversized requests are rejected locally without sending and without losing the connection', async t => {
  const env = setup(t), socket = await connect(env), before = socket.writes.length
  await assert.rejects(env.client.sendRequest('CREATE_ROOM', { config: {
    exam_format: 'custom', selection_mode: 'total', topic_id: NaN, jlpt_level: null, duration_seconds: 900,
    difficulty_quotas: { '1': 1, '2': 0, '3': 0, '4': 0, '5': 0 },
  } }), { code: 'INVALID_PAYLOAD', outcomeUnknown: false })
  await assert.rejects(env.client.sendRequest('PING', { padding: 'x'.repeat(1048576) }), { code: 'PAYLOAD_TOO_LARGE', outcomeUnknown: false })
  assert.equal(socket.writes.length, before); assert.equal(env.client.state, 'connected')
})

test('failure metadata retains only ID/action/generation across later connection failures', async t => {
  const env = setup(t), socket = await connect(env)
  const password = 'private-password-for-review'
  const pending = env.client.sendRequest('LOGIN', { username: 'viet', password })
  const req = request(socket), rejected = assert.rejects(pending, { outcomeUnknown: true })
  socket.emit('error', new Error(password)); await rejected
  const opening = env.client.connectTransport(env.config), failed = assert.rejects(opening, { code: 'TLS_ERROR' })
  env.sockets.at(-1).emit('error', Object.assign(new Error('next failure'), { code: 'CERT_HAS_EXPIRED' })); await failed
  const records = env.client.getUncertainRequests()
  assert.equal(records.some(item => item.requestId === req.request_id), true)
  assert.equal(JSON.stringify(records).includes(password), false)
  assert.deepEqual(Object.keys(records[0]).sort(), ['action', 'generation', 'requestId'])
})

test('broker rejects a response for a request that has not been handed to the socket', async t => {
  const env = setup(t)
  let unsent
  const broker = new env.RequestBroker(1, bytes => { unsent = JSON.parse(bytes.subarray(4).toString()) }, env.time.now)
  const pending = broker.sendRequest('PING', {}), rejected = assert.rejects(pending, { outcomeUnknown: false })
  assert.throws(() => broker.handleResponse(response(unsent)), env.ProtocolError)
  broker.close(new env.RequestError('CONNECTION_CLOSED', 'Closed')); await rejected
})

test('reconciled historical requests can be acknowledged by exact identity, idempotently', async t => {
  const env = setup(t), socket = await connect(env)
  const pending = env.client.sendRequest('GET_PROFILE', {}), rejected = assert.rejects(pending, { outcomeUnknown: true })
  socket.emit('error', new Error('Disconnected')); await rejected
  const [metadata] = env.client.getUncertainRequests()
  env.client.acknowledgeUncertainRequests([{ ...metadata, generation: metadata.generation + 1 }, { ...metadata, action: 'PING' }])
  assert.equal(env.client.getUncertainRequests().length, 1)
  env.client.acknowledgeUncertainRequests([metadata])
  env.client.acknowledgeUncertainRequests([metadata])
  assert.deepEqual(env.client.getUncertainRequests(), [])
})

test('acknowledging a timeout keeps late-response matching on the current connection', async t => {
  const env = setup(t), socket = await connect(env)
  const old = env.client.sendRequest('GET_PROFILE', {}), req = request(socket)
  const rejected = assert.rejects(old, { code: 'REQUEST_TIMEOUT', outcomeUnknown: true })
  await env.time.advance(15000); await rejected
  const records = env.client.getUncertainRequests()
  env.client.acknowledgeUncertainRequests([{ ...records[0], generation: records[0].generation + 1 }, { ...records[0], action: 'PING' }])
  assert.equal(env.client.getUncertainRequests().length, 1)
  env.client.acknowledgeUncertainRequests(records)
  assert.deepEqual(env.client.getUncertainRequests(), [])
  const next = env.client.sendRequest('PING', {}), nextReq = request(socket)
  reply(socket, req, { user }); reply(socket, nextReq)
  assert.deepEqual(await next, {}); assert.equal(env.client.state, 'connected')
  env.client.disconnectTransport()
  assert.deepEqual(env.client.getUncertainRequests(), [])
})

test('acknowledged timeouts without a late response are not archived again on disconnect', async t => {
  const env = setup(t), socket = await connect(env)
  const pending = env.client.sendRequest('PING', {}), rejected = assert.rejects(pending, { code: 'REQUEST_TIMEOUT' })
  await env.time.advance(15000); await rejected
  env.client.acknowledgeUncertainRequests(env.client.getUncertainRequests())
  env.client.disconnectTransport()
  assert.deepEqual(env.client.getUncertainRequests(), [])
})

test('closed-connection history stays bounded and retains the most recent requests', async t => {
  const env = setup(t), ids = []
  assert.equal(env.MAX_UNCERTAIN_HISTORY, 256)
  for (let i = 0; i < env.MAX_UNCERTAIN_HISTORY + 3; ++i) {
    const socket = await connect(env)
    const pending = env.client.sendRequest('GET_PROFILE', {}), req = request(socket)
    const rejected = assert.rejects(pending, { outcomeUnknown: true })
    ids.push(req.request_id); socket.emit('error', new Error('Disconnected')); await rejected
  }
  const records = env.client.getUncertainRequests()
  assert.equal(records.length, env.MAX_UNCERTAIN_HISTORY)
  assert.deepEqual(records.map(item => item.requestId), ids.slice(3))
  env.client.acknowledgeUncertainRequests(records)
  assert.deepEqual(env.client.getUncertainRequests(), [])
})

test('valid responses before a bad frame have identical outcomes for every chunk split', async t => {
  const env = setup(t), oversized = Buffer.alloc(4)
  oversized.writeUInt32BE(1048577)
  for (const bad of [Buffer.alloc(4), oversized, frame('invalid envelope')]) {
    for (const split of ['coalesced', 'separate', 'split-valid', 'split-invalid']) {
      const socket = await connect(env)
      const first = env.client.sendRequest('PING', {}), firstReq = request(socket)
      const second = env.client.sendRequest('GET_PROFILE', {}), secondReq = request(socket)
      const third = env.client.sendRequest('PING', {}), thirdReq = request(socket)
      const settled = Promise.allSettled([first, second, third])
      const valid = Buffer.concat([frame(response(firstReq)), frame(response(secondReq, { user }))])
      const afterError = frame(response(thirdReq))
      const chunks = split === 'coalesced' ? [Buffer.concat([valid, bad, afterError])]
        : split === 'separate' ? [valid, bad, afterError]
        : split === 'split-valid' ? [valid.subarray(0, 2), Buffer.concat([valid.subarray(2), bad, afterError])]
        : [Buffer.concat([valid, bad.subarray(0, 2)]), Buffer.concat([bad.subarray(2), afterError])]
      for (const chunk of chunks) socket.emit('data', chunk)
      const results = await settled
      assert.deepEqual(results[0], { status: 'fulfilled', value: {} }, split)
      assert.deepEqual(results[1], { status: 'fulfilled', value: { user } }, split)
      assert.equal(results[2].status, 'rejected'); assert.equal(results[2].reason.code, 'PROTOCOL_ERROR')
      assert.equal(results[2].reason.outcomeUnknown, true)
      assert.equal(env.client.state, 'disconnected')
      const unresolvedIds = env.client.getUncertainRequests().map(item => item.requestId)
      assert.equal(unresolvedIds.includes(firstReq.request_id), false)
      assert.equal(unresolvedIds.includes(secondReq.request_id), false)
      assert.equal(unresolvedIds.includes(thirdReq.request_id), true)
    }
  }
})

test('a listener replacing the connection stops decoding the old chunk without closing the new socket', async t => {
  const env = setup(t), old = await connect(env)
  let opening
  env.client.subscribeEvent('ROOM_UPDATED', () => {
    env.client.disconnectTransport()
    opening = env.client.connectTransport(env.config)
    const socket = env.sockets.at(-1)
    socket.emit('secureConnect'); reply(socket, request(socket), hello)
  })
  old.emit('data', Buffer.concat([
    frame({ version: 1, type: 'event', event: 'ROOM_UPDATED', server_time: 100, payload: { exam_id: 1 } }),
    Buffer.alloc(4),
  ]))
  await opening
  assert.equal(env.client.state, 'connected')
  const socket = env.sockets.at(-1), ping = env.client.sendRequest('PING', {})
  reply(socket, request(socket)); assert.deepEqual(await ping, {})
})

test('active connection bounds pending plus late-response IDs and rejects excess requests before sending', async t => {
  const env = setup(t), socket = await connect(env), before = socket.writes.length
  assert.equal(env.MAX_TRACKED_REQUESTS, 256)
  const requests = Array.from({ length: 260 }, () => env.client.sendRequest('GET_PROFILE', {}))
  const settled = Promise.allSettled(requests)
  assert.equal(socket.writes.length - before, env.MAX_TRACKED_REQUESTS)
  await env.time.advance(15000)
  const results = await settled
  assert.equal(results.slice(0, 256).every(item => item.status === 'rejected'
    && item.reason.code === 'REQUEST_TIMEOUT' && item.reason.outcomeUnknown), true)
  assert.equal(results.slice(256).every(item => item.status === 'rejected'
    && item.reason.code === 'REQUEST_LIMIT' && !item.reason.outcomeUnknown && item.reason.request === undefined), true)
  const records = env.client.getUncertainRequests()
  assert.equal(records.length, env.MAX_TRACKED_REQUESTS)
  env.client.acknowledgeUncertainRequests(records)
  assert.deepEqual(env.client.getUncertainRequests(), [])
  assert.equal(env.client.transport.broker.uncertain.size, env.MAX_TRACKED_REQUESTS)
  assert.equal(env.client.transport.broker.acknowledged.size, env.MAX_TRACKED_REQUESTS)
  const count = socket.writes.length
  await assert.rejects(env.client.sendRequest('PING', {}), { code: 'REQUEST_LIMIT', outcomeUnknown: false })
  assert.equal(socket.writes.length, count); assert.equal(env.client.state, 'connected')
  const late = request(socket, before)
  reply(socket, late, { user })
  assert.equal(env.client.state, 'connected')
  const next = env.client.sendRequest('PING', {}), nextReq = request(socket)
  assert.notEqual(late.request_id, nextReq.request_id)
  assert.equal(env.client.transport.broker.pending.size + env.client.transport.broker.uncertain.size, env.MAX_TRACKED_REQUESTS)
  reply(socket, nextReq); assert.deepEqual(await next, {})
  for (let i = before + 1; i < before + env.MAX_TRACKED_REQUESTS; ++i) reply(socket, request(socket, i), { user })
  assert.equal(env.client.transport.broker.uncertain.size, 0)
  assert.equal(env.client.transport.broker.acknowledged.size, 0)
})

test('tracking capacity is reused over repeated acknowledged timeout batches on one connection', async t => {
  const env = setup(t), socket = await connect(env)
  assert.equal(env.MAX_TRACKED_REQUESTS, 256)
  for (let batch = 0; batch < 3; ++batch) {
    const before = socket.writes.length
    const settled = Promise.allSettled(Array.from({ length: env.MAX_TRACKED_REQUESTS }, () => env.client.sendRequest('GET_PROFILE', {})))
    await env.time.advance(15000)
    assert.equal((await settled).every(item => item.status === 'rejected' && item.reason.code === 'REQUEST_TIMEOUT'), true)
    env.client.acknowledgeUncertainRequests(env.client.getUncertainRequests())
    await assert.rejects(env.client.sendRequest('PING', {}), { code: 'REQUEST_LIMIT', outcomeUnknown: false })
    for (let i = before; i < before + env.MAX_TRACKED_REQUESTS; ++i) reply(socket, request(socket, i), { user })
    assert.equal(env.client.state, 'connected')
    assert.equal(env.client.transport.broker.uncertain.size, 0)
    assert.equal(env.client.transport.broker.acknowledged.size, 0)
    assert.equal(env.sockets.length, 1)
  }
})

test('heartbeat closes a tracking-saturated connection without dropping IDs on a live socket', async t => {
  const env = setup(t), socket = await connect(env), before = socket.writes.length
  assert.equal(env.MAX_TRACKED_REQUESTS, 256)
  const settled = Promise.allSettled(Array.from({ length: env.MAX_TRACKED_REQUESTS }, () => env.client.sendRequest('GET_PROFILE', {})))
  await env.time.advance(15000); await settled
  const broker = env.client.transport.broker
  assert.equal(broker.uncertain.size, env.MAX_TRACKED_REQUESTS)
  await env.time.advance(5000)
  assert.equal(env.client.state, 'disconnected'); assert.equal(socket.destroyed, true)
  assert.equal(socket.writes.length - before, env.MAX_TRACKED_REQUESTS)
  assert.equal(env.client.getUncertainRequests().length, env.MAX_UNCERTAIN_HISTORY)
  assert.equal(broker.uncertain.size, 0); assert.equal(broker.acknowledged.size, 0)
  assert.equal(env.time.count(), 0)
})
