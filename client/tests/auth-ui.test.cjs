const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')
const ts = require('typescript')
const { test } = require('node:test')

function load(file, react = {}) {
  const source = ts.transpileModule(fs.readFileSync(path.join(__dirname, '../src/renderer', file), 'utf8'), {
    compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022, jsx: ts.JsxEmit.ReactJSX },
  }).outputText
  const module = { exports: {} }
  const localRequire = name => name === 'react' ? react
    : name.startsWith('@shared/') ? load(`../shared/${name.slice(8)}.ts`, react) : require(name)
  new Function('require', 'module', 'exports', source)(localRequire, module, module.exports)
  return module.exports
}
const user = { id: 3, username: 'viet', display_name: 'Việt', role: 'user' }
const unauthenticated = { status: 'unauthenticated', user: null }
const authenticated = { status: 'authenticated', user }
const ok = data => ({ ok: true, data })
const deferred = () => { let resolve, reject; const promise = new Promise((a, b) => { resolve = a; reject = b }); return { promise, resolve, reject } }

function mount(t, desktop) {
  const states = [], refs = [], effects = []
  let s = 0, r = 0, count = 0, listener, stopped = 0
  const react = {
    createContext: () => ({}),
    useState(initial) { const i = s++; if (!(i in states)) states[i] = initial; return [states[i], value => { states[i] = value }] },
    useRef(initial) { const i = r++; return refs[i] ??= { current: initial } },
    useEffect(effect) { if (!count) effects.push(effect) },
  }
  const previous = global.window
  global.window = { desktop: { onAuthState(fn) { listener = fn; return () => { ++stopped } }, ...desktop } }
  t.after(() => { if (previous === undefined) delete global.window; else global.window = previous })
  const { useAuthController } = load('features/auth/hooks/useAuth.tsx', react)
  const render = () => { s = r = 0; const result = useAuthController(); ++count; return result }
  render(); const cleanup = effects[0]()
  let closed = false
  const unmount = () => { if (!closed) { closed = true; cleanup() } }
  t.after(unmount)
  return { render, emit: value => listener(value), unmount, states, stopped: () => stopped }
}

test('auth form constraints use UTF-8 bytes and reject invalid Unicode/NUL without trimming passwords', () => {
  const { validateSignIn, validateSignUp, displayNameError } = load('features/auth/lib/validation.ts')
  assert.deepEqual(validateSignIn({ username: 'Viet_01', password: ' 123456 ' }), {})
  for (const username of ['', 'ab', ' viet ', 'việt', 'x'.repeat(33)]) assert.ok(validateSignIn({ username, password: 'password' }).username)
  for (const password of ['1234567', 'あ'.repeat(43), 'x\0xxxxxx', '\ud800xxxxxxx']) assert.ok(validateSignIn({ username: 'viet', password }).password)
  assert.equal(validateSignIn({ username: 'viet', password: 'あ'.repeat(42) }).password, undefined)
  assert.equal(displayNameError('  Việt  '), undefined)
  assert.equal(displayNameError('あ'.repeat(66)), undefined)
  assert.ok(displayNameError('あ'.repeat(67)))
  assert.ok(displayNameError('   ')); assert.ok(displayNameError('\ud800'))
  assert.ok(validateSignUp({ displayName: 'Việt', username: 'viet', password: 'password', confirmPassword: 'different' }).confirmPassword)
})

test('form errors explain missing, short, long and invalid values without storage or encoding jargon', () => {
  const { validateSignIn, validateSignUp, displayNameError } = load('features/auth/lib/validation.ts')
  const empty = validateSignUp({ displayName: '', username: '', password: '', confirmPassword: '' })
  assert.equal(empty.username, 'Vui lòng nhập tên đăng nhập.')
  assert.equal(empty.password, 'Vui lòng nhập mật khẩu.')
  assert.equal(empty.displayName, 'Vui lòng nhập tên hiển thị.')
  assert.equal(empty.confirmPassword, 'Vui lòng nhập lại mật khẩu.')
  const messages = Object.values(empty)
  for (const [password, expected] of [['short', /quá ngắn/], ['あ'.repeat(43), /quá dài/], ['\ud8001234567', /không được hỗ trợ/]]) {
    const message = validateSignIn({ username: 'viet', password }).password
    assert.match(message, expected); messages.push(message)
  }
  messages.push(displayNameError('あ'.repeat(67)), displayNameError('\0'))
  for (const message of messages) assert.doesNotMatch(message, /byte|UTF-8|encoding|payload|trim/i)
  assert.deepEqual(validateSignIn({ username: 'viet', password: 'あいう' }), {})
})

