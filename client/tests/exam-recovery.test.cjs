const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs'), path = require('node:path'), ts = require('typescript');
const { EventEmitter } = require('node:events');
const flush = async () => { for (let i = 0; i < 80; i++) await Promise.resolve(); };
const deferred = () => { let resolve, reject; const promise = new Promise((yes, no) => { resolve = yes; reject = no; }); return { promise, resolve, reject }; };
const ok = data => ({ ok: true, data });
function loader(mocks = {}, globals = {}) {
  const cache = new Map();
  return function load(file) {
    let filename = path.resolve(__dirname, '../src', file);
    if (!fs.existsSync(filename)) filename = [filename + '.ts', filename + '.tsx'].find(fs.existsSync);
    if (cache.has(filename)) return cache.get(filename).exports;
    const module = { exports: {} }; cache.set(filename, module);
    const source = ts.transpileModule(fs.readFileSync(filename, 'utf8'), { compilerOptions: {
      module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022, jsx: ts.JsxEmit.ReactJSX,
    } }).outputText;
    const localRequire = name => Object.hasOwn(mocks, name) ? mocks[name]
      : name.startsWith('@/') ? load('renderer/' + name.slice(2))
      : name.startsWith('@shared/') ? load('shared/' + name.slice(8))
      : name.startsWith('.') ? load(path.resolve(path.dirname(filename), name)) : require(name);
    new Function('require', 'module', 'exports', ...Object.keys(globals), source)(localRequire, module, module.exports, ...Object.values(globals));
    return module.exports;
  };
}

// Chạy vòng render/effect với dependency và cleanup như hook thật; không dùng bộ hẹn giờ thực.
function hooks() {
  const slots = [];
  let cursor = 0, queued = false, active = true, body, value, effects;
  const same = (a, b) => a && b && a.length === b.length && a.every((item, index) => Object.is(item, b[index]));
  const schedule = () => { if (!queued && active) { queued = true; queueMicrotask(render); } };
  function render() {
    queued = false; if (!active) return;
    cursor = 0; effects = []; value = body();
    for (const effect of effects) effect();
  }
  const react = {
    useState(initial) {
      const index = cursor++;
      if (!slots[index]) slots[index] = { value: typeof initial === 'function' ? initial() : initial };
      return [slots[index].value, next => {
        const value = typeof next === 'function' ? next(slots[index].value) : next;
        if (!Object.is(value, slots[index].value)) { slots[index].value = value; schedule(); }
      }];
    },
    useRef(initial) { const index = cursor++; return slots[index] ??= { current: initial }; },
    useCallback(callback, deps) {
      const index = cursor++;
      if (!slots[index] || !same(slots[index].deps, deps)) slots[index] = { deps, value: callback };
      return slots[index].value;
    },
    useEffect(effect, deps) {
      const index = cursor++, previous = slots[index];
      if (!previous || !same(previous.deps, deps)) {
        const slot = { deps }; slots[index] = slot;
        effects.push(() => { previous?.cleanup?.(); slot.cleanup = effect(); });
      }
    },
  };
  return { react, mount(fn) { body = fn; render(); }, value: () => value,
    dispose() { active = false; for (const slot of slots) slot.cleanup?.(); } };
}

function practiceFixture() {
  let user = 7, host = 'server-a', rows = [{ exam_id: 1, mode: 'practice' }], starts = 0, listError;
  const api = {
    getAuthState: async () => ({ status: 'authenticated', user: { id: user } }),
    getConnectionSettings: async () => ok({ host, port: 5555 }),
    listMyExams: async ({ offset }) => {
      if (listError) throw listError;
      return ok({ items: rows.slice(offset, offset + 1), offset, limit: 1, has_more: offset + 1 < rows.length });
    },
    startPractice: async () => { starts++; return ok({ exam: { exam_id: 20 }, server_time: 1000 }); },
  };
  const { PracticeStartRecovery } = loader()('renderer/features/practice/model/practiceStartRecovery');
  return { api, recovery: new PracticeStartRecovery(api), starts: () => starts,
    setRows(value) { rows = value; }, setListError(value) { listError = value; },
    user(value) { user = value; }, host(value) { host = value; } };
}

function elements(node) {
  if (Array.isArray(node)) return node.flatMap(elements);
  return node && typeof node === 'object' && node.props
    ? [node, ...elements(node.props.children)] : [];
}

