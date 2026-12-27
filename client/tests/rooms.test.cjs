const assert = require('node:assert/strict')
const { test } = require('node:test')
const fs = require('node:fs'), path = require('node:path'), ts = require('typescript')
const { EventEmitter } = require('node:events')
const flush = async () => { for (let n = 0; n < 30; n++) await Promise.resolve() }
function clock() {
  let now = 0, next = 0
  const timers = new Map()
  return { now: () => now, setTimeout(fn, delay) { const id = ++next; timers.set(id, { fn, at: now + delay }); return id }, clearTimeout(id) { timers.delete(id) },
    async advance(ms) { const end = now + ms; for (;;) { const item = [...timers].filter(([, timer]) => timer.at <= end).sort((a, b) => a[1].at - b[1].at)[0]; if (!item) break; now = item[1].at; timers.delete(item[0]); item[1].fn(); await flush() } now = end; await flush() }, count: () => timers.size }
}
function loader(time = clock(), mocks = {}) {
  const modules = new Map()
  return function load(file) {
    file = path.resolve(__dirname, '../src', file)
    if (modules.has(file)) return modules.get(file).exports
    const module = { exports: {} }; modules.set(file, module)
    const source = ts.transpileModule(fs.readFileSync(file, 'utf8'), { compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 } }).outputText
    const localRequire = name => name in mocks ? mocks[name] : name.startsWith('@shared/') ? load(`shared/${name.slice(8)}.ts`) : name.startsWith('.') ? load(path.resolve(path.dirname(file), `${name}.ts`)) : require(name)
    new Function('exports', 'require', 'module', 'setTimeout', 'clearTimeout', source)(module.exports, localRequire, module, time.setTimeout, time.clearTimeout)
    return module.exports
  }
}
const user = { id: 1, username: 'viet', display_name: 'Việt', role: 'user' }
const page = (offset = 0) => ({ items: [], limit: 6, offset, has_more: false })
const deferred = () => { let resolve, reject; const promise = new Promise((yes, no) => { resolve = yes; reject = no }); return { promise, resolve, reject } }
function storeFixture(overrides = {}) {
  const time = clock(), load = loader(time), events = new EventEmitter(), requests = []
  const api = { getAuthState: async () => ({ status: 'authenticated', user }) }
  for (const event of ['AuthState', 'RoomListUpdated', 'RoomUpdated', 'ExamStarted', 'ExamClosed']) api[`on${event}`] = listener => { events.on(event, listener); return () => events.off(event, listener) }
  for (const method of ['listRooms', 'getRoom', 'listRoomMembers', 'createRoom', 'joinRoom', 'startRoom', 'leaveRoom', 'closeRoom']) api[method] = input => { const response = deferred(); requests.push({ method, input, ...response }); return response.promise }
  Object.assign(api, overrides)
  const { RoomsStore } = load('renderer/features/rooms/model/store.ts')
  const store = new RoomsStore(api), stop = store.start()
  // Use the same fake monotonic clock as LiveQuery's default.
  store.list.now = time.now; store.detail.now = time.now
  return { store, stop, events, requests, time, load, api }
}

test('failed initial auth read is visible and manual list reload recovers without another auth event', async () => {
  let reads = 0
  const e = storeFixture({ async getAuthState() { if (++reads === 1) throw new Error('private IPC stack'); return { status: 'authenticated', user } } })
  await flush(); e.store.setFilter('waiting'); e.store.showList(true)
  assert.match(e.store.snapshot().authError, /kiểm tra phiên đăng nhập/)
  assert.equal(e.store.snapshot().authError.includes('private'), false)
  assert.equal(e.store.snapshot().authLoading, false); assert.equal(e.requests.length, 0)
  await e.time.advance(60000); assert.equal(reads, 1)
  await assert.rejects(e.store.write('createRoom', { config: {} }), /kiểm tra phiên/)
  e.store.refreshList(); await flush()
  assert.equal(reads, 2); assert.equal(e.store.snapshot().authError, null)
  assert.equal(e.requests.length, 1); assert.equal(e.requests[0].method, 'listRooms')
  assert.equal(e.requests[0].input.status, 'waiting')
  e.requests[0].resolve({ ok: true, data: page() }); await flush()
  assert.ok(e.store.list.snapshot().data); assert.equal(e.store.snapshot().authLoading, false)
  e.store.refreshList(); assert.equal(reads, 2); e.stop()
})

