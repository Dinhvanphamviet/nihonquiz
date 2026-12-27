const { test } = require('node:test')
const assert = require('node:assert/strict')
const fs = require('node:fs'), path = require('node:path'), ts = require('typescript')
const cache = new Map()
function load(file) {
  file = path.resolve(__dirname, '../src/renderer', file)
  if (!fs.existsSync(file)) file = [file + '.ts', file + '.tsx', path.join(file, 'index.ts')].find(fs.existsSync)
  if (cache.has(file)) return cache.get(file).exports
  const module = { exports: {} }; cache.set(file, module)
  const js = ts.transpileModule(fs.readFileSync(file, 'utf8'), { compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022, jsx: ts.JsxEmit.ReactJSX } }).outputText
  const localRequire = name => name.startsWith('@/') ? load(name.slice(2)) : name.startsWith('.') ? load(path.resolve(path.dirname(file), name)) : require(name)
  new Function('module', 'exports', 'require', js)(module, module.exports, localRequire)
  return module.exports
}
const { createPreviewAdapter } = load('features/exam/model/previewAdapter')
const { createExamUiGateway } = load('features/exam/model/gateway')
const { loadExam } = load('features/exam/model/loadExam')
const { buildExamConfig } = load('features/practice/model/validation')
const config = { exam_format: 'custom', selection_mode: 'total', jlpt_level: 'N3', topic_id: null, duration_seconds: 1800, difficulty_quotas: { 1: 10, 2: 0, 3: 0, 4: 0, 5: 0 } }