test('room review action waits for room closure; practice review is immediately available', async () => {
  const runner = hooks(), events = new EventEmitter(); let status = 'running';
  const desktop = { getExam: async () => ok({ exam: { status, attempt: { submitted_at: 100 } } }) };
  for (const name of ['ExamClosed', 'AuthState', 'ConnectionStatus']) desktop['on' + name] = fn => {
    events.on(name, fn); return () => events.off(name, fn);
  };
  const { ReviewExamButton } = loader({ react: runner.react }, { window: { desktop } })('renderer/features/history/components/reviewExamButton');
  runner.mount(() => ReviewExamButton({ result: { exam_id: 7, mode: 'room' } })); await flush();
  assert.equal(runner.value().type, 'p');
  status = 'finished'; events.emit('ExamClosed', { exam_id: 7 }); await flush();
  assert.ok(elements(runner.value()).some(node => node.props.to === '/app/rooms/7/review'));
  events.emit('ConnectionStatus', { state: 'disconnected' }); await flush();
  assert.equal(runner.value().type, 'p');
  runner.dispose(); assert.equal(events.eventNames().length, 0);
  const practice = hooks();
  const component = loader({ react: practice.react }, { window: { desktop } })('renderer/features/history/components/reviewExamButton').ReviewExamButton;
  practice.mount(() => component({ result: { exam_id: 8, mode: 'practice' } })); await flush();
  assert.ok(elements(practice.value()).some(node => node.props.to === '/app/practice/8/review'));
  practice.dispose();
});

for (const items of [[], [{ exam_id: 123, status: 'running', submitted_at: null }]]) {
  test(`starting a new practice clears the old ${items.length ? 'found' : 'empty'} recovery banner until completion`, async () => {
    const runner = hooks(), start = deferred(), navigation = [];
    const Form = () => null, Button = () => null;
    const api = { recoverPracticeStart: async () => ({ checked: true, items }), startPractice: () => start.promise };
    const { PracticePage } = loader({
      react: runner.react,
      'react-router': { Link: () => null, useNavigate: () => path => navigation.push(path) },
      '@/features/exam/model/gateway': { useExamGateway: () => api },
      '@/features/practice/components/examConfigurationForm': { ExamConfigurationForm: Form },
      '@/features/exam/components/previewNotice': { PreviewNotice: () => null },
      '@/components/layout/pageHeader': { PageHeader: () => null },
      '@/components/ui/button': { Button },
    })('renderer/features/practice/pages/practicePage');
    runner.mount(PracticePage); await flush();
    assert.ok(elements(runner.value()).some(node => node.props['aria-label'] === 'Kiểm tra bài vừa tạo'));
    const submission = elements(runner.value()).find(node => node.type === Form).props.onSubmit({});
    await flush();
    assert.equal(elements(runner.value()).some(node => node.props['aria-label'] === 'Kiểm tra bài vừa tạo'), false);
    assert.ok(elements(runner.value()).some(node => node.props.role === 'status' && /Đang chuẩn bị/.test(node.props.children)));
    start.resolve({ id: '124' }); await submission; await flush();
    assert.deepEqual(navigation, ['/app/practice/124/exam']);
    assert.equal(elements(runner.value()).some(node => node.props['aria-label'] === 'Kiểm tra bài vừa tạo'), false);
    runner.dispose();
  });
}

test('learner instructions hide only complete seed labels and preserve actual directions and source data', () => {
  const { learnerInstructions } = loader()('renderer/features/questions/model/learnerInstructions');
  const label = { type: 'text', text: 'NihonQuiz mock v1 · Nghe hiểu · N5 · Nghe nhiệm vụ · Mức 1 · Mẫu 019' };
  const direction = { type: 'text', text: '音声を聞いて、答えを一つ選んでください。' };
  const doc = { blocks: [label, direction, { type: 'audio', asset_version_id: 'audio-1' }] };
  assert.deepEqual(learnerInstructions(doc).blocks, doc.blocks.slice(1));
  assert.equal(doc.blocks.length, 3);
  assert.deepEqual(learnerInstructions({ blocks: [label] }), { blocks: [] });
  const real = { blocks: [{ type: 'text', text: 'NihonQuiz mock v1について読んでください。' },
    { type: 'paragraph', children: [direction] }] };
  assert.deepEqual(learnerInstructions(real), real);
});