test('room detail reload also recovers a failed initial auth read', async () => {
  let reads = 0
  const e = storeFixture({ async getAuthState() { if (++reads === 1) throw new Error('IPC failed'); return { status: 'authenticated', user } } })
  await flush(); e.store.showRoom(42); assert.equal(e.requests.length, 0)
  e.store.refreshRoom(); await flush()
  assert.equal(e.requests[0].method, 'getRoom'); assert.equal(e.requests[0].input.exam_id, 42)
  e.requests[0].resolve({ ok: true, data: { room: { exam_id: 42 }, config: {} } }); await flush()
  e.requests[1].resolve({ ok: true, data: page() }); await flush()
  assert.equal(e.store.detail.snapshot().data.details.room.exam_id, 42)
  assert.equal(e.store.snapshot().authError, null); assert.equal(reads, 2); e.stop()
})

test('auth snapshot retries are single-flight and newer account events win over late success or failure', async () => {
  for (const failLate of [false, true]) {
    const retry = deferred(); let reads = 0
    const e = storeFixture({ getAuthState() { ++reads; return reads === 1 ? Promise.reject(new Error('IPC failed')) : retry.promise } })
    await flush(); e.store.showList(true)
    e.store.retryAuth(); e.store.refreshList(); e.store.refreshRoom(); e.store.retryAuth()
    assert.equal(reads, 2); assert.equal(e.store.snapshot().authLoading, true)
    e.events.emit('AuthState', { status: 'authenticated', user: { ...user, id: 2 } })
    if (failLate) retry.reject(new Error('late private error'))
    else retry.resolve({ status: 'authenticated', user })
    await flush()
    assert.equal(e.store.snapshot().authError, null); assert.equal(e.store.snapshot().authLoading, false)
    assert.equal(e.requests.length, 1)
    e.requests[0].resolve({ ok: true, data: { ...page(), items: [accessRoom(7, 2)] } }); await flush()
    assert.equal(e.store.access.snapshot()[7], 'member')
    assert.equal(e.requests.length, 1, 'old snapshot must not replace the newer owner identity')
    e.stop()
  }
})

