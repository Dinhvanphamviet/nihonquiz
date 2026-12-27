const { test } = require('node:test')
const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')
const ts = require('typescript')

function load(file, mocks = {}) {
  const filename = path.resolve(__dirname, '../src', file)
  const source = ts.transpileModule(fs.readFileSync(filename, 'utf8'), {
    compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022, jsx: ts.JsxEmit.ReactJSX },
  }).outputText
  const module = { exports: {} }
  const localRequire = name => Object.hasOwn(mocks, name) ? mocks[name]
    : name.startsWith('.') ? load(path.resolve(path.dirname(filename), `${name}.ts`), mocks) : require(name)
  new Function('require', 'module', 'exports', source)(localRequire, module, module.exports)
  return module.exports
}
const { uploadMime } = load('renderer/features/bank/model/editor.ts')
const flush = () => new Promise(resolve => setImmediate(resolve))
const bytes = new Uint8Array([1, 2, 3])
const asset = kind => ({ id: `uploaded-${kind}`, kind, media_type: kind === 'image' ? 'image/png' : 'audio/wav', byte_size: bytes.length, sha256: 'a'.repeat(64) })
const file = kind => ({ name: kind === 'image' ? 'test.png' : 'test.wav', type: asset(kind).media_type, size: bytes.length, arrayBuffer: async () => bytes.buffer })

function* elements(node) {
  if (Array.isArray(node)) { for (const child of node) yield* elements(child); return }
  if (!node || typeof node !== 'object') return
  yield node
  yield* elements(node.props?.children)
}

// Drive the real component's file-change handler; only its hooks, IPC and UI shell are fixtures.
function mount(t, { kind, choose = true, upload = async () => asset(kind), items = [] } = {}) {
  const effects = [], chosen = [], calls = [], messages = [], errors = [], states = []
  let reloads = 0, slot = 0
  const previousWindow = global.window
  global.window = { desktop: {
    onBankUploadProgress: () => () => {},
    cancelBankUpload: async () => ({ ok: true, data: {} }),
    uploadBankAsset: async input => { calls.push(input); return upload(input) },
  } }
  t.after(() => { global.window = previousWindow })
  const react = {
    useRef: current => ({ current }),
    useState: initial => { const index = slot++; return [initial, value => states.push({ index, value })] },
    useEffect: effect => effects.push(effect),
  }
  const component = load('renderer/features/bank/pages/assetsPage.tsx', {
    react,
    'sonner': { toast: { success: message => messages.push(message), error: message => errors.push(message) } },
    'lucide-react': { FileAudio: 'icon', Image: 'icon', Upload: 'icon' },
    '@shared/protocol': { DEFAULT_BANK_MAX_FILE_BYTES: 100 * 1024 * 1024 },
    '@/components/ui/skeleton': { Skeleton: 'skeleton' },
    '@/components/ui/button': { Button: 'button' },
    '@/components/ui/dialog': Object.fromEntries(['Dialog', 'DialogContent', 'DialogDescription', 'DialogHeader', 'DialogTitle'].map(key => [key, key])),
    '@/components/layout/pageHeader': { PageHeader: 'header' },
    '../components/common': { BankPager: 'pager', ReadStatus: 'status', panel: 'panel' },
    '../components/contentEditor': { MediaPreview: 'preview' },
    '../model/editor': { uploadMime },
    '../model/useBank': {
      bankData: promise => promise,
      useBank: () => ({ pending: false, uncertain: false, write: async call => call() }),
      useBankRead: () => ({ data: { items, has_more: false }, loading: false, error: '', reload: () => { reloads++ } }),
    },
  })
  const tree = component.AssetsPanel({ kind, onChoose: choose ? value => chosen.push(value) : undefined })
  const input = [...elements(tree)].find(node => node.type === 'input' && node.props.type === 'file')
  const cleanups = effects.map(effect => effect()).filter(value => typeof value === 'function')
  t.after(() => cleanups.forEach(cleanup => cleanup()))
  return {
    chosen, calls, messages, errors, states, tree,
    get reloads() { return reloads },
    select(value) {
      const target = { files: value ? [value] : [], value: 'selected-file' }
      input.props.ref.current = target
      input.props.onChange({ target })
      assert.equal(target.value, '', 'the input resets so the same file can be retried')
    },
  }
}

for (const kind of ['image', 'audio']) {
  test(`upload from ${kind} picker attaches the returned asset immediately without reloading the library`, async t => {
    const expected = asset(kind), h = mount(t, { kind, upload: async () => expected })
    h.select(file(kind)); await flush()
    assert.deepEqual(h.chosen, [expected])
    assert.deepEqual(h.calls, [{ kind, media_type: expected.media_type, bytes }])
    assert.equal(h.reloads, 0, 'attachment must not depend on a second list request or selection')
    assert.deepEqual(h.messages, ['Đã tải lên và gắn tệp.'])
  })
}

test('waits for upload completion before attaching the asset, then attaches exactly once', async t => {
  let finish
  const pending = new Promise(resolve => { finish = resolve })
  const h = mount(t, { kind: 'audio', upload: () => pending })
  h.select(file('audio')); await flush()
  assert.equal(h.calls.length, 1); assert.deepEqual(h.chosen, [])
  finish(asset('audio')); await flush(); await flush()
  assert.deepEqual(h.chosen, [asset('audio')])
})

test('failed or cancelled upload leaves the picker open and does not attach or show success', async t => {
  const h = mount(t, { kind: 'image', upload: async () => undefined })
  h.select(file('image')); await flush()
  assert.equal(h.calls.length, 1)
  assert.deepEqual(h.chosen, []); assert.deepEqual(h.messages, []); assert.equal(h.reloads, 0)
})

test('empty files, wrong media kind and cancelling file selection never upload or attach', async t => {
  const h = mount(t, { kind: 'audio' })
  h.select(undefined)
  h.select({ ...file('audio'), size: 0 })
  h.select(file('image')); await flush()
  assert.deepEqual(h.calls, []); assert.deepEqual(h.chosen, []); assert.deepEqual(h.messages, [])
  assert.deepEqual(h.errors, ['Tệp đang trống. Hãy chọn tệp khác.', 'Hãy chọn tệp âm thanh được hỗ trợ.'])
})

test('unreadable file never uploads or attaches and reports the read error', async t => {
  const h = mount(t, { kind: 'image' })
  h.select({ ...file('image'), arrayBuffer: async () => { throw new Error('Cannot read') } }); await flush()
  assert.deepEqual(h.calls, []); assert.deepEqual(h.chosen, [])
  assert.deepEqual(h.errors, ['Không đọc được tệp đã chọn.'])
})

test('upload in the standalone media library still refreshes the list without attaching', async t => {
  const h = mount(t, { choose: false, upload: async () => asset('image') })
  h.select(file('image')); await flush()
  assert.equal(h.reloads, 1); assert.deepEqual(h.chosen, [])
  assert.deepEqual(h.messages, ['Đã tải tệp lên.'])
})

test('choosing an existing asset still uses the same attachment callback without uploading', t => {
  const expected = asset('image'), h = mount(t, { kind: 'image', items: [expected] })
  const button = [...elements(h.tree)].find(node => node.type === 'button' && node.props.children === 'Chọn tệp')
  button.props.onClick()
  assert.deepEqual(h.chosen, [expected]); assert.deepEqual(h.calls, [])
})