test('uncertain practice is not replayed; recovery follows every page and includes a finished new attempt', async () => {
  const env = practiceFixture(); let starts = 0;
  env.api.startPractice = async () => {
    starts++;
    env.setRows([{ exam_id: 30, mode: 'practice', status: 'finished' }, { exam_id: 29, mode: 'room' }, { exam_id: 1, mode: 'practice' }]);
    return { ok: false, error: { code: 'OUTCOME_UNKNOWN', message: 'lost response' } };
  };
  await assert.rejects(env.recovery.start({}), { code: 'OUTCOME_UNKNOWN' });
  await assert.rejects(env.recovery.start({}), { code: 'OUTCOME_UNKNOWN' });
  assert.equal(starts, 1);
  env.setListError(new Error('offline'));
  await assert.rejects(env.recovery.recover(), /liên lạc/);
  await assert.rejects(env.recovery.start({}), { code: 'OUTCOME_UNKNOWN' });
  assert.equal(starts, 1);
  env.setListError(undefined);
  assert.deepEqual(await env.recovery.recover(), { checked: true, items: [{ exam_id: 30, mode: 'practice', status: 'finished' }] });
  assert.deepEqual(await env.recovery.recover(), { checked: false, items: [] });
});

test('failed IPC create stays uncertain; an empty verified recovery allows an intentional new create', async () => {
  const env = practiceFixture(); let starts = 0;
  env.api.startPractice = async () => { if (++starts === 1) throw new Error('IPC lost'); return ok({ exam: { exam_id: 20 }, server_time: 1000 }); };
  await assert.rejects(env.recovery.start({}), { code: 'OUTCOME_UNKNOWN' });
  assert.deepEqual(await env.recovery.recover(), { checked: true, items: [] });
  assert.equal((await env.recovery.start({})).exam.exam_id, 20);
  assert.equal(starts, 2);
});

test('known create rejection may be retried, while pending recovery stays scoped to account and server', async () => {
  const env = practiceFixture();
  env.api.startPractice = async () => ({ ok: false, error: { code: 'INSUFFICIENT_QUESTIONS', message: 'Kho thiếu' } });
  await assert.rejects(env.recovery.start({}), { code: 'INSUFFICIENT_QUESTIONS' });
  assert.deepEqual(await env.recovery.recover(), { checked: false, items: [] });
  env.api.startPractice = async () => ({ ok: false, error: { code: 'OUTCOME_UNKNOWN', message: 'unknown' } });
  await assert.rejects(env.recovery.start({}), { code: 'OUTCOME_UNKNOWN' });
  env.user(8); assert.deepEqual(await env.recovery.recover(), { checked: false, items: [] });
  env.user(7); env.host('server-b'); assert.deepEqual(await env.recovery.recover(), { checked: false, items: [] });
  env.host('server-a'); await assert.rejects(env.recovery.start({}), { code: 'OUTCOME_UNKNOWN' });
});

test('account replacement during preflight never sends START_PRACTICE', async () => {
  const env = practiceFixture(), list = deferred();
  env.api.listMyExams = () => list.promise;
  const start = env.recovery.start({}); await flush();
  env.user(8); list.resolve(ok({ items: [], offset: 0, limit: 100, has_more: false }));
  await assert.rejects(start, /Phiên làm việc/);
  assert.equal(env.starts(), 0);
});

test('practice preflight reads only the newest exam even with many history pages', async () => {
  const env = practiceFixture(), calls = [];
  env.api.listMyExams = async input => {
    calls.push(input);
    return ok({ items: [{ exam_id: 900, mode: 'room' }], offset: 0, limit: 1, has_more: true });
  };
  assert.equal((await env.recovery.start({})).exam.exam_id, 20);
  assert.deepEqual(calls, [{ offset: 0, limit: 1 }]);
});

test('empty history watermark still recovers the first created practice', async () => {
  const env = practiceFixture(); env.setRows([]);
  env.api.startPractice = async () => {
    env.setRows([{ exam_id: 1, mode: 'practice' }]);
    return { ok: false, error: { code: 'OUTCOME_UNKNOWN' } };
  };
  await assert.rejects(env.recovery.start({}), { code: 'OUTCOME_UNKNOWN' });
  assert.deepEqual((await env.recovery.recover()).items, [{ exam_id: 1, mode: 'practice' }]);
});

test('an internal create error also requires reconciliation because a response can fail after commit', async () => {
  const env = practiceFixture();
  env.api.startPractice = async () => {
    env.setRows([{ exam_id: 20, mode: 'practice' }, { exam_id: 1, mode: 'practice' }]);
    return { ok: false, error: { code: 'INTERNAL_ERROR', message: 'Response failed' } };
  };
  await assert.rejects(env.recovery.start({}), { code: 'OUTCOME_UNKNOWN' });
  assert.deepEqual((await env.recovery.recover()).items, [{ exam_id: 20, mode: 'practice' }]);
});