test('auth reads from an old store lifecycle cannot clear a new pending read or overwrite logout', async () => {
  const reads = []
  const e = storeFixture({ getAuthState() { const read = deferred(); reads.push(read); return read.promise } })
  e.stop(); const stop = e.store.start()
  reads[0].reject(new Error('old mount')); await flush(); e.store.retryAuth()
  assert.equal(reads.length, 2); assert.equal(e.store.snapshot().authError, null)
  e.events.emit('AuthState', { status: 'unauthenticated', user: null })
  reads[1].resolve({ status: 'authenticated', user }); await flush()
  e.store.showList(true); assert.equal(e.requests.length, 0)
  assert.equal(e.store.snapshot().authLoading, false)
  stop()
})
test('list coalesces first-event deadline, resets offset and preserves current filter', async () => {
  const e = storeFixture(); await flush(); e.store.setFilter('waiting'); e.store.showList(true)
  e.requests[0].resolve({ ok: true, data: { ...page(), has_more: true } }); await flush()
  e.store.page(6); e.requests[1].resolve({ ok: true, data: page(6) }); await flush()
  e.events.emit('RoomListUpdated', {}); await e.time.advance(200); e.events.emit('RoomListUpdated', {})
  await e.time.advance(99); assert.equal(e.requests.length, 2)
  await e.time.advance(1); assert.equal(e.requests.length, 3)
  assert.deepEqual(e.requests[2].input, { limit: 6, offset: 0, status: 'waiting' })
  e.requests[2].resolve({ ok: true, data: page() }); await flush(); assert.equal(e.store.list.snapshot().stale, false)
  e.stop()
})
test('one list in flight during pagination/filter/events; newer invalidation survives old response', async () => {
  const e = storeFixture(); await flush(); e.store.showList(true)
  e.store.setFilter('running'); e.events.emit('RoomListUpdated', {}); await e.time.advance(400)
  assert.equal(e.requests.length, 1)
  e.requests[0].resolve({ ok: true, data: { ...page(), items: [{ room_code: 'STALE' }] } }); await flush()
  assert.equal(e.store.list.snapshot().data, null); assert.equal(e.requests.length, 2)
  assert.equal(e.requests[1].input.status, 'running')
  e.events.emit('RoomListUpdated', {}); await e.time.advance(100)
  e.requests[1].resolve({ ok: true, data: page() }); await flush(); assert.equal(e.requests.length, 2)
  await e.time.advance(200); assert.equal(e.requests.length, 3)
  e.stop(); e.requests[2].resolve({ ok: true, data: page() }); await flush(); assert.equal(e.store.list.snapshot().data, null)
})
test('off-screen events do not fetch; reconnect refreshes offset zero; disposal unsubscribes', async () => {
  const e = storeFixture(); await flush(); e.events.emit('RoomListUpdated', {}); await e.time.advance(500)
  assert.equal(e.requests.length, 0)
  e.store.showList(true); e.requests[0].resolve({ ok: true, data: page() }); await flush()
  e.store.page(6); e.requests[1].resolve({ ok: true, data: page(6) }); await flush()
  e.events.emit('AuthState', { status: 'restoring', user: null }); e.events.emit('AuthState', { status: 'authenticated', user }); await flush()
  assert.equal(e.requests[2].input.offset, 0)
  e.stop(); assert.equal(e.events.eventNames().length, 0)
})
test('failed list stays stale, requires retry and has no periodic polling', async () => {
  const e = storeFixture(); await flush(); e.store.showList(true)
  e.requests[0].resolve({ ok: false, error: { code: 'SERVER_BUSY', message: 'Bận', details: {} } }); await flush()
  assert.equal(e.store.list.snapshot().error, 'Bận'); await e.time.advance(60000); assert.equal(e.requests.length, 1)
  e.store.refreshList(); assert.equal(e.requests.length, 2); e.stop()
})
test('room events refresh detail only, stale GET_ROOM does not continue to members after changing room', async () => {
  const e = storeFixture(); await flush(); e.store.showRoom(1); e.store.showRoom(2)
  e.requests[0].resolve({ ok: true, data: { room: { exam_id: 1 }, config: {} } }); await flush()
  assert.equal(e.requests[1].method, 'getRoom'); assert.equal(e.requests[1].input.exam_id, 2)
  e.requests[1].resolve({ ok: true, data: { room: { exam_id: 2 }, config: {} } }); await flush()
  e.requests[2].resolve({ ok: true, data: { ...page(), limit: 20 } }); await flush()
  e.events.emit('RoomUpdated', { exam_id: 999 }); assert.equal(e.requests.length, 3)
  e.events.emit('ExamStarted', { exam_id: 2 }); assert.equal(e.requests[3].method, 'getRoom')
  assert.equal(e.requests.filter(item => item.method === 'listRooms').length, 0); e.stop()
})
test('uncertain write is never replayed and warning survives restoring; another account cannot receive result', async () => {
  const e = storeFixture(); await flush()
  const writing = e.store.write('createRoom', { config: {} })
  assert.equal(await e.store.write('createRoom', { config: {} }), null)
  e.events.emit('AuthState', { status: 'restoring', user: null })
  e.requests[0].resolve({ ok: false, error: { code: 'OUTCOME_UNKNOWN', message: 'Kiểm tra phòng trước khi tạo lại.', details: {} } })
  await assert.rejects(writing, /Kiểm tra phòng/)
  e.events.emit('AuthState', { status: 'authenticated', user }); await flush()
  assert.ok(e.store.snapshot().notice); assert.equal(e.requests.length, 1)
  const next = e.store.write('joinRoom', { room_code: 'ABCDEF' })
  e.events.emit('AuthState', { status: 'unauthenticated', user: null })
  e.requests[1].resolve({ ok: true, data: { room: { exam_id: 8 } } }); assert.equal(await next, null)
  assert.equal(e.store.snapshot().notice, ''); e.stop()
})
test('all three room configurations match protocol; integers, sums and duplicate quota pairs validated', () => {
  const { initialConfig, buildRoomConfig } = loader()('renderer/features/rooms/model/config.ts')
  const custom = buildRoomConfig({ ...initialConfig, level: 'all' })
  assert.equal(custom.jlpt_level, null); assert.equal(custom.duration_seconds, 1800); assert.equal(custom.selection_mode, 'total')
  assert.throws(() => buildRoomConfig({ ...initialConfig, kind: 'jlpt_total' }), /Chỉ hỗ trợ đề tùy chỉnh/)
  const types = [{ question_type: 'reading_short', difficulty: 'any', quantity: '2' }]
  const typed = buildRoomConfig({ ...initialConfig, kind: 'custom_by_type', types }); assert.equal(typed.type_quotas[0].difficulty, null); assert.equal(Object.hasOwn(typed, 'difficulty_quotas'), false)
  for (const quotas of [['0', '0', '0', '0', '0'], ['1.5', '0', '0', '0', '0'], ['9007199254740991', '1', '0', '0', '0']]) assert.throws(() => buildRoomConfig({ ...initialConfig, quotas }))
  assert.throws(() => buildRoomConfig({ ...initialConfig, kind: 'custom_by_type', types: [...types, ...types] }))
  assert.throws(() => buildRoomConfig({ ...initialConfig, kind: 'jlpt_total', level: 'all' }))
})
test('catalog follows has_more through short pages and stops fetching after unmount', async () => {
  const { allPages } = loader()('renderer/features/rooms/model/catalog.ts'), offsets = []
  const rows = await allPages(async offset => { offsets.push(offset); return { items: [{ id: offset + 1 }], limit: 100, offset, has_more: offset === 0 } }, () => true)
  assert.deepEqual(offsets, [0, 1]); assert.equal(rows.length, 2)
  let alive = true, count = 0
  const cancelled = await allPages(async offset => { ++count; alive = false; return { items: [{ id: 1 }], limit: 100, offset, has_more: true } }, () => alive)
  assert.equal(count, 1); assert.deepEqual(cancelled, [])
  await assert.rejects(allPages(async offset => ({ items: [], limit: 100, offset, has_more: true }), () => true), /Danh mục đã thay đổi/)
})
test('direct user replacement drops pending writes and IPC rejection has a user-safe message', async () => {
  const e = storeFixture(); await flush()
  const writing = e.store.write('joinRoom', { room_code: 'ABCDEF' })
  e.events.emit('AuthState', { status: 'authenticated', user: { ...user, id: 2 } })
  e.requests[0].resolve({ ok: true, data: { room: { exam_id: 5 } } }); assert.equal(await writing, null)
  const failed = e.store.write('createRoom', { config: {} }); e.requests[1].reject(new Error('Error invoking remote method at C:/private/token'))
  await assert.rejects(failed, error => !error.message.includes('private') && error.message.includes('kiểm tra phòng'))
  e.stop()
})
test('exam catalog reads topics once and coalesces type filters with one request in flight', async () => {
  const load = loader(), calls = []
  const api = {}
  for (const method of ['listTopics', 'listQuestionTypes']) api[method] = input => { const result = deferred(); calls.push({ method, input, ...result }); return result.promise }
  const { ExamCatalog } = load('renderer/features/rooms/model/examCatalog.ts')
  const catalog = new ExamCatalog(api), stop = catalog.start()
  calls[0].resolve({ ok: true, data: page() }); await flush()
  assert.equal(calls.length, 1)
  catalog.setTypeFilter({ jlpt_level: 'N5', topic_id: null })
  catalog.setTypeFilter({ jlpt_level: 'N4', topic_id: 2 })
  catalog.setTypeFilter({ jlpt_level: 'N3', topic_id: 3 })
  assert.equal(calls.length, 2)
  calls[1].resolve({ ok: true, data: { ...page(), items: [{ question_type: 'kanji_reading' }] } }); await flush()
  assert.equal(calls.length, 3)
  assert.equal(catalog.types.snapshot().data, null)
  assert.deepEqual(calls[2].input, { jlpt_level: 'N3', topic_id: 3, offset: 0, limit: 100 })
  calls[2].resolve({ ok: true, data: page() }); await flush()
  assert.equal(catalog.types.snapshot().data.key, 'N3:3')
  assert.equal(calls.filter(call => call.method === 'listTopics').length, 1)
  catalog.setTypeFilter(null); assert.equal(catalog.types.snapshot().data, null)
  assert.equal(calls.length, 3); stop()
})
test('card actions distinguish owners, members, outsiders and unknown access for every room status', () => {
  const { roomAction } = loader()('renderer/features/rooms/model/roomAccess.ts')
  const ownerLabels = { waiting: 'Mở phòng', running: 'Vào phòng', finished: 'Xem phòng' }
  for (const status of ['waiting', 'running', 'finished']) {
    const room = { status }
    assert.deepEqual(roomAction(room, true), { kind: 'open', label: ownerLabels[status] })
    assert.deepEqual(roomAction(room, false, 'member'), { kind: 'open', label: status === 'finished' ? 'Xem phòng' : 'Vào phòng' })
    assert.equal(roomAction(room, false, 'nonmember').kind, status === 'waiting' ? 'join' : 'none')
    assert.equal(roomAction(room, false, 'checking').kind, 'none')
    assert.equal(roomAction(room, false, 'unavailable').kind, 'retry')
  }
})

