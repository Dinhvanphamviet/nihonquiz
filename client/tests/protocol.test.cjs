const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')
const ts = require('typescript')

/* Chạy đúng module TypeScript, không cài framework hoặc ghi file build test. */
const modules = new Map()
function load(file) {
  file = path.resolve(file)
  if (modules.has(file)) return modules.get(file).exports
  const module = { exports: {} }
  modules.set(file, module)
  const source = ts.transpileModule(fs.readFileSync(file, 'utf8'), {
    compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 }
  }).outputText
  const localRequire = name => name.startsWith('.') ? load(path.resolve(path.dirname(file), `${name}.ts`)) : require(name)
  new Function('exports', 'require', 'module', source)(module.exports, localRequire, module)
  return module.exports
}
const { FrameDecoder, encodeFrame, parseServerMessage, ProtocolError } = load(path.join(__dirname, '../src/main/network/protocol-codec.ts'))
const cases = JSON.parse(fs.readFileSync(path.join(__dirname, '../../server/tests/protocol_cases.json'), 'utf8'))
const request = (action, payload = cases[action]) => ({ version: 1, type: 'request', request_id: 'r-1', action, payload })
const bytes = value => Buffer.from(JSON.stringify(value))
const parse = value => parseServerMessage(bytes(value))
const response = (action, payload) => ({ version: 1, type: 'response', request_id: 'r-1', action, ok: true, server_time: 100, payload })
const event = (name, payload) => ({ version: 1, type: 'event', event: name, server_time: 100, payload })
const invalid = operation => assert.throws(operation, ProtocolError)

/* Cùng bộ dữ liệu với server: Main/IPC không cho bỏ qua chính sách đăng ký. */
for (const item of JSON.parse(fs.readFileSync(path.join(__dirname, '../../server/tests/registration_password_cases.json'), 'utf8'))) {
  const attempt = () => encodeFrame(request('REGISTER', { username: 'viet', display_name: 'Việt', password: item.password }))
  if (item.valid) {
    assert.doesNotThrow(attempt, item.name)
    assert.doesNotThrow(() => encodeFrame(request('LOGIN', { username: 'viet', password: item.password })), item.name + ' can log in')
  }
  else invalid(attempt)
}
for (const password of ['password', 'oldpass8', 'あいう', ' 123456 ']) {
  assert.doesNotThrow(() => encodeFrame(request('LOGIN', { username: 'viet', password })))
}

const frame = encodeFrame(request('REGISTER'))
assert.equal(frame.readUInt32BE(0), frame.length - 4)
assert.ok(frame.length - 4 > frame.subarray(4).toString('utf8').length)
let decoder = new FrameDecoder()
let frames = []
for (const byte of frame) frames.push(...decoder.feed(Uint8Array.of(byte)))
assert.equal(frames.length, 1)
assert.deepEqual(JSON.parse(frames[0].toString()), request('REGISTER'))
assert.equal(decoder.hasPending, false)
const partialPayload = new FrameDecoder()
assert.equal(partialPayload.feed(frame.subarray(0, -1)).length, 0)
assert.equal(partialPayload.hasPending, true)
invalid(() => partialPayload.finish())
frames = decoder.feed(Buffer.concat([frame, frame, frame.subarray(0, 3)]))
assert.equal(frames.length, 2)
assert.equal(decoder.hasPending, true)
invalid(() => decoder.finish())
invalid(() => decoder.feed(frame))
decoder.reset()
assert.equal(decoder.feed(frame).length, 1)
decoder.finish()
assert.equal(decoder.hasPending, false)

