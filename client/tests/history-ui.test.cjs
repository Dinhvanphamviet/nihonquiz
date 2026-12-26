const assert = require('node:assert/strict')
const { test } = require('node:test')
const fs = require('node:fs'), path = require('node:path'), ts = require('typescript')
const { EventEmitter } = require('node:events')
function load(name) {
  const file = path.resolve(__dirname, '../src/renderer/features/history', name)
  const source = ts.transpileModule(fs.readFileSync(file, 'utf8'), {
    compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 },
  }).outputText
  const module = { exports: {} }
  const localRequire = name => name.startsWith('@shared/')
    ? load(path.resolve(__dirname, '../src/shared', `${name.slice(8)}.ts`))
    : name.startsWith('.') ? load(path.resolve(path.dirname(file), `${name}.ts`)) : require(name)
  new Function('module', 'exports', 'require', source)(module, module.exports, localRequire)
  return module.exports
}
const { HistoryStore } = load('model/store.ts')
const { filterHistory, summarizeHistory, buildHistorySeries } = load('model/history-statistics.ts')
const { resultReason, formatDuration, formatResultDate } = load('lib/format-result.ts')
const { responseChecks } = load(path.resolve(__dirname, '../src/main/network/wire-validation.ts'))
const flush = async () => { for (let i = 0; i < 30; ++i) await Promise.resolve() }
const deferred = () => { let resolve; const promise = new Promise(yes => { resolve = yes }); return { promise, resolve } }
const user = { id: 1, username: 'viet', display_name: 'Việt', role: 'user' }
const row = (id, extra = {}) => ({ exam_id: id, user_id: 1, mode: 'room', room_code: `ROOM${id}`,
  started_at: 1000, submitted_at: 1060 + id, submit_reason: 'manual', correct_count: 1, question_count: 2, ...extra })
const ok = data => ({ ok: true, data })
const page = (items, offset = 0, has_more = false) => ok({ items, offset, limit: 100, has_more })
function fixture(t, overrides = {}) {
  const events = new EventEmitter(), requests = []
  const api = {
    getAuthState: async () => ({ status: 'authenticated', user }),
    getConnectionStatus: async () => ({ state: 'connected', message: null }),
    async getHistory(input) { requests.push(input); return page([]) },
  }
  for (const name of ['AuthState', 'ConnectionStatus', 'ExamClosed', 'AttemptSubmitted'])
    api[`on${name}`] = listener => { events.on(name, listener); return () => events.off(name, listener) }
  Object.assign(api, overrides)
  const store = new HistoryStore(api), stop = store.start()
  t.after(stop)
  return { store, stop, api, events, requests }
}

test('loads every page and rechecks the leading snapshot before exposing totals', async t => {
  const rows = Array.from({ length: 205 }, (_, i) => row(205 - i)), offsets = [], observed = []
  const e = fixture(t, { async getHistory({ offset }) {
    offsets.push(offset); return page(rows.slice(offset, offset + 100), offset, offset + 100 < rows.length)
  } })
  e.store.subscribe(() => observed.push(e.store.snapshot()))
  await flush()
  assert.deepEqual(offsets, [0, 100, 200, 0])
  assert.equal(e.store.snapshot().results.length, 205)
  assert.equal(summarizeHistory(e.store.snapshot().results).count, 205)
  assert.ok(observed.filter(state => state.loading).every(state => state.results.length === 0))
  assert.deepEqual(observed.filter(state => state.loading).map(state => state.loaded), [100, 200, 205])
})

test('a later page failure publishes no partial statistics and hides private IPC details', async t => {
  const e = fixture(t, { async getHistory({ offset }) {
    return offset ? { ok: false, error: { code: 'SERVER_BUSY', message: 'secret SQL /private/db', details: {} } }
      : page(Array.from({ length: 100 }, (_, i) => row(i + 1)), 0, true)
  } })
  await flush()
  assert.deepEqual(e.store.snapshot().results, [])
  assert.match(e.store.snapshot().error, /Máy chủ đang bận/)
  assert.equal(e.store.snapshot().error.includes('secret'), false)
})

test('logout clears rows immediately and discards the old request even if IPC later succeeds', async t => {
  const pending = deferred()
  const e = fixture(t, { getHistory: () => pending.promise })
  await flush()
  e.api.getAuthState = async () => ({ status: 'unauthenticated', user: null })
  e.events.emit('AuthState', { status: 'unauthenticated', user: null })
  assert.deepEqual(e.store.snapshot().results, [])
  pending.resolve(page([row(1)])); await flush()
  assert.deepEqual(e.store.snapshot().results, [])
  assert.match(e.store.snapshot().error, /đăng nhập lại/)
})

test('switching server invalidates pending rows for the same user ID; reconnect reads fresh data', async t => {
  const pending = deferred()
  const e = fixture(t, { getHistory: () => pending.promise })
  await flush()
  e.api.getConnectionStatus = async () => ({ state: 'disconnected', message: null })
  e.events.emit('ConnectionStatus', { state: 'disconnected', message: null })
  pending.resolve(page([row(1)])); await flush()
  assert.equal(e.store.snapshot().results.length, 0)
  assert.match(e.store.snapshot().error, /Chưa kết nối/)
  e.api.getConnectionStatus = async () => ({ state: 'connected', message: null })
  e.api.getHistory = async () => page([row(2)])
  e.events.emit('ConnectionStatus', { state: 'connected', message: null }); await flush()
  assert.deepEqual(e.store.snapshot().results.map(row => row.exam_id), [2])
})