function accessFixture() {
  const requests = [], { RoomAccess } = loader()('renderer/features/rooms/model/roomAccess.ts')
  const access = new RoomAccess({ getRoom(input) { const result = deferred(); requests.push({ input, ...result }); return result.promise } })
  return { access, requests }
}
const accessRoom = (id, owner_id = 2) => ({ exam_id: id, owner_id, status: 'waiting' })
const denied = { ok: false, error: { code: 'FORBIDDEN', message: 'Denied', details: {} } }

test('visible cards check member-only GET_ROOM sequentially and skip owner checks', async () => {
  const { access, requests } = accessFixture()
  access.setRooms([accessRoom(1, 1), accessRoom(2), accessRoom(3)], 1)
  assert.deepEqual(access.snapshot(), { 1: 'member', 2: 'checking', 3: 'checking' })
  assert.deepEqual(requests.map(call => call.input.exam_id), [2])
  requests[0].resolve(denied); await flush()
  assert.deepEqual(requests.map(call => call.input.exam_id), [2, 3])
  requests[1].resolve({ ok: true, data: { room: accessRoom(3) } }); await flush()
  assert.deepEqual(access.snapshot(), { 1: 'member', 2: 'nonmember', 3: 'member' })
})

test('membership checks ignore old pages/accounts and never queue obsolete visible cards', async () => {
  const { access, requests } = accessFixture()
  access.setRooms([accessRoom(2), accessRoom(3)], 1)
  const latest = [accessRoom(4)]
  access.setRooms(latest, 1)
  requests[0].resolve({ ok: true, data: {} }); await flush()
  assert.deepEqual(requests.map(call => call.input.exam_id), [2, 4])
  access.setRooms(latest, 3)
  requests[1].resolve({ ok: true, data: {} }); await flush()
  assert.deepEqual(access.snapshot(), { 4: 'checking' })
  requests[2].resolve(denied); await flush()
  assert.deepEqual(access.snapshot(), { 4: 'nonmember' })
  access.retry(); access.setRooms(null, null)
  requests[3].resolve({ ok: true, data: {} }); await flush()
  assert.deepEqual(access.snapshot(), {})
  assert.equal(requests.length, 4)
})