for (const size of [0, 1048577, 0xffffffff]) {
  decoder = new FrameDecoder()
  const header = Buffer.alloc(4); header.writeUInt32BE(size)
  invalid(() => decoder.feed(header))
  invalid(() => decoder.feed(frame))
  decoder.reset()
  assert.equal(decoder.feed(frame).length, 1)
}
const streamed = [], callbackDecoder = new FrameDecoder()
invalid(() => callbackDecoder.feed(Buffer.concat([frame, Buffer.alloc(4), frame]), payload => { streamed.push(payload) }))
assert.deepEqual(streamed, [frame.subarray(4)])
invalid(() => callbackDecoder.feed(frame, () => {}))
callbackDecoder.reset()
let callbacks = 0
assert.deepEqual(callbackDecoder.feed(Buffer.concat([frame, frame]), () => { callbacks++; return false }), [])
assert.equal(callbacks, 1)
callbackDecoder.reset()
invalid(() => callbackDecoder.feed(frame, () => { callbackDecoder.feed(frame) }))
callbackDecoder.reset()
assert.deepEqual(callbackDecoder.feed(frame), [frame.subarray(4)])
const boundary = { ...request('PING'), padding: '' }
boundary.padding = 'x'.repeat(1048576 - bytes(boundary).length)
const maximum = encodeFrame(boundary)
assert.equal(maximum.readUInt32BE(0), 1048576)
assert.equal(new FrameDecoder().feed(maximum)[0].length, 1048576)
boundary.padding += 'x'
invalid(() => encodeFrame(boundary))

for (const [action, payload] of Object.entries(cases)) {
  const encoded = encodeFrame(request(action, payload))
  assert.deepEqual(JSON.parse(encoded.subarray(4).toString()), request(action, payload))
}
for (const bad of [null, true, '1', 0, 1.5, Number.MAX_SAFE_INTEGER + 1]) invalid(() => encodeFrame(request('GET_EXAM', { exam_id: bad })))
invalid(() => encodeFrame(request('GET_EXAM_ANSWERS', { exam_id: 1 })))
invalid(() => encodeFrame(request('GET_EXAM_SECTION', { exam_id: 1, section_position: 1, limit: 101 })))
invalid(() => encodeFrame(request('BANK_UPLOAD_CHUNK', { upload_id: 'u', offset: 0, data_base64: 'YR==' })))
const maximumChunk = Buffer.alloc(49152, 1).toString('base64')
assert.doesNotThrow(() => encodeFrame(request('BANK_UPLOAD_CHUNK', { upload_id: 'u', offset: 0, data_base64: maximumChunk })))
invalid(() => encodeFrame(request('START_PRACTICE', { config: { ...cases.START_PRACTICE.config, duration_seconds: 0 } })))

for(const entry_kind of ['single','group'])invalid(()=>encodeFrame(request('BANK_LIST_QUESTIONS',{entry_kind,limit:1,offset:1})))
for(const entry_kind of [null,undefined,'all','SINGLE','',1,true,[],{},'group\0'])invalid(()=>encodeFrame(request('BANK_LIST_QUESTIONS',{entry_kind})))
assert.doesNotThrow(()=>encodeFrame(request('BANK_LIST_QUESTIONS',{})))

const byTypeConfig = { exam_format: 'custom', selection_mode: 'by_type', topic_id: null, jlpt_level: 'N3',
  duration_seconds: 900, type_quotas: [{ question_type: 'reading_short', difficulty: null, quantity: 1 }] }
for (const bad of [NaN, Infinity, -Infinity]) {
  for (const action of ['CREATE_ROOM', 'START_PRACTICE']) {
    for (const field of ['topic_id', 'jlpt_level']) {
      invalid(() => encodeFrame(request(action, { config: { ...cases.CREATE_ROOM.config, [field]: bad } })))
    }
    invalid(() => encodeFrame(request(action, { config: { ...byTypeConfig,
      type_quotas: [{ ...byTypeConfig.type_quotas[0], difficulty: bad }] } })))
  }
  invalid(() => encodeFrame(request('LIST_QUESTION_TYPES', { jlpt_level: 'N5', topic_id: bad })))
  invalid(() => encodeFrame(request('BANK_LIST_QUESTIONS', { group_difficulty: bad })))
  invalid(() => encodeFrame(request('BANK_CREATE_QUESTION', { entry: { ...cases.BANK_CREATE_QUESTION.entry, difficulty: bad } })))
}
for (const action of ['CREATE_ROOM', 'START_PRACTICE']) {
  const nullableRequest = request(action, { config: structuredClone(byTypeConfig) })
  assert.deepEqual(JSON.parse(encodeFrame(nullableRequest).subarray(4).toString()), nullableRequest)
}
assert.doesNotThrow(() => encodeFrame(request('CREATE_ROOM', { config: { ...cases.CREATE_ROOM.config, topic_id: 1 } })))
invalid(() => encodeFrame(request('LIST_ROOMS', { limit: undefined })))
invalid(() => encodeFrame(request('CREATE_ROOM', { config: { ...cases.CREATE_ROOM.config, topic_id: { toJSON: () => null } } })))
const rewrittenPayload = { ...cases.GET_EXAM, toJSON: () => ({ exam_id: null }) }
invalid(() => encodeFrame(request('GET_EXAM', rewrittenPayload)))
const extendedRequest = { ...request('PING'), future: { number: NaN } }
assert.deepEqual(JSON.parse(encodeFrame(extendedRequest).subarray(4).toString()), JSON.parse(JSON.stringify(extendedRequest)))

