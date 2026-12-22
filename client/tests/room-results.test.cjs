const { test } = require('node:test')
const assert = require('node:assert/strict')
const fs = require('node:fs'), path = require('node:path'), ts = require('typescript')

const flush = async () => { for (let i = 0; i < 12; i++) await Promise.resolve() }
const deferred = () => { let resolve; const promise = new Promise(done => { resolve = done }); return { promise, resolve } }
function fixture({ preview = false, snapshots = false } = {}) {
  let cursor = 0, first = true, reads = 0, roomListener, hook;
  const slots = [], cleanups = [], listeners = { connection: new Set(), auth: new Set() };
  const status = deferred(), auth = deferred(), pending = [];
  const room = state => ({ room: { exam_id: 7, status: state, member_count: 1 } });
  const api = {
    getRoomDetails: async () => { ++reads; return pending.length ? pending.shift() : room('running') },
    getRoomResults: async () => ({ offset: 0, limit: 100, has_more: false,
      items: [{ exam_id: 7, user_id: 4, correct_count: 1 }] }),
    subscribeRoomChanges: listener => { roomListener = listener; return () => { roomListener = undefined } },
  };
  const react = {
    useState(initial) { const index = cursor++; if (!(index in slots)) slots[index] = initial;
      return [slots[index], value => { slots[index] = typeof value === 'function' ? value(slots[index]) : value }]; },
    useRef(initial) { const index = cursor++; return slots[index] ??= { current: initial }; },
    useCallback(callback) { cursor++; return callback; },
    useEffect(effect) { if (first) { const cleanup = effect(); if (cleanup) cleanups.push(cleanup) } },
  };
  const desktop = {
    getConnectionStatus: () => status.promise, getAuthState: () => auth.promise,
    onConnectionStatus: listener => { listeners.connection.add(listener); return () => listeners.connection.delete(listener) },
    onAuthState: listener => { listeners.auth.add(listener); return () => listeners.auth.delete(listener) },
  };
  const source = fs.readFileSync(path.join(__dirname, '../src/renderer/features/results/model/useRoomResults.ts'), 'utf8');
  const js = ts.transpileModule(source, { compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 } }).outputText;
  const module = { exports: {} };
  new Function('require', 'module', 'exports', 'window', js)(name => name === 'react' ? react
    : name.endsWith('/gateway') ? { useExamGateway: () => api }
    : name.endsWith('/previewAdapter') ? { isPreviewExam: () => preview }
    : assert.fail(`Unexpected import ${name}`), module, module.exports, { desktop });
  hook = module.exports.useRoomResults;
  const render = () => { cursor = 0; const value = hook(preview ? 'preview-room' : '7'); first = false; return value };
  render();
  if (!snapshots) { status.resolve({ state: 'connected' }); auth.resolve({ status: 'authenticated', user: { id: 4 } }) }
  return { render, room, pending, status, auth, listeners, reads: () => reads,
    connection: state => listeners.connection.forEach(fn => fn({ state })),
    identity: (state, id = 4) => listeners.auth.forEach(fn => fn({ status: state, user: { id } })),
    event: () => roomListener?.('7'), dispose: () => cleanups.forEach(fn => fn()) };
}

test('results reload after reconnect when room closed offline, waiting for session restore', async () => {
  const env = fixture(); await flush();
  assert.equal(env.render().details.room.status, 'running');
  env.connection('disconnected'); env.identity('restoring');
  assert.equal(env.render().details, null);
  env.pending.push(env.room('finished'));
  env.connection('connected'); env.event(); await flush();
  assert.equal(env.reads(), 1);
  env.identity('authenticated'); await flush();
  assert.equal(env.render().results.length, 1);
  assert.equal(env.render().details.room.status, 'finished');
  env.dispose();
  assert.equal(env.listeners.connection.size + env.listeners.auth.size, 0);
});

test('refresh keeps verified room results visible until the replacement snapshot is complete', async () => {
  const env = fixture({ snapshots: true });
  env.pending.push(env.room('finished'));
  env.status.resolve({ state: 'connected' }); env.auth.resolve({ status: 'authenticated', user: { id: 4 } });
  await flush();
  const before = env.render();
  assert.equal(before.results.length, 1);
  const refresh = deferred(); env.pending.push(refresh.promise); env.event(); await flush();
  const updating = env.render();
  assert.equal(updating.loading, true);
  assert.equal(updating.details, before.details);
  assert.equal(updating.results, before.results);
  refresh.resolve(env.room('finished')); await flush();
  assert.equal(env.render().loading, false);
  assert.equal(env.render().results.length, 1);
  env.dispose();
});

test('late reads from disconnected socket and initial snapshots cannot replace recovered results', async () => {
  const env = fixture({ snapshots: true }), old = deferred();
  env.pending.push(old.promise);
  env.connection('connected'); env.identity('authenticated'); await flush();
  assert.equal(env.reads(), 1);
  env.connection('disconnected'); env.identity('restoring');
  env.pending.push(env.room('finished'));
  env.connection('connected'); env.identity('authenticated'); await flush();
  old.resolve(env.room('running'));
  env.status.resolve({ state: 'disconnected' }); env.auth.resolve({ status: 'unauthenticated', user: null });
  await flush();
  assert.equal(env.render().details.room.status, 'finished');
  assert.equal(env.render().results.length, 1);
  env.dispose();
});

test('account changes invalidate pending results; previews load without connection subscriptions', async () => {
  const env = fixture(); await flush();
  const old = deferred(); env.pending.push(old.promise); env.event(); await flush();
  env.identity('unauthenticated'); old.resolve(env.room('finished')); await flush();
  assert.equal(env.render().details, null); assert.deepEqual(env.render().results, []);
  env.dispose();
  const preview = fixture({ preview: true }); await flush();
  assert.equal(preview.render().details.room.status, 'running');
  assert.equal(preview.listeners.connection.size + preview.listeners.auth.size, 0);
  preview.dispose();
});