test('confirmed join/leave takes precedence over a membership read already in flight', async () => {
  const { access, requests } = accessFixture()
  access.setRooms([accessRoom(2)], 1); access.confirm(2, true)
  requests[0].resolve(denied); await flush()
  assert.equal(access.snapshot()[2], 'member')
  access.retry(); access.confirm(2, false)
  requests[1].resolve({ ok: true, data: {} }); await flush()
  assert.equal(access.snapshot()[2], 'nonmember')
})

test('transport errors leave access unknown and stop the batch until explicit retry', async () => {
  const { access, requests } = accessFixture()
  access.setRooms([accessRoom(2), accessRoom(3)], 1)
  requests[0].resolve({ ok: false, error: { code: 'REQUEST_TIMEOUT' } }); await flush()
  assert.deepEqual(access.snapshot(), { 2: 'unavailable', 3: 'unavailable' })
  assert.equal(requests.length, 1)
  access.retry(); requests[1].resolve(denied); await flush()
  assert.equal(access.snapshot()[2], 'nonmember')
  assert.equal(requests[2].input.exam_id, 3)
  requests[2].reject(new Error('IPC closed')); await flush()
  assert.equal(access.snapshot()[3], 'unavailable')
})

function mainFixture() {
  const time = clock(), load = loader(time), events = new EventEmitter(), requests = [], failures = []
  let state = { status: 'authenticated', user }
  const auth = { getAuthState: () => state, onAuthState: listener => { events.on('auth', listener); return () => events.off('auth', listener) }, handleAuthenticatedRequestFailure: (...args) => failures.push(args) }
  const network = { state: 'connected', connectionGeneration: 1, sendRequest(action, payload) { const result = deferred(); requests.push({ action, payload, ...result }); return result.promise }, subscribeEvent: (name, listener) => { events.on(name, listener); return () => events.off(name, listener) } }
  const { RoomExamRequests } = load('main/rooms/room-exam-requests.ts')
  const { ExamController } = load('main/exam/exam-controller.ts')
  const { RoomsController } = load('main/rooms/rooms-controller.ts'), { RequestError } = load('main/network/request-broker.ts')
  const shared = new RoomExamRequests(network, auth)
  return { shared, rooms: new RoomsController(shared), exam: new ExamController(shared), auth, network, requests, failures, RequestError, events, load, setAuth(value) { state = value; events.emit('auth', value) } }
}