const user = { id: 1, username: 'viet', display_name: '日本語', role: 'user' }
const topic = { id: 1, name: '日本語' }
const cfg = cases.CREATE_ROOM.config
const room = { exam_id: 1, room_code: 'JP-102', owner_id: 1, owner_name: 'Việt', status: 'waiting', member_count: 1,
  question_count: 1, duration_seconds: 900, deadline_at: null, exam_format: 'custom', jlpt_level: null, selection_mode: 'total' }
const result = { exam_id: 1, user_id: 1, mode: 'room', room_code: 'JP-102', started_at: 100, submitted_at: 200,
  submit_reason: 'manual', correct_count: 1, question_count: 2 }
const section = { position: 1, section_code: 'custom', duration_seconds: 900, start_offset_seconds: 0 }
const exam = { exam_id: 1, mode: 'practice', status: 'running', config: cfg, question_count: 1, created_at: 100,
  started_at: 100, deadline_at: 1000, closed_at: null, sections: [section], current_section_position: 1,
  attempt: { joined_at: 100, submitted_at: null, submit_reason: null, answer_count: 0, answers_revision: 0 }, result: null }
const runningRoom = { ...exam, mode: 'room' }
const asset = { id: 'asset-v1', kind: 'image', media_type: 'image/png', sha256: 'a'.repeat(64), byte_size: 1 }
const chunk = { asset_id: asset.id, offset: 0, byte_size: 1, data_base64: 'YQ==', eof: true }
const bankGroup = cases.BANK_CREATE_QUESTION.entry
const summary = { id: 1, question_difficulty: 1, difficulty: null, is_active: false, is_referenced: false, eligible_now: false, jlpt_options_valid: null }
const write = { question_id: 1, previous_question_id: null, created_version: false }
const upload = { upload_id: 'upload-1', next_offset: 0, byte_size: 1, expires_at: 220 }
const page = item => ({ items: [item], limit: 20, offset: 0, has_more: false })
// Summary của kho câu đơn giữ độ khó câu và các cờ trạng thái.
for (const action of ['BANK_LIST_QUESTIONS','BANK_SET_QUESTION_ACTIVE']) {
  const wrap = item => action === 'BANK_LIST_QUESTIONS' ? page(item) : {entry:item}
  const check = item => parse(response(action,wrap(item)))
  check(summary)
  check({...summary,difficulty:5,question_difficulty:1})
  check({...summary,question_difficulty:null})
  for(const question_difficulty of [0,6,'1',true])invalid(()=>check({...summary,question_difficulty}))
  invalid(()=>check({...summary,is_active:1}))
}
const reviewQuestion={position:1,jlpt_level:null,question_type:null,prompt:{blocks:[]},target_ref_id:null,
  options:[{position:1,presentation:'number_only',content:null}],correct_option_position:1,instructions:{blocks:[]},stimuli:[],assets:[]}
assert.doesNotThrow(()=>encodeFrame(request('GET_EXAM_SECTION',{exam_id:1,section_position:1,review:true,after_position:0,limit:100})))
assert.doesNotThrow(()=>encodeFrame(request('GET_EXAM_SECTION',{exam_id:1,section_position:1,after_position:0,limit:100})))
invalid(()=>encodeFrame(request('GET_EXAM_SECTION',{exam_id:1,section_position:1,after_group_position:0})))