test('preview catalog preserves 21 types / 83 level pairs and offers no JLPT creation templates', async () => {
  const api = createPreviewAdapter(7), catalog = await api.getRoomCreationCatalog()
  const pairs = await Promise.all(['N5','N4','N3','N2','N1'].map(level => api.getAvailableRoomTypes(level, null)))
  assert.equal(new Set(pairs.flat().map(t => t.question_type)).size, 21)
  assert.equal(pairs.flat().length, 83)
  assert.deepEqual(catalog.topics.map(t => t.name), ['Từ vựng','Ngữ pháp','Đọc hiểu','Nghe hiểu'])
  assert.equal(Object.hasOwn(catalog,'jlptTemplates'),false)
  await assert.rejects(api.startPractice({...config,exam_format:'jlpt'}),/Chỉ hỗ trợ đề tùy chỉnh/)
})
test('a real numeric exam never falls back to a preview or calls DesktopAPI', async () => {
  const gateway = createExamUiGateway(createPreviewAdapter(7))
  await assert.rejects(gateway.getExamState('123'), /chờ kết nối/)
  await assert.rejects(gateway.getRoomDetails('123'), /chờ kết nối/)
  assert.throws(() => gateway.submitExam('123'), /chờ kết nối/)
})
test('connected adapter errors stay errors; preview routing is explicit', async () => {
  const preview = createPreviewAdapter(7), live = { ...preview, getExamState: async () => { throw new Error('offline') } }
  const gateway = createExamUiGateway(preview, live)
  await assert.rejects(gateway.getExamState('123'), /offline/)
  assert.equal((await gateway.getExamState('preview-room')).exam.mode, 'room')
})
test('all 21 types renderable, quick responses numeric, target IDs present and no solutions in public data', async () => {
  const api = createPreviewAdapter(7), data = await loadExam('preview-all', api)
  assert.equal(new Set(data.questions.map(q => q.question_type)).size, 21)
  assert.ok(data.questions.some(q => q.stimuli.length === 2))
  const quick = data.questions.find(q => q.question_type === 'listening_quick')
  assert.ok(quick.options.every(o => o.presentation === 'number_only' && o.content === null))
  assert.ok(!JSON.stringify(data).includes('correct_option_position'))
  assert.ok(!JSON.stringify(data).includes('solutions'))
  assert.ok(Object.keys(data.assets).length >= 7)
})
test('practice honors exact total, validates options, clear and revision; result is private and immutable after submission', async () => {
  const api = createPreviewAdapter(7), created = await api.startPractice(config), id = created.id
  const data = await loadExam(id, api), question = data.questions[0]
  assert.equal(data.questions.length,10)
  await assert.rejects(api.saveExamAnswer(id, question.position, 999), /không hợp lệ/)
  await api.saveExamAnswer(id, question.position, question.options[0].position)
  await assert.rejects(api.getExamAnswers(id, 0), e => e.code === 'ANSWERS_CHANGED')
  await api.saveExamAnswer(id, question.position, null)
  let session = await api.getExamState(id)
  assert.equal(session.exam.attempt.answer_count, 0)
  await api.saveExamAnswer(id, question.position, question.options[0].position)
  const result = await api.submitExam(id)
  assert.equal(result.user_id, 7)
  assert.equal(result.question_count, 10)
  assert.equal(result.correct_count, 1)
  await assert.rejects(api.saveExamAnswer(id, 1, 2), /kết thúc/)
  assert.deepEqual(await api.submitExam(id), result)
})
test('section timing locks earlier answers and timeout comes from adapter state', async () => {
  let now = 1000
  const api = createPreviewAdapter(7, () => now), first = await api.getExamState('preview-sections')
  const data = await loadExam('preview-sections', api)
  assert.equal(first.exam.current_section_position, 1)
  now += first.exam.sections[0].duration_seconds
  assert.equal((await api.getExamState('preview-sections')).exam.current_section_position, 2)
  await assert.rejects(api.saveExamAnswer('preview-sections', data.questions[0].position, 1), /không hợp lệ/)
  now = first.exam.deadline_at
  const ended = await api.getExamState('preview-sections')
  assert.equal(ended.exam.result.submit_reason, 'timeout')
  assert.equal(ended.exam.status, 'finished')
})
test('personal room submission leaves room running and leaderboard is gated until room closes', async () => {
  const api = createPreviewAdapter(7)
  await api.getExamState('preview-room')
  await api.submitExam('preview-room')
  assert.equal((await api.getExamState('preview-room')).exam.status, 'running')
  await assert.rejects(api.getRoomResults('preview-room',0), /chưa được công bố/)
  const rows = await api.getRoomResults('preview-closed-room',0)
  assert.equal(rows.items.length,19)
  assert.equal(rows.items[0].user_id,7)
})
test('preview state is scoped to identity; disposal and detached snapshots prevent data reuse', async () => {
  const a = createPreviewAdapter(7), b = createPreviewAdapter(8)
  const first = await a.getExamState('preview-practice')
  first.exam.attempt.answer_count = 99
  assert.equal((await a.getExamState('preview-practice')).exam.attempt.answer_count,0)
  await a.saveExamAnswer('preview-practice',1,1)
  assert.equal((await b.getExamState('preview-practice')).exam.attempt.answer_count,0)
  a.dispose()
  await assert.rejects(a.getExamState('preview-practice'), /đã đóng/)
})
test('loader follows pagination, rejects non-advancing cursors and keeps text usable if media fails', async () => {
  const api = createPreviewAdapter(7), all = await loadExam('preview-all',api)
  const noMedia = await loadExam('preview-all',{...api,getExamAsset: async () => { throw new Error('missing media') }})
  assert.equal(noMedia.questions.length,all.questions.length)
  assert.deepEqual(noMedia.assets,{})
  await assert.rejects(loadExam('preview-all',{...api,getExamAnswers: async (...args) => ({...await api.getExamAnswers(...args),items:[],next_after_position:0})}), /đọc tiếp đáp án/)
  await assert.rejects(loadExam('preview-all',{...api,getExamSection: async (...args) => ({...await api.getExamSection(...args),items:[],next_after_position:0})}), /đọc tiếp đề/)
  const many = await api.startPractice({...config,difficulty_quotas:{1:120,2:0,3:0,4:0,5:0}})
  assert.equal((await loadExam(many.id,api)).questions.length,120)
})