test('media queue keeps cancelled active IPCs within the limit and skips obsolete waiting groups', async () => {
  const { AssetDownloadQueue } = loader()('renderer/features/exam/model/assetDownloadQueue');
  const queue = new AssetDownloadQueue(), calls = [], pending = [], aborts = [];
  let active = 0, maximum = 0;
  const request = id => {
    const abort = new AbortController(); aborts.push(abort);
    const result = queue.run(async () => {
      calls.push(id); active++; maximum = Math.max(maximum, active);
      const wait = deferred(); pending.push(wait);
      try { return await wait.promise; } finally { active--; }
    }, abort.signal);
    return result;
  };
  const a = request(1), b = request(2), obsolete = request(3), current = request(4);
  const cancelled = [a, b, obsolete].map(result => assert.rejects(result, { name: 'AbortError' }));
  await flush(); aborts[0].abort(); aborts[1].abort(); aborts[2].abort();
  await Promise.all(cancelled);
  assert.deepEqual(calls, [1, 2]);
  pending[0].resolve('old'); await flush();
  assert.deepEqual(calls, [1, 2, 4]);
  pending[1].resolve('old'); pending[2].resolve('current');
  assert.equal(await current, 'current'); assert.equal(maximum, 2);
  queue.dispose();
});

test('disposing media queue drops pending work and rejects new work without starting it', async () => {
  const { AssetDownloadQueue } = loader()('renderer/features/exam/model/assetDownloadQueue');
  const queue = new AssetDownloadQueue(), wait = deferred(); let calls = 0;
  const jobs = [1, 2, 3].map(() => queue.run(() => { calls++; return wait.promise; }));
  const rejected = jobs.map(job => assert.rejects(job, { name: 'AbortError' }));
  await flush(); queue.dispose(); await Promise.all(rejected);
  await assert.rejects(queue.run(async () => { calls++; }), { name: 'AbortError' });
  wait.resolve(); await flush(); assert.equal(calls, 2);
});

test('live adapter and media hook load the current group after fast navigation without leaking object URLs', async () => {
  const runner = hooks(), pending = [], calls = [], created = [], revoked = [];
  const originalCreate = URL.createObjectURL, originalRevoke = URL.revokeObjectURL;
  URL.createObjectURL = () => { const url = 'blob:review-' + created.length; created.push(url); return url; };
  URL.revokeObjectURL = url => revoked.push(url);
  let adapter;
  try {
    const load = loader({ react: runner.react, './gateway': { useExamGateway: () => adapter } });
    adapter = load('renderer/features/exam/model/liveAdapter').createLiveExamAdapter({
      downloadAsset: input => { calls.push(input.asset_id); const item = deferred(); pending.push(item); return item.promise; },
    });
    const { useExamMedia } = load('renderer/features/exam/model/useExamMedia');
    let setGroup;
    const group = id => ({ group_position: id, assets: [{ id: String(id), media_type: 'audio/wav', byte_size: 1, sha256: 'a'.repeat(64) }] });
    runner.mount(() => {
      const [current, update] = runner.react.useState(group(1)); setGroup = update;
      return useExamMedia('7', current, true);
    });
    await flush(); setGroup(group(2)); await flush(); setGroup(group(3)); await flush(); setGroup(group(4)); await flush();
    assert.deepEqual(calls, ['1', '2']); assert.equal(runner.value().pending, true);
    pending[0].resolve(ok(new Uint8Array([1]))); await flush();
    assert.deepEqual(calls, ['1', '2', '4']);
    pending[1].resolve(ok(new Uint8Array([2]))); pending[2].resolve(ok(new Uint8Array([4]))); await flush();
    assert.deepEqual(runner.value().assets, { 4: 'blob:review-0' });
    assert.equal(runner.value().failed, false); assert.equal(runner.value().pending, false);
    assert.equal(created.length, 1);
    runner.dispose(); assert.deepEqual(revoked, created);
  } finally { adapter?.dispose(); URL.createObjectURL = originalCreate; URL.revokeObjectURL = originalRevoke; }
});