invalid(()=>encodeFrame(request('GET_EXAM_SECTION',{exam_id:1,section_position:1,review:true,after_group_position:0})))

const responses = {
  HELLO: { protocol_version: 1, max_frame_bytes: 1048576, heartbeat_interval_seconds: 20, idle_timeout_seconds: 60 }, PING: {},
  REGISTER: { user }, LOGIN: { user, session: { resume_token: cases.RESUME_SESSION.resume_token, expires_at: 86500 } },
  RESUME_SESSION: { user, session: { expires_at: 86500 } }, LOGOUT: {}, GET_PROFILE: { user }, UPDATE_PROFILE: { user }, LIST_TOPICS: page(topic),
  LIST_QUESTION_TYPES: page({ question_type: 'reading_short', category: 'reading', selection_unit: 'group', available_count: 1,
    level_1_count: 1, level_2_count: 0, level_3_count: 0, level_4_count: 0, level_5_count: 0, unrated_count: 0 }),
  CREATE_ROOM: { room, config: cfg }, LIST_ROOMS: page(room), JOIN_ROOM: { room }, GET_ROOM: { room, config: cfg },
  LIST_ROOM_MEMBERS: page({ user_id: 1, display_name: 'Việt', is_owner: true, joined_at: 100, submitted_at: null }),
  LEAVE_ROOM: { exam_id: 1 }, START_ROOM: { exam: runningRoom }, CLOSE_ROOM: { exam_id: 1, closed_at: 200 },
  GET_ROOM_RESULTS: { ...page({ ...result, display_name: 'Việt' }), exam_id: 1, question_count: 2 }, START_PRACTICE: { exam },
  LIST_MY_EXAMS: page({ exam_id: 1, mode: 'practice', room_code: null, status: 'running', started_at: 100, deadline_at: 1000, submitted_at: null }),
  GET_EXAM: { exam }, GET_EXAM_ANSWERS: { exam_id: 1, answers_revision: 0, answer_count: 1, items: [{ position: 1, selected_option_position: 1 }], next_after_position: null },
  GET_EXAM_SECTION: { exam_id: 1, section, items: [{position: 1, jlpt_level: null, question_type: null,
    prompt: bankGroup.question.prompt, target_ref_id: null, instructions: bankGroup.instructions, stimuli: [], assets: [asset],
    options: [{ position: 1, presentation: 'number_only', content: null }] }], next_after_position: null },
  GET_ASSET: { exam_id: 1, ...chunk }, UPDATE_ANSWER: { exam_id: 1, position: 1, selected_option_position: 1, answers_revision: 1 },
  CLEAR_ANSWER: { exam_id: 1, position: 1, selected_option_position: null, answers_revision: 1 }, SUBMIT_EXAM: { result }, GET_HISTORY: page(result),
  BANK_LIST_TOPICS: page(topic),
  BANK_GET_TYPE_CATALOG: { items: [{ code: 'reading_short', category: 'reading', position: 1, option_count: 4, levels: ['N5'] }] },
  BANK_LIST_QUESTIONS: page(summary), BANK_GET_QUESTION: { entry: { ...bankGroup, id: 1, is_referenced: false, eligible_now: false, jlpt_options_valid: null,
    question: { ...bankGroup.question, id: 1 }, assets: [asset] } },
  BANK_CREATE_QUESTION: write, BANK_UPDATE_QUESTION: write, BANK_SET_QUESTION_ACTIVE: { entry: summary }, BANK_LIST_ASSETS: page(asset),
  BANK_GET_ASSET_CHUNK: chunk, BANK_UPLOAD_BEGIN: upload, BANK_UPLOAD_CHUNK: upload, BANK_UPLOAD_FINISH: { asset }, BANK_UPLOAD_ABORT: {}
}
assert.deepEqual(Object.keys(responses).sort(), Object.keys(cases).sort())
const flatReview={exam_id:1,section:responses.GET_EXAM_SECTION.section,items:[reviewQuestion],next_after_position:null}
assert.doesNotThrow(()=>parse(response('GET_EXAM_SECTION',flatReview)))
invalid(()=>parse(response('GET_EXAM_SECTION',{...flatReview,items:[{...reviewQuestion,correct_option_position:0}]})))
invalid(()=>parse(response('GET_EXAM_SECTION',{exam_id:1,section,groups:[],next_after_group_position:null})))
invalid(()=>parse(response('GET_EXAM_SECTION',{...flatReview,items:[{...reviewQuestion,position_in_group:1}]})))