test('Main uses question cursors and enforces active versus review answer fields', async () => {
  const e = mainFixture()
  const ask = async (review, item) => {
    const call = e.exam.sendExamRequest('GET_EXAM_SECTION', { exam_id: 7, section_position: 1, after_position: 0, limit: 100, review })
    e.requests.at(-1).resolve({ exam_id: 7, section: { position: 1 }, items: [item], next_after_position: null })
    return call
  }
  assert.equal((await ask(false, { position: 1 })).ok, true)
  assert.equal((await ask(false, { position: 1, correct_option_position: 1 })).error.code, 'PROTOCOL_ERROR')
  assert.equal((await ask(false, { position: 1, explanation: 'private' })).error.code, 'PROTOCOL_ERROR')
  assert.equal((await ask(true, { position: 1 })).error.code, 'PROTOCOL_ERROR')
  assert.equal((await ask(true, { position: 1, correct_option_position: 1 })).ok, true)
  const sent = e.requests.length
  assert.equal((await e.exam.sendExamRequest('GET_EXAM_SECTION', { exam_id: 7, section_position: 1, after_group_position: 0 })).error.code, 'INVALID_PAYLOAD')
  assert.equal(e.requests.length, sent)
  e.shared.dispose()
})
test('Main rejects unauthenticated/malformed calls and serializes writes; stale responses cannot change UI', async () => {
  const e = mainFixture(); e.setAuth({ status: 'unauthenticated', user: null })
  assert.equal((await e.rooms.sendRoomRequest('LIST_ROOMS', {})).error.code, 'AUTH_REQUIRED')
  e.setAuth({ status: 'authenticated', user })
  assert.equal((await e.rooms.sendRoomRequest('LIST_ROOMS', { limit: NaN })).error.code, 'INVALID_PAYLOAD')
  const write = e.rooms.sendRoomRequest('JOIN_ROOM', { room_code: 'JP-102' })
  assert.equal((await e.rooms.sendRoomRequest('JOIN_ROOM', { room_code: 'JP-102' })).error.code, 'INVALID_OPERATION')
  e.network.connectionGeneration++; e.requests[0].resolve({ room: {} })
  assert.equal((await write).error.code, 'OUTCOME_UNKNOWN')
  const read = e.rooms.sendRoomRequest('LIST_ROOMS', {}); e.setAuth({ status: 'restoring', user: null }); e.requests[1].resolve(page())
  assert.equal((await read).error.code, 'CONNECTION_CLOSED'); e.shared.dispose()
})
test('Main reports uncertain writes, forwards session failures and never leaks raw error details', async () => {
  const e = mainFixture()
  const write = e.rooms.sendRoomRequest('START_ROOM', { exam_id: 1 }); e.requests[0].reject(new e.RequestError('REQUEST_TIMEOUT', 'secret', true))
  const result = await write; assert.equal(result.error.code, 'OUTCOME_UNKNOWN'); assert.deepEqual(result.error.details, {}); assert.equal(e.failures.length, 1)
  const read = e.rooms.sendRoomRequest('GET_ROOM', { exam_id: 1 }); e.requests[1].reject(new e.RequestError('INVALID_SESSION', 'token/private'))
  assert.equal((await read).error.code, 'INVALID_SESSION'); assert.equal(e.failures[1][1], 1); e.shared.dispose()
})

test('room and exam writes share one lock, while timed reads keep server time', async () => {
  const e = mainFixture()
  e.network.serverTime = 1234
  const roomWrite = e.rooms.sendRoomRequest('START_ROOM', { exam_id: 1 })
  assert.equal((await e.exam.sendExamRequest('SUBMIT_EXAM', { exam_id: 1 })).error.code, 'INVALID_OPERATION')
  const read = e.exam.sendTimedExamRequest('GET_EXAM', { exam_id: 1 })
  e.requests[1].resolve({ exam: { id: 1 } })
  assert.deepEqual(await read, { ok: true, data: { exam: { id: 1 }, server_time: 1234 } })
  e.requests[0].resolve({})
  await roomWrite
  const examWrite = e.exam.sendExamRequest('SUBMIT_EXAM', { exam_id: 1 })
  assert.equal((await e.rooms.sendRoomRequest('CLOSE_ROOM', { exam_id: 1 })).error.code, 'INVALID_OPERATION')
  assert.deepEqual(e.requests.map(r => r.action), ['START_ROOM', 'GET_EXAM', 'SUBMIT_EXAM'])
  e.requests[2].resolve({})
  assert.equal((await examWrite).ok, true)
  e.shared.dispose()
})