test('review media reuses downloaded files across groups and releases the cache on unmount', async () => {
  const runner = hooks(), calls = [], revoked = [];
  const originalRevoke = URL.revokeObjectURL;
  URL.revokeObjectURL = url => revoked.push(url);
  try {
    const api = { getExamAsset: async (_exam, id) => { calls.push(id); return { url: 'blob:' + id } } };
    const { useExamMedia } = loader({ react: runner.react, './gateway': { useExamGateway: () => api } })('renderer/features/exam/model/useExamMedia');
    const group = (position, id) => ({ group_position: position, assets: [{ id, sha256: 'a'.repeat(64), byte_size: 1 }] });
    let change;
    runner.mount(() => { const [current, set] = runner.react.useState(group(1, 'audio')); change = set; return useExamMedia('18', current, true, true) });
    await flush(); assert.deepEqual(calls, ['audio']);
    change(group(2, 'audio')); await flush();
    assert.deepEqual(calls, ['audio']); assert.equal(runner.value().assets.audio, 'blob:audio');
    change(group(3, 'image')); await flush();
    change(group(1, 'audio')); await flush();
    assert.deepEqual(calls, ['audio', 'image']); assert.equal(runner.value().pending, false);
    assert.deepEqual(revoked, []);
    runner.dispose(); assert.deepEqual(revoked.sort(), ['blob:audio', 'blob:image']);
  } finally { URL.revokeObjectURL = originalRevoke }
});

test('media placeholders show loading until the download has actually failed', () => {
  const { renderToStaticMarkup } = require('react-dom/server');
  const React = require('react');
  const { ContentDocumentView } = loader()('renderer/features/questions/components/contentDocumentView');
  const document = { blocks: [{ type: 'audio', asset_version_id: 'audio' }, { type: 'image', asset_version_id: 'image' }] };
  const pending = renderToStaticMarkup(React.createElement(ContentDocumentView, { document, mediaPending: true }));
  assert.match(pending, /Đang tải âm thanh/); assert.match(pending, /Đang tải hình minh họa/);
  assert.doesNotMatch(pending, /Không thể tải/);
  const failed = renderToStaticMarkup(React.createElement(ContentDocumentView, { document, mediaPending: false }));
  assert.match(failed, /Không thể tải âm thanh/);
});

for (const target of ['exam', 'results']) for (const failure of ['getConnectionStatus', 'getAuthState']) {
  test(`${target}: retry rereads a failed initial ${failure} without waiting for another event`, async () => {
    const runner = hooks(), events = new EventEmitter(); let statusReads = 0, authReads = 0;
    const desktop = {
      getConnectionStatus: async () => { if (++statusReads === 1 && failure === 'getConnectionStatus') throw new Error('IPC'); return { state: 'connected' }; },
      getAuthState: async () => { if (++authReads === 1 && failure === 'getAuthState') throw new Error('IPC'); return { status: 'authenticated', user: { id: 7 } }; },
    };
    for (const name of ['AttemptUpdated', 'AuthState', 'ConnectionStatus']) desktop['on' + name] = fn => { events.on(name, fn); return () => events.off(name, fn); };
    const api = {
      subscribeRoomChanges: fn => { events.on('room', fn); return () => events.off('room', fn); },
      getExamState: async () => ({ server_time: 1000, exam: { exam_id: 7, status: 'running', started_at: 1000, deadline_at: 1300,
        current_section_position: 1, sections: [{ position: 1, start_offset_seconds: 0, duration_seconds: 300 }],
        attempt: { submitted_at: null, answers_revision: 0 } } }),
      getExamAnswers: async () => ({ exam_id: 7, answers_revision: 0, items: [], next_after_position: null }),
      getExamSection: async () => ({ exam_id: 7, section: { position: 1 }, groups: [], next_after_group_position: null }),
      getRoomDetails: async () => ({ room: { exam_id: 7, status: 'finished', member_count: 1 } }),
      getRoomResults: async () => ({ offset: 0, limit: 100, has_more: false, items: [{ exam_id: 7, user_id: 7 }] }),
    };
    const load = loader({ react: runner.react, './gateway': { useExamGateway: () => api },
      '@/features/exam/model/gateway': { useExamGateway: () => api },
    }, { window: { desktop }, document: { addEventListener() {}, removeEventListener() {} }, setInterval: () => 1, clearInterval() {} });
    const hook = target === 'exam' ? load('renderer/features/exam/model/useExam').useExam
      : load('renderer/features/results/model/useRoomResults').useRoomResults;
    runner.mount(() => hook('7')); await flush();
    assert.match(runner.value().error, /kết nối/);
    await runner.value().reload(); await flush();
    assert.equal(runner.value().error, ''); assert.equal(runner.value().loading, false);
    assert.equal(statusReads, 2); assert.equal(authReads, 2);
    assert.ok(target === 'exam' ? runner.value().data : runner.value().results.length === 1);
    runner.dispose(); assert.equal(events.eventNames().length, 0);
  });
}