for (const [action, payload] of Object.entries(responses)) {
  assert.deepEqual(parse(response(action, payload)), response(action, payload))
  for (const key of Object.keys(payload)) {
    const missing = { ...payload }; delete missing[key]
    invalid(() => parse(response(action, missing)))
  }
}
const events = { ROOM_LIST_UPDATED: {}, ROOM_UPDATED: { exam_id: 1 }, EXAM_STARTED: { exam_id: 1, started_at: 100, deadline_at: 1000 },
  SECTION_CHANGED: { exam_id: 1, section_position: 1, section_started_at: 100, section_deadline_at: 1000 },
  ATTEMPT_UPDATED: { exam_id: 1, answers_revision: 1 }, ATTEMPT_SUBMITTED: { result },
  EXAM_CLOSED: { exam_id: 1, closed_at: 200, reason: 'timeout' }, SESSION_ENDED: { reason: 'replaced' } }
for (const [name, payload] of Object.entries(events)) assert.deepEqual(parse(event(name, payload)), event(name, payload))
assert.equal(parse(event('FUTURE_EVENT', { extra: '日本語' })), null)
const failure = { version: 1, type: 'response', request_id: 'r-1', action: 'FUTURE_ACTION', ok: false, server_time: 100,
  error: { code: 'FUTURE_ERROR', message: 'Request failed', details: {} } }
assert.deepEqual(parse(failure), failure)
invalid(() => parse({ ...failure, payload: {} }))
invalid(() => parse({ ...response('PING', {}), error: failure.error }))
invalid(() => parse({ ...event('ROOM_UPDATED', { exam_id: 1 }), request_id: 'r-1' }))
invalid(() => parse(response('GET_PROFILE', { user: { ...user, role: 'root' } })))
invalid(() => parse(response('RESUME_SESSION', responses.LOGIN)))
invalid(() => parse(response('GET_EXAM', { exam: { ...exam, attempt: { ...exam.attempt, answers_revision: '0' } } })))
invalid(() => parse(response('GET_ASSET', { ...responses.GET_ASSET, data_base64: 'YR==' })))
invalid(() => parse({ ...failure, error: { code: 'ANSWERS_CHANGED', message: 'Changed', details: {} } }))

const waitingRoom = { ...runningRoom, status: 'waiting', started_at: null, deadline_at: null, closed_at: null,
  sections: [], current_section_position: null }
const earlyResult = { ...result, question_count: runningRoom.question_count }
const submittedRoom = { ...runningRoom, attempt: { ...runningRoom.attempt, submitted_at: 200, submit_reason: 'manual' }, result: earlyResult }
const finishedRoom = { ...submittedRoom, status: 'finished', closed_at: 300, current_section_position: null }
const waitingByType = { ...waitingRoom, config: byTypeConfig, question_count: null }
const finishedPractice = { ...finishedRoom, mode: 'practice', result: { ...earlyResult, mode: 'practice', room_code: null } }
const timeoutRoom = { ...finishedRoom, closed_at: 1002,
  attempt: { ...finishedRoom.attempt, submitted_at: 1000, submit_reason: 'timeout' },
  result: { ...earlyResult, submitted_at: 1000, submit_reason: 'timeout' } }
const runningByType = { ...runningRoom, config: byTypeConfig, question_count: 3 }
const extendedExam = { ...runningRoom, future: { enabled: true },
  config: { ...runningRoom.config, difficulty_quotas: { ...runningRoom.config.difficulty_quotas, future: 1.5 } },
  attempt: { ...runningRoom.attempt, future: 1.5 }, sections: [{ ...section, future: 1.5 }] }