test('exam downloads verify bytes and discard a response after an account change', async () => {
  const e = mainFixture()
  const bytes = Buffer.from('abc')
  const input = { exam_id: 1, asset_id: 'asset', byte_size: bytes.length, review: true,
    sha256: require('node:crypto').createHash('sha256').update(bytes).digest('hex') }
  const chunk = { ...input, offset: 0, data_base64: bytes.toString('base64'), eof: true }
  const pending = e.exam.assets.downloadAsset(input)
  assert.equal(e.requests[0].action, 'GET_ASSET')
  assert.equal(e.requests[0].payload.review, true)
  e.requests[0].resolve(chunk)
  assert.deepEqual(await pending, { ok: true, data: new Uint8Array(bytes) })
  const stale = e.exam.assets.downloadAsset(input)
  e.setAuth({ status: 'restoring', user: null })
  e.requests[1].resolve(chunk)
  assert.equal((await stale).error.code, 'CONNECTION_CLOSED')
  e.shared.dispose()
})

test('uncertain practice creation closes the old socket before recovery reads', async () => {
  const e = mainFixture(), closed = []
  e.network.handleTransportFailure = error => { closed.push(error.code); e.network.connectionGeneration++ }
  const pending = e.exam.sendTimedExamRequest('START_PRACTICE', { config: {
    exam_format: 'custom', selection_mode: 'total', jlpt_level: 'N5', topic_id: null,
    duration_seconds: 60, difficulty_quotas: { 1: 1, 2: 0, 3: 0, 4: 0, 5: 0 },
  } })
  e.requests[0].reject(new e.RequestError('REQUEST_TIMEOUT', 'private', true))
  assert.equal((await pending).error.code, 'OUTCOME_UNKNOWN')
  assert.deepEqual(closed, ['REQUEST_TIMEOUT'])
  assert.equal(e.requests.length, 1)
  e.shared.dispose()
})
test('room state errors preserve protocol codes and safe messages instead of becoming internal errors', async () => {
  const e = mainFixture()
  for (const [action, input, code, message] of [
    ['JOIN_ROOM', { room_code: 'ABCDEF' }, 'ROOM_NOT_WAITING', /Phòng đã bắt đầu hoặc kết thúc/],
    ['LEAVE_ROOM', { exam_id: 1 }, 'ROOM_NOT_WAITING', /Phòng đã bắt đầu hoặc kết thúc/],
    ['START_ROOM', { exam_id: 1 }, 'ROOM_NOT_WAITING', /Phòng đã bắt đầu hoặc kết thúc/],
    ['CLOSE_ROOM', { exam_id: 1 }, 'ROOM_NOT_STARTED', /Phòng chưa bắt đầu/],
  ]) {
    const index = e.requests.length, pending = e.rooms.sendRoomRequest(action, input)
    e.requests[index].reject(new e.RequestError(code, 'private SQL details'))
    const result = await pending
    assert.equal(result.ok, false); assert.equal(result.error.code, code)
    assert.match(result.error.message, message); assert.equal(result.error.message.includes('private'), false)
    assert.deepEqual(result.error.details, {}); assert.equal(e.requests.length, index + 1)
  }
  e.shared.dispose()
})

test('room state errors refresh visible reads without replaying the failed write', async () => {
  for (const [method, code] of [['leaveRoom', 'ROOM_NOT_WAITING'], ['closeRoom', 'ROOM_NOT_STARTED']]) {
    const e = storeFixture(); await flush(); e.store.showList(true)
    e.requests[0].resolve({ ok: true, data: page() }); await flush()
    e.store.showRoom(10)
    e.requests[1].resolve({ ok: true, data: { room: { exam_id: 10 }, config: {} } }); await flush()
    e.requests[2].resolve({ ok: true, data: page() }); await flush()
    const write = e.store.write(method, { exam_id: 10 })
    e.requests[3].resolve({ ok: false, error: { code, message: 'Phòng đã đổi trạng thái.', details: {} } })
    await assert.rejects(write, error => error.code === code)
    assert.deepEqual(e.requests.map(request => request.method), ['listRooms', 'getRoom', 'listRoomMembers', method, 'listRooms', 'getRoom'])
    assert.equal(e.store.snapshot().notice, ''); assert.equal(e.store.snapshot().busy, false)
    e.stop()
  }
})