test('registration enforces character count, number and special symbol while old login stays valid', () => {
  const { validateSignIn, validateSignUp } = load('features/auth/lib/validation.ts')
  const cases = JSON.parse(fs.readFileSync(path.join(__dirname, '../../server/tests/registration_password_cases.json'), 'utf8'))
  for (const item of cases) {
    const errors = validateSignUp({ username: 'viet', displayName: 'Việt', password: item.password, confirmPassword: item.password })
    assert.equal(!errors.password, item.valid, item.name)
    if (item.valid) assert.deepEqual(validateSignIn({ username: 'viet', password: item.password }), {}, item.name + ' can log in')
  }
  const signUp = password => validateSignUp({ username: 'viet', displayName: 'Việt', password, confirmPassword: password })
  assert.equal(signUp('x'.repeat(126) + '1!').password, undefined)
  assert.match(signUp('x'.repeat(127) + '1!').password, /quá dài/)
  assert.equal(signUp('あ'.repeat(42) + '1!').password, undefined)
  assert.match(signUp('あ'.repeat(43) + '1!').password, /quá dài/)
  assert.match(signUp('\ud800abcdefg1!').password, /không được hỗ trợ/)
  for (const password of ['password', 'oldpass8', 'あいう', ' 123456 ']) {
    assert.deepEqual(validateSignIn({ username: 'viet', password }), {})
    assert.ok(signUp(password).password)
  }
  assert.match(signUp('abcdef1!').password, /ít nhất 9 ký tự/)
  assert.match(signUp('abcdefgh!').password, /chữ số/)
  assert.match(signUp('abcdefgh1').password, /ký tự đặc biệt/)
})

test('account operation errors stay with the calling form or dialog instead of duplicating the global banner', async t => {
  const failure = { ok: false, error: { code: 'INVALID_CREDENTIALS', message: 'Tên đăng nhập hoặc mật khẩu không đúng.', details: {} } }
  const env = mount(t, { getAuthState: async () => unauthenticated, login: async () => failure })
  await Promise.resolve()
  assert.deepEqual(await env.render().login({ username: 'viet', password: 'password' }), failure)
  assert.equal(env.render().error, null)
  assert.equal(env.render().pending, false)
})

test('auth event wins over pending initial snapshot; listener and pending reads clean up on unmount', async t => {
  const initial = deferred(), env = mount(t, { getAuthState: () => initial.promise })
  env.emit(authenticated); initial.resolve(unauthenticated); await Promise.resolve()
  assert.deepEqual(env.render().state, authenticated); assert.equal(env.render().loading, false)
  env.unmount(); const before = [...env.states]; env.emit(unauthenticated)
  assert.deepEqual(env.states, before); assert.equal(env.stopped(), 1)
})

test('failed initial auth read can recover from login result without event; register does not authenticate', async t => {
  const env = mount(t, { getAuthState: async () => { throw new Error('IPC read failure') },
    register: async () => ok(user), login: async () => ok(user) })
  await Promise.resolve(); assert.ok(env.render().error)
  await env.render().register({ username: 'viet', display_name: 'Việt', password: 'password' })
  assert.deepEqual(env.render().state, unauthenticated)
  await env.render().login({ username: 'viet', password: 'password' })
  assert.deepEqual(env.render().state, authenticated); assert.equal(env.render().loading, false)
  assert.equal(env.render().error, null)
})

test('fresh auth event wins over profile response, retry read and older initial read', async t => {
  const initial = deferred(), profile = deferred()
  const env = mount(t, { getAuthState: () => initial.promise, getProfile: () => profile.promise })
  env.emit(authenticated)
  const reading = env.render().getProfile()
  const renamed = { status: 'authenticated', user: { ...user, display_name: 'Tên mới' } }
  env.emit(renamed); profile.resolve(ok({ user })); await reading
  assert.deepEqual(env.render().state, renamed)
  initial.resolve(unauthenticated); await Promise.resolve()
  assert.deepEqual(env.render().state, renamed)
})

test('logout supersedes pending login and preserves offline/storage error after local logout event', async t => {
  const login = deferred(), failure = { ok: false, error: { code: 'SESSION_STORAGE_ERROR', message: 'Không thể xóa phiên đã lưu.', details: {} } }
  let env
  env = mount(t, { getAuthState: async () => unauthenticated, login: () => login.promise,
    logout: async () => { env.emit(unauthenticated); return failure } })
  await Promise.resolve()
  const entering = env.render().login({ username: 'viet', password: 'password' })
  assert.equal((await env.render().logout()).ok, false)
  login.resolve(ok(user)); assert.equal(await entering, null)
  assert.deepEqual(env.render().state, unauthenticated)
  assert.equal(env.render().error, failure.error.message); assert.equal(env.render().pending, false)
})

test('duplicate submits are not sent; stale action completions cannot update after unmount', async t => {
  let calls = 0
  const response = deferred(), env = mount(t, { getAuthState: async () => unauthenticated,
    login: () => { ++calls; return response.promise } })
  await Promise.resolve()
  const entering = env.render().login({ username: 'viet', password: 'password' })
  assert.equal(await env.render().login({ username: 'viet', password: 'password' }), null)
  assert.equal(calls, 1)
  env.unmount(); const before = [...env.states]
  response.resolve(ok(user)); assert.equal(await entering, null)
  assert.deepEqual(env.states, before)
})

test('overlapping auth snapshot retries accept only the latest request', async t => {
  const first = deferred(), second = deferred()
  let calls = 0
  const env = mount(t, { getAuthState: () => ++calls === 1 ? first.promise : second.promise })
  const refreshing = env.render().refresh()
  first.resolve(unauthenticated); await Promise.resolve()
  assert.equal(env.render().loading, true)
  second.resolve(authenticated); await refreshing
  assert.deepEqual(env.render().state, authenticated)
})