const zeroTimestampExam = { ...runningRoom, created_at: 0, started_at: 0, deadline_at: 900,
  attempt: { ...runningRoom.attempt, joined_at: 0 } }
for (const valid of [waitingRoom, waitingByType, runningRoom, submittedRoom, finishedRoom, exam, finishedPractice,
  timeoutRoom, runningByType, extendedExam, zeroTimestampExam]) {
  const message = response('GET_EXAM', { exam: valid })
  assert.deepEqual(parse(message), message)
}
assert.equal(parse(response('GET_EXAM', { exam: submittedRoom })).payload.exam.current_section_position, 1)
const protocolExamples = [...fs.readFileSync(path.join(__dirname, '../../docs/protocol.md'), 'utf8').matchAll(/```json\s*([\s\S]*?)```/g)]
  .flatMap(match => {
    try { const message = JSON.parse(match[1]); return message.action === 'GET_EXAM' && message.ok === true ? [message] : [] }
    catch { return [] }
  })
assert.ok(protocolExamples.length >= 3)
for (const message of protocolExamples) assert.deepEqual(parse(message), message)

const inconsistentExams = [
  ['waiting with started_at', { ...waitingRoom, started_at: 100 }],
  ['waiting with deadline_at', { ...waitingRoom, deadline_at: 1000 }],
  ['waiting with closed_at', { ...waitingRoom, closed_at: 200 }],
  ['waiting with sections', { ...waitingRoom, sections: [section] }],
  ['waiting with current section', { ...waitingRoom, current_section_position: 1 }],
  ['waiting with answers', { ...waitingRoom, attempt: { ...waitingRoom.attempt, answer_count: 1 } }],
  ['waiting with submission', { ...waitingRoom, attempt: submittedRoom.attempt, result: earlyResult }],
  ['waiting total without count', { ...waitingRoom, question_count: null }],
  ['waiting by_type with published count', { ...waitingByType, question_count: 2 }],
  ['total count differs from quotas', { ...runningRoom, question_count: 2 }],
  ['running without started_at', { ...runningRoom, started_at: null }],
  ['running without deadline_at', { ...runningRoom, deadline_at: null }],
  ['running with closed_at', { ...runningRoom, closed_at: 200 }],
  ['running without count', { ...runningRoom, question_count: null }],
  ['running by_type without count', { ...runningByType, question_count: null }],
  ['running without sections', { ...runningRoom, sections: [] }],
  ['running without current section', { ...runningRoom, current_section_position: null }],
  ['running with nonexistent section', { ...runningRoom, current_section_position: 2 }],
  ['started before creation', { ...runningRoom, created_at: 101 }],
  ['deadline differs from duration', { ...runningRoom, deadline_at: 999 }],
  ['deadline addition overflows', { ...runningRoom, config: { ...runningRoom.config, duration_seconds: Number.MAX_SAFE_INTEGER } }],
  ['finished without started_at', { ...finishedRoom, started_at: null }],
  ['finished without deadline_at', { ...finishedRoom, deadline_at: null }],
  ['finished without closed_at', { ...finishedRoom, closed_at: null }],
  ['finished with current section', { ...finishedRoom, current_section_position: 1 }],
  ['closed before start', { ...finishedRoom, closed_at: 99 }],
  ['finished without submission', { ...finishedRoom, attempt: runningRoom.attempt, result: null }],
  ['submitted_at without reason', { ...submittedRoom, attempt: { ...submittedRoom.attempt, submit_reason: null } }],
  ['reason without submitted_at', { ...runningRoom, attempt: { ...runningRoom.attempt, submit_reason: 'manual' } }],
  ['submitted without result', { ...submittedRoom, result: null }],
  ['result without submission', { ...runningRoom, result: earlyResult }],
  ['answer count exceeds total', { ...runningRoom, attempt: { ...runningRoom.attempt, answer_count: 2 } }],
  ['practice submitted while running', { ...submittedRoom, mode: 'practice', result: finishedPractice.result }],
  ['room has practice result', { ...submittedRoom, result: finishedPractice.result }],
  ['submission before start', { ...submittedRoom, attempt: { ...submittedRoom.attempt, submitted_at: 99 },
    result: { ...earlyResult, submitted_at: 99 } }]
]
for (const [field, value] of Object.entries({ exam_id: 2, mode: 'practice', room_code: null, started_at: 99,
  submitted_at: 201, submit_reason: 'timeout', question_count: 2 })) {
  inconsistentExams.push([`result mismatch: ${field}`, { ...submittedRoom, result: { ...earlyResult, [field]: value } }])
}
for (const [label, value] of inconsistentExams) {
  assert.throws(() => parse(response('GET_EXAM', { exam: value })), ProtocolError, label)
}
for (const [action, value] of [['START_ROOM', runningRoom], ['START_PRACTICE', exam]]) {
  const message = response(action, { exam: value })
  assert.deepEqual(parse(message), message)
  invalid(() => parse(response(action, { exam: { ...value, started_at: null } })))
  for (const candidate of [waitingRoom, runningRoom, finishedRoom, exam, finishedPractice, { ...waitingRoom, mode: 'practice' }]) {
    const candidateMessage = response(action, { exam: candidate })
    if (candidate.mode === value.mode && candidate.status === 'running') {
      assert.deepEqual(parse(candidateMessage), candidateMessage)
    } else {
      assert.throws(() => parse(candidateMessage), ProtocolError, `${action} rejects ${candidate.mode}/${candidate.status}`)
    }
  }
  const extended = response(action, { exam: { ...value, future: { enabled: true } }, future: 1.5 })
  assert.deepEqual(parse(extended), extended)
}