test('Main event bridge filters unauthenticated events and removes subscriptions', () => {
  const e = mainFixture(), received = []
  const off = e.rooms.onEvent('ROOM_UPDATED', payload => received.push(payload))
  e.events.emit('ROOM_UPDATED', { exam_id: 1 }); e.setAuth({ status: 'restoring', user: null }); e.events.emit('ROOM_UPDATED', { exam_id: 1 })
  off(); off(); e.setAuth({ status: 'authenticated', user }); e.events.emit('ROOM_UPDATED', { exam_id: 1 })
  assert.equal(received.length, 1); e.shared.dispose()
})
test('room IPC validates trusted sender and payload, exposes fixed methods/events only', async () => {
  const handlers = new Map(), ipcRenderer = new EventEmitter(), sends = [], calls = [], roomEvents = new EventEmitter()
  const frame = { url: 'file:///trusted/index.html#/app/rooms' }, webContents = { mainFrame: null, isDestroyed: () => false, send: (...args) => sends.push(args) }; webContents.mainFrame = frame
  const window = { isDestroyed: () => false, webContents }, event = { sender: webContents, senderFrame: frame }
  const load = loader(clock(), { electron: { app: { getVersion: () => '1' }, ipcMain: { handle: (channel, fn) => handlers.set(channel, fn), removeHandler: channel => handlers.delete(channel) } } })
  const rooms = { sendRoomRequest: async (...args) => { calls.push(args); return { ok: true, data: page() } }, onEvent(name, fn) { roomEvents.on(name, fn); return () => roomEvents.off(name, fn) } }
  const connection = { onConnectionStatus: () => () => {} }
  const exam = {
    sendTimedExamRequest: action => ['timed', action],
    sendExamRequest: action => ['exam', action],
    assets: { downloadAsset: input => input.asset_id },
  }
  const cleanup = load('main/ipc/ipc-handlers.ts').registerIpcHandlers(connection, () => window, frame.url, undefined, undefined, { rooms, exam })
  assert.deepEqual(await handlers.get('exam:get')(event, { exam_id: 1 }), ['timed', 'GET_EXAM'])
  assert.deepEqual(await handlers.get('exam:get-answers')(event, { exam_id: 1, answers_revision: 0 }), ['exam', 'GET_EXAM_ANSWERS'])
  assert.equal(await handlers.get('exam:download-asset')(event, { asset_id: 'asset' }), 'asset')
  assert.equal((await handlers.get('rooms:list')(event, { limit: 0 })).error.code, 'INVALID_PAYLOAD')
  assert.throws(() => handlers.get('rooms:list')({ ...event, senderFrame: {} }, {}), /Invalid IPC sender/)
  await handlers.get('rooms:list')(event, { limit: 6 }); assert.deepEqual(calls[0], ['LIST_ROOMS', { limit: 6 }])
  roomEvents.emit('ROOM_LIST_UPDATED', {}); assert.deepEqual(sends, [['events:room-list-updated', {}]])
  cleanup(); assert.equal(handlers.size, 0); assert.equal(roomEvents.eventNames().length, 0)
  const exposed = []
  ipcRenderer.invoke = async (...args) => { calls.push(args) }
  const preloadLoad = loader(clock(), { electron: { ipcRenderer, contextBridge: { exposeInMainWorld: (_, api) => exposed.push(api) } } })
  preloadLoad('preload/index.ts'); const api = exposed[0]
  const received = [], unsubscribe = api.onRoomUpdated((...args) => received.push(args))
  ipcRenderer.emit('events:room-updated', { secret: true }, { exam_id: 2 }); assert.deepEqual(received, [[{ exam_id: 2 }]])
  unsubscribe(); unsubscribe(); assert.equal(ipcRenderer.listenerCount('events:room-updated'), 0)
  assert.throws(() => api.onExamStarted(null), TypeError)
  for (const [method] of Object.entries(preloadLoad('shared/channels.ts').ROOM_METHODS)) { assert.equal(typeof api[method], 'function'); await api[method]({}) }
  const { EXAM_METHODS, IPC_CHANNELS } = preloadLoad('shared/channels.ts')
  for (const method of Object.keys(EXAM_METHODS)) {
    const input = { exam_id: 2 }
    await api[method](input)
    assert.deepEqual(calls.at(-1), [IPC_CHANNELS[method], input])
  }
  const attemptEvents = []
  const stop = api.onAttemptUpdated((...args) => attemptEvents.push(args))
  const payload = { exam_id: 2, answers_revision: 1 }
  ipcRenderer.emit(IPC_CHANNELS.attemptUpdated, { secret: true }, payload)
  stop()
  ipcRenderer.emit(IPC_CHANNELS.attemptUpdated, {}, payload)
  assert.deepEqual(attemptEvents, [[payload]])
  assert.equal(api.sendRequest, undefined)
  await api.downloadAsset({ exam_id: 2, asset_id: 'test' })
  assert.deepEqual(calls.at(-1), [IPC_CHANNELS.downloadAsset, { exam_id: 2, asset_id: 'test' }])
})