test('standalone preview quotas count questions and keep each question material independent', async () => {
  const api = createPreviewAdapter(7)
  const created = await api.startPractice({ exam_format: 'custom', selection_mode: 'by_type', jlpt_level: 'N3', topic_id: null,
    duration_seconds: 1800, type_quotas: [{ question_type: 'reading_short', difficulty: null, quantity: 3 },
      { question_type: 'text_grammar', difficulty: null, quantity: 2 }] })
  const data = await loadExam(created.id, api)
  assert.equal(data.session.exam.question_count, 5)
  assert.deepEqual(data.questions.map(q => q.position), [1, 2, 3, 4, 5])
  assert.equal(data.questions.filter(q => q.question_type === 'reading_short').length, 3)
  assert.equal(data.questions.filter(q => q.question_type === 'text_grammar').length, 2)
  assert.ok(data.questions.every(q => q.instructions && Array.isArray(q.stimuli) && Array.isArray(q.assets)))
  assert.ok(data.questions.every(q => !('questions' in q) && !('position_in_group' in q)))
  const before = structuredClone(data.questions[1].stimuli)
  data.questions[0].stimuli[0].content.blocks.length = 0
  assert.deepEqual(data.questions[1].stimuli, before)
  assert.notDeepEqual((await loadExam(created.id, api)).questions[0].stimuli, data.questions[0].stimuli)
})

test('question loader rejects duplicate positions, gaps, wrong cursors and legacy pages', async () => {
  const source = createPreviewAdapter(7)
  const broken = change => ({ ...source, async getExamSection(...args) { return change(await source.getExamSection(...args)) } })
  await assert.rejects(loadExam('preview-all', broken(page => ({ ...page, items: page.items.map((q, i) => i === 1 ? { ...q, position: page.items[0].position } : q) }))), /Thứ tự câu hỏi/)
  await assert.rejects(loadExam('preview-all', broken(page => ({ ...page, items: page.items.map((q, i) => i === 1 ? { ...q, position: q.position + 1 } : q) }))), /Thứ tự câu hỏi/)
  await assert.rejects(loadExam('preview-all', broken(page => ({ ...page, next_after_position: page.items[0].position }))), /đọc tiếp đề/)
  await assert.rejects(loadExam('preview-all', broken(page => ({ exam_id: page.exam_id, section: page.section, groups: [], next_after_group_position: null }))), /định dạng câu đơn/)
})
test('configuration rejects duplicate rows, out-of-range difficulties and fractional counts', () => {
  const draft = {mode:'by_type',level:'N5',topic:'',minutes:'30',counts:{1:'10'},rows:[{id:1,type:'kanji_reading',difficulty:'6',quantity:'1'}]}
  assert.throws(()=>buildExamConfig(draft),/1 đến 5/)
  assert.throws(()=>buildExamConfig({...draft,format:'jlpt'}),/Chỉ hỗ trợ đề tùy chỉnh/)
  const row = {id:1,type:'kanji_reading',difficulty:'any',quantity:'1'}
  assert.throws(()=>buildExamConfig({...draft,rows:[row,{...row,id:2}]}),/bị trùng/)
  assert.throws(()=>buildExamConfig({...draft,mode:'total',counts:{1:'2.5'}}),/số nguyên/)
  assert.throws(()=>buildExamConfig({...draft,mode:'total',counts:{1:'0'}}),/lớn hơn 0/)
})


test('live recovery restarts the read if an answer changes after the answer page', async () => {
  const source = createPreviewAdapter(7)
  const { id } = await source.startPractice(config)
  let reads = 0
  const api = { ...source, async getExamSection(...args) {
    const section = await source.getExamSection(...args)
    if (++reads === 1) await source.saveExamAnswer(id, 1, 1)
    return section
  } }
  const restored = await loadExam(id, api, false)
  assert.equal(reads, 2)
  assert.deepEqual(restored.answers, { 1: 1 })
  assert.equal(restored.session.exam.attempt.answers_revision, 1)
})

test('live recovery discards a running snapshot if submission completes during the read', async () => {
  const source = createPreviewAdapter(7)
  const { id } = await source.startPractice(config)
  const api = { ...source, async getExamSection(...args) {
    const section = await source.getExamSection(...args)
    await source.submitExam(id)
    return section
  } }
  const restored = await loadExam(id, api, false)
  assert.equal(restored.session.exam.result.submit_reason, 'manual')
  assert.deepEqual(restored.questions, [])
  assert.deepEqual(restored.answers, {})
})