for (const action of ['PING', 'LOGOUT', 'BANK_UPLOAD_ABORT']) {
  const extended = response(action, { future: { enabled: true }, server_time: 1.5 })
  assert.deepEqual(parse(extended), extended)
  for (const payload of [null, [], 'text', 1, true]) invalid(() => parse(response(action, payload)))
}
const extendedRoomList = event('ROOM_LIST_UPDATED', { future: { enabled: true }, exam_id: 1.5 })
assert.deepEqual(parse(extendedRoomList), extendedRoomList)
for (const payload of [null, [], 'text', 1, true]) invalid(() => parse(event('ROOM_LIST_UPDATED', payload)))

const rawNumber = (message, field, token) => {
  const json = JSON.stringify(message)
  const changed = json.replace(new RegExp(`("${field}":)-?\\d+(?:\\.\\d+)?(?:[eE][+-]?\\d+)?`), (_, prefix) => prefix + token)
  assert.notEqual(changed, json)
  return Buffer.from(changed)
}
const integerFields = [
  [response('PING', {}), 'version'],
  [response('PING', {}), 'server_time'],
  [event('ROOM_UPDATED', { exam_id: 1 }), 'exam_id'],
  [event('ATTEMPT_UPDATED', { exam_id: 1, answers_revision: 1 }), 'answers_revision'],
  [event('SECTION_CHANGED', events.SECTION_CHANGED), 'section_position'],
  [response('HELLO', responses.HELLO), 'protocol_version'],
  [response('GET_EXAM', responses.GET_EXAM), 'created_at'],
  [response('GET_EXAM', responses.GET_EXAM), 'duration_seconds'],
  [response('LIST_TOPICS', responses.LIST_TOPICS), 'id'],
  [response('GET_EXAM_ANSWERS', responses.GET_EXAM_ANSWERS), 'position'],
  [response('GET_ASSET', responses.GET_ASSET), 'offset'],
  [response('BANK_GET_QUESTION', responses.BANK_GET_QUESTION), 'correct_option_position'],
  [response('BANK_UPLOAD_BEGIN', responses.BANK_UPLOAD_BEGIN), 'byte_size'],
  [{ ...failure, error: { code: 'ANSWERS_CHANGED', message: 'Changed', details: { answers_revision: 1 } } }, 'answers_revision']
]
for (const token of ['1.0000000000000001', '0.99999999999999999', '1e-400', '1.0', '1e0', '1e+0', '1E0',
  '9007199254740990.999999999999999999', '9007199254740992', '9007199254740993']) {
  for (const [message, field] of integerFields) invalid(() => parseServerMessage(rawNumber(message, field, token)))
}
assert.equal(parse({ ...response('PING', {}), server_time: Number.MAX_SAFE_INTEGER }).server_time, Number.MAX_SAFE_INTEGER)
assert.equal(parse(event('ROOM_UPDATED', { exam_id: Number.MAX_SAFE_INTEGER })).payload.exam_id, Number.MAX_SAFE_INTEGER)
assert.equal(parse(event('ATTEMPT_UPDATED', { exam_id: 1, answers_revision: 0 })).payload.answers_revision, 0)
const escapedTimestamp = rawNumber(response('PING', {}), 'server_time', '1.0000000000000001').toString().replace('"server_time"', '"\\u0073erver_time"')
invalid(() => parseServerMessage(Buffer.from(escapedTimestamp)))
for (const message of [
  response('PING', { future: { server_time: 1.5 } }),
  event('ROOM_LIST_UPDATED', { future: [{ exam_id: 1.5 }, 1.5] }),
  { ...response('REGISTER', { user }), future: { version: 1.5 } },
  event('FUTURE_EVENT', { server_time: 1.5 })
]) {
  const json = JSON.stringify(message).replace('1.5', '1.0000000000000001')
  const parsed = parseServerMessage(Buffer.from(json))
  assert.deepEqual(parsed, message.event === 'FUTURE_EVENT' ? null : JSON.parse(json))
}
for (const json of [
  '{"version":1,"type":"event","event":"ROOM_LIST_UPDATED","server_time":100,"payload":{"future":[1.5,{"id":1e0},[1e-400],0.99999999999999999]}}',
  '{"version":1,"type":"response","request_id":"r-1","action":"PING","ok":true,"server_time":100,"payload":{"__proto__":1.0000000000000001,"future":{"constructor":1e-400,"server_time":1.0}}}',
  '{"version":1,"type":"response","request_id":"r-1","action":"PING","ok":true,"server_time":100,"payload":{"version":1.0}}'
]) assert.deepEqual(parseServerMessage(Buffer.from(json)), JSON.parse(json))