test('switching accounts rejects rows for the previous user and refreshes from server events', async t => {
  const e = fixture(t, { async getHistory() { return page([row(1)]) } })
  await flush()
  assert.equal(e.store.snapshot().results.length, 1)
  const next = { ...user, id: 2 }
  e.api.getAuthState = async () => ({ status: 'authenticated', user: next })
  e.events.emit('AuthState', { status: 'authenticated', user: next }); await flush()
  assert.equal(e.store.snapshot().results.length, 0)
  assert.match(e.store.snapshot().error, /vừa thay đổi/)
  e.api.getHistory = async () => page([row(2, { user_id: 2 })])
  e.events.emit('ExamClosed', { exam_id: 2 }); await flush()
  assert.equal(e.store.snapshot().results[0].user_id, 2)
})

test('initial status failure can be retried; unmount removes listeners and ignores pending completion', async t => {
  const e = fixture(t, { async getAuthState() { throw new Error('secret stack') } })
  await flush()
  assert.match(e.store.snapshot().error, /Chưa tải được/)
  e.api.getAuthState = async () => ({ status: 'authenticated', user })
  await e.store.reload()
  assert.equal(e.store.snapshot().error, '')
  const pending = deferred(); e.api.getHistory = () => pending.promise
  const reload = e.store.reload(); await flush()
  const before = e.store.snapshot(); e.stop()
  pending.resolve(page([row(1)])); await reload
  assert.equal(e.store.snapshot(), before)
  assert.equal(e.events.eventNames().length, 0)
})

test('duplicate/shifted pages are rejected instead of silently deduplicating incomplete history', async t => {
  const first = Array.from({ length: 100 }, (_, i) => row(101 - i))
  const e = fixture(t, { async getHistory({ offset }) { return offset ? page([first[99]], offset) : page(first, 0, true) } })
  await flush()
  assert.match(e.store.snapshot().error, /vừa thay đổi/)
  let calls = 0
  e.api.getHistory = async ({ offset }) => {
    ++calls
    return offset ? page([row(1)], offset) : page(calls > 2 ? [row(999), ...first.slice(0, 99)] : first, 0, true)
  }
  await e.store.reload()
  assert.match(e.store.snapshot().error, /vừa thay đổi/)
  assert.deepEqual(e.store.snapshot().results, [])
})

test('summary and chart use weighted correct/total counts, local days and immutable input', () => {
  const date = Math.floor(new Date(2026, 10, 29, 10).getTime() / 1000)
  const rows = [row(1, { started_at: date - 61, submitted_at: date, correct_count: 1, question_count: 1 }),
    row(2, { started_at: date - 120, submitted_at: date, correct_count: 1, question_count: 9 }),
    row(3, { mode: 'practice', room_code: null, started_at: date, submitted_at: date + 60, correct_count: 2, question_count: 4 })]
  const before = JSON.stringify(rows), stats = summarizeHistory(rows), trend = buildHistorySeries(rows)
  assert.equal(stats.percent, 4 / 14 * 100)
  assert.equal(stats.best, 100); assert.equal(stats.seconds, 241)
  assert.equal(trend.length, 1); assert.equal(trend[0].room, 20); assert.equal(trend[0].practice, 50)
  assert.deepEqual(filterHistory(rows, 'practice', '7', (date + 1) * 1000), [rows[2]])
  assert.deepEqual(filterHistory(rows, 'all', '7', (date + 8 * 86400) * 1000), [])
  assert.equal(JSON.stringify(rows), before)
  assert.equal(summarizeHistory([]).percent, 0); assert.deepEqual(buildHistorySeries([]), [])
  assert.equal(resultReason(row(1, { submit_reason: 'timeout' })), 'Hết giờ')
  assert.equal(formatDuration(3601), '1 giờ 0 phút')
})

test('protocol-valid timestamps outside Date range have a safe display without changing results', () => {
  const edge = 8640000000000
  const timestamps = [0, edge, edge + 1, Number.MAX_SAFE_INTEGER]
  for (const timestamp of timestamps) {
    const result = row(1, { started_at: Math.max(0, timestamp - 60), submitted_at: timestamp })
    assert.equal(responseChecks.GET_HISTORY(page([result]).data), true)
    const display = formatResultDate(timestamp)
    if (timestamp > edge) assert.equal(display, 'Không hiển thị được thời điểm')
    else assert.notEqual(display, 'Không hiển thị được thời điểm')
  }
})

test('chart omits only unrepresentable dates; table data and weighted totals remain complete', () => {
  const rows = [row(1), row(2, { started_at: 8640000000001 - 60, submitted_at: 8640000000001 }),
    row(3, { started_at: Number.MAX_SAFE_INTEGER - 60, submitted_at: Number.MAX_SAFE_INTEGER })]
  const before = JSON.stringify(rows)
  const series = buildHistorySeries(rows)
  assert.equal(series.length, 1)
  assert.ok(series.every(day => Number.isFinite(day.date.getTime())))
  assert.equal(series[0].room, 50)
  assert.deepEqual(buildHistorySeries(rows.slice(1)), [])
  assert.deepEqual(summarizeHistory(rows), { count: 3, correct: 3, questions: 6, percent: 50, best: 50, seconds: 181 })
  assert.equal(JSON.stringify(rows), before)
})


test('personal submission refreshes open history before any room-close event', async t => {
  let history = []
  let reads = 0
  const { store, events, stop } = fixture(t, { async getHistory() { reads++; return page(history) } })
  await flush()
  assert.equal(store.snapshot().results.length, 0)
  events.emit('AttemptSubmitted', { result: row(42, { user_id: 99 }) })
  await flush()
  assert.equal(reads, 1)
  history = [row(42)]
  events.emit('AttemptSubmitted', { result: history[0] })
  await flush()
  assert.equal(reads, 2)
  assert.deepEqual(store.snapshot().results, history)
  stop()
  assert.equal(events.listenerCount('AttemptSubmitted'), 0)
})