for (const raw of [
  '[]', '{} trailing', '\ufeff{}',
  '{"version":1,"version":1}', '{"future":{"a":1,"\\u0061":2}}',
  '{"future":"\\ud800"}', '{"future":"\\udc00"}', '{"future":"\\u0000"}',
  '{"future":1e400}'
]) invalid(() => parseServerMessage(Buffer.from(raw)))
invalid(() => parseServerMessage(Buffer.concat([bytes(response('PING', {})), Buffer.from([0])])))
invalid(() => parseServerMessage(Buffer.from([0xc0, 0xaf])))
invalid(() => parseServerMessage(bytes(request('PING'))))
assert.deepEqual(parse({ ...response('REGISTER', { user }), future: { safe: true } }).payload, { user })

/* Tùy chọn: đọc JSON do binary C --emit-messages sinh để kiểm tra hai phía thực tế. */
if (process.argv[2]) {
  const lines = fs.readFileSync(process.argv[2], 'utf8').trim().split(/\r?\n/)
  const messages = lines.map(line => parseServerMessage(Buffer.from(line)))
  assert.equal(messages.filter(m => m.type === 'event').length, Object.keys(events).length)
  assert.equal(messages.filter(m => m.type === 'response').length, 4)
  console.log('T03 C → TypeScript response/event interoperability OK')
}
if (process.argv[3]) fs.writeFileSync(process.argv[3], Buffer.concat(Object.entries(cases).map(([action, payload]) => encodeFrame(request(action, payload)))))
console.log('T03 client protocol: framing, 42 request/response schemas, strict JSON and events OK')

// Trình độ N vẫn lọc câu; nhánh tạo đề theo khuôn JLPT đã được bỏ.
for (const action of ['CREATE_ROOM','START_PRACTICE']) {
  const config = {...cases.CREATE_ROOM.config,exam_format:'jlpt',jlpt_level:'N3'}
  delete config.duration_seconds
  invalid(() => encodeFrame(request(action,{config})))
}
