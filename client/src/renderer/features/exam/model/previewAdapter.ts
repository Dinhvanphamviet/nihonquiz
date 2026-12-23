import type { AssetMetadata, AvailableQuestionType, ContentNode, ExamGroup, ExamState, JlptLevel, QuestionTypeCode, Result, RoomResult, Section } from '@shared/models'
import type { ExamConfigInput } from '@shared/protocol'
import type { ExamSession, ExamUiAdapter, JlptRoomTemplate } from './types'
import { MOCK_TOPICS, MOCK_TYPE_CATALOG, MOCK_JLPT_SECTIONS } from './previewCatalog'
import { SCENARIO_ASSETS, SCENARIO_ASSET_PATHS } from './previewAssets'
import { createTypeSample, text } from './previewSamples'

const categoryForTopic = ['vocabulary', 'grammar', 'reading', 'listening']
const sectionCategories: Record<string, string[]> = { custom: categoryForTopic, vocabulary: ['vocabulary'], grammar_reading: ['grammar', 'reading'], knowledge_reading: ['vocabulary', 'grammar', 'reading'], listening: ['listening'] }
const clone = <T,>(value: T): T => structuredClone(value)
const failure = (message: string, code: string = 'PREVIEW_ERROR') => Object.assign(new Error(message), { code })
export const isPreviewExam = (id: string) => /^preview-[a-z0-9-]+$/.test(id)
interface Paper { state: ExamState; groups: Map<number, ExamGroup[]>; answers: Record<number, number>; solutions: Record<number, number>; room: string | null }

/** Dữ liệu giao diện tạm theo người dùng. Dữ liệu này tách khỏi DesktopAPI, bộ lưu trữ, server và ID bài thật. */
export function createPreviewAdapter(userId: number, clock = () => Math.floor(Date.now() / 1000)): ExamUiAdapter {
  const papers = new Map<string, Paper>()
  let sequence = 0, disposed = false
  function assertActive() { if (disposed) throw failure('Phiên xem thử đã đóng. Vui lòng mở lại.', 'PREVIEW_CLOSED') }
  function makeGroup(type: QuestionTypeCode, group: number, start: number): { group: ExamGroup; solutions: Record<number, number> } {
    const sample = createTypeSample(type, group), solutions: Record<number, number> = {}
    const single = type === 'reading_short' || (type.startsWith('listening_') && type !== 'listening_integrated')
    const questions = (single ? sample.questions.slice(0, 1) : sample.questions).map((item, index) => {
      const position = start + index
      solutions[position] = item.correct
      return { position, position_in_group: index + 1, jlpt_level: 'N3' as JlptLevel, question_type: type, prompt: clone(item.prompt), target_ref_id: item.target,
        options: item.options.map((label, i) => type === 'listening_quick'
          ? { position: i + 1, presentation: 'number_only' as const, content: null }
          : { position: i + 1, presentation: 'content' as const, content: text(label) }) }
    })
    const content = [...sample.stimuli.flatMap(s => s.content.blocks), ...questions.flatMap(q => q.prompt.blocks)]
    const ids = new Set<string>()
    function visit(nodes: ContentNode[]) { for (const node of nodes) { if (node.type === 'image' || node.type === 'audio') ids.add(node.asset_version_id); if ('children' in node) visit(node.children) } }
    visit(content)
    return { group: { group_position: group, instructions: text(sample.instruction), stimuli: clone(sample.stimuli), questions, assets: SCENARIO_ASSETS.filter(a => ids.has(a.id)) }, solutions }
  }
  function template(level: JlptLevel): JlptRoomTemplate {
    const sections = MOCK_JLPT_SECTIONS.filter(s => s.jlpt_level === level).map(section => ({ ...section,
      question_count: MOCK_TYPE_CATALOG.filter(t => t.levels.includes(level) && sectionCategories[section.section_code].includes(t.category))
        .reduce((n, t) => n + makeGroup(t.code, 1, 1).group.questions.length * 2, 0) }))
    const count = sections.reduce((n, s) => n + s.question_count, 0)
    return { jlpt_level: level, question_count: count, duration_seconds: sections.reduce((n, s) => n + s.duration_seconds, 0), difficulty_quotas: { 1: count, 2: 0, 3: 0, 4: 0, 5: 0 }, sections }
  }
  function create(id: string, config: ExamConfigInput, allTypes = false): Paper {
    const start = clock(), room = id.includes('room') ? 'UI-021' : null
    const normalized = config.exam_format === 'jlpt' ? { ...config, duration_seconds: template(config.jlpt_level).duration_seconds } : config
    let offset = 0
    const sections: Section[] = config.exam_format === 'jlpt' ? template(config.jlpt_level).sections.map(s => { const item = { position: s.position, section_code: s.section_code, start_offset_seconds: offset, duration_seconds: s.duration_seconds }; offset += s.duration_seconds; return item })
      : [{ position: 1, section_code: 'custom', duration_seconds: normalized.duration_seconds, start_offset_seconds: 0 }]
    const groups = new Map<number, ExamGroup[]>(), solutions: Record<number, number> = {}
    let position = 1, groupPosition = 1
    const add = (type: QuestionTypeCode, section: number) => { const item = makeGroup(type, groupPosition++, position); item.group.questions.forEach(q => { q.jlpt_level = config.jlpt_level }); position += item.group.questions.length; Object.assign(solutions, item.solutions); groups.set(section, [...(groups.get(section) ?? []), item.group]) }
    const available = MOCK_TYPE_CATALOG.filter(t => allTypes || t.levels.includes(config.jlpt_level ?? 'N5'))
      .filter(t => allTypes || config.topic_id === null || t.category === categoryForTopic[config.topic_id - 1])
    if (!available.length) throw failure('Bản mẫu chưa có câu hỏi cho lựa chọn này.')
    if (allTypes) available.forEach(t => add(t.code, 1))
    else if (config.exam_format === 'jlpt') for (const section of sections) {
      available.filter(t => sectionCategories[section.section_code].includes(t.category)).forEach(t => { add(t.code, section.position); add(t.code, section.position) })
    } else if (config.selection_mode === 'by_type') for (const quota of config.type_quotas) {
      const type = available.find(t => t.code === quota.question_type)
      if (!type) throw failure('Dạng câu không phù hợp với trình độ và chủ đề đã chọn.')
      if (quota.quantity > 100) throw failure('Bản mẫu hỗ trợ tối đa 100 đơn vị mỗi dạng.')
      for (let n = 0; n < quota.quantity; n++) add(type.code, 1)
    } else {
      const count = Object.values(config.difficulty_quotas).reduce((n, v) => n + v, 0)
      if (!Number.isSafeInteger(count) || count < 1 || count > 200) throw failure('Bản mẫu hỗ trợ từ 1 đến 200 câu.')
      let n = 0
      while (position <= count) {
        const type = available[n++ % available.length]
        if (makeGroup(type.code, 1, 1).group.questions.length <= count - position + 1) add(type.code, 1)
        else {
          const single = available.find(t => makeGroup(t.code, 1, 1).group.questions.length === 1)
          if (!single) throw failure('Số câu chưa khớp trọn nhóm trong bản mẫu. Hãy chọn theo dạng bài.')
          add(single.code, 1)
        }
      }
    }
    const state: ExamState = { exam_id: 900000 + ++sequence, mode: room ? 'room' : 'practice', status: 'running', config: normalized,
      question_count: position - 1, created_at: start, started_at: start, deadline_at: start + normalized.duration_seconds, closed_at: null,
      sections, current_section_position: 1, attempt: { joined_at: start, submitted_at: null, submit_reason: null, answer_count: 0, answers_revision: 0 }, result: null }
    const paper = { state, groups, answers: {}, solutions, room }
    papers.set(id, paper)
    return paper
  }
  function finish(paper: Paper, reason: Result['submit_reason']) {
    if (paper.state.result) return
    const now = Math.min(clock(), paper.state.deadline_at ?? clock())
    paper.state.attempt.submitted_at = now; paper.state.attempt.submit_reason = reason
    paper.state.result = { exam_id: paper.state.exam_id, user_id: userId, mode: paper.state.mode, room_code: paper.room,
      started_at: paper.state.started_at!, submitted_at: now, submit_reason: reason, question_count: paper.state.question_count!,
      correct_count: Object.entries(paper.answers).filter(([p, answer]) => answer === paper.solutions[Number(p)]).length }
    if (!paper.room || reason !== 'manual') { paper.state.status = 'finished'; paper.state.closed_at = now; paper.state.current_section_position = null }
  }
  function get(id: string): Paper {
    assertActive()
    if (!isPreviewExam(id)) throw failure('Mã bài xem thử không hợp lệ.')
    if (id === 'preview-error') throw failure('Không tải được bài xem thử. Hãy quay lại danh sách mẫu để mở bài khác.')
    let paper = papers.get(id)
    if (!paper) {
      const config: ExamConfigInput = id === 'preview-sections' ? { exam_format: 'jlpt', selection_mode: 'total', jlpt_level: 'N5', topic_id: null, difficulty_quotas: { 1: 20, 2: 0, 3: 0, 4: 0, 5: 0 } }
        : { exam_format: 'custom', selection_mode: 'total', jlpt_level: 'N3', topic_id: null, duration_seconds: 1800, difficulty_quotas: { 1: 10, 2: 0, 3: 0, 4: 0, 5: 0 } }
      paper = create(id, config, id === 'preview-all')
      if (id === 'preview-waiting-room') { paper.state.status = 'waiting'; paper.state.started_at = null; paper.state.deadline_at = null; paper.state.current_section_position = null }
      if (id === 'preview-empty') { paper.groups.clear(); paper.state.question_count = 0 }
      if (id.includes('result') || id === 'preview-closed-room') {
        const entries = Object.entries(paper.solutions)
        entries.slice(0, -2).forEach(([key, answer], i) => { paper!.answers[Number(key)] = i % 3 ? answer : answer % 4 + 1 })
        paper.state.attempt.answer_count = Object.keys(paper.answers).length
        finish(paper, id.includes('timeout') ? 'timeout' : 'manual')
        if (id.includes('closed')) { paper.state.status = 'finished'; paper.state.closed_at = clock() }
      }
    }
    if (paper.state.status === 'running' && clock() >= paper.state.deadline_at!) finish(paper, 'timeout')
    else if (paper.state.status === 'running') paper.state.current_section_position = paper.state.sections.find(s => clock() < paper!.state.started_at! + s.start_offset_seconds + s.duration_seconds)?.position ?? null
    return paper
  }
  const session = (paper: Paper): ExamSession => clone({ exam: paper.state, server_time: clock(), room_code: paper.room })
  return {
    async getRoomCreationCatalog() { assertActive(); return clone({ topics: MOCK_TOPICS }) },
    async getAvailableRoomTypes(level, topicId) { assertActive(); return MOCK_TYPE_CATALOG.filter(t => t.levels.includes(level) && (topicId === null || t.category === categoryForTopic[topicId - 1])).map(t => ({ question_type: t.code, category: t.category, selection_unit: t.selection_unit, available_count: 100, level_1_count: 20, level_2_count: 20, level_3_count: 20, level_4_count: 20, level_5_count: 20, unrated_count: 0 } satisfies AvailableQuestionType)) },
    async startPractice(config) { assertActive(); if (config.exam_format !== 'custom') throw failure('Chỉ hỗ trợ đề tùy chỉnh.'); const id = 'preview-practice-' + (sequence + 1); return { id, session: session(create(id, config)) } },
    async getExamState(id) { return session(get(id)) },
    async getExamAnswers(id, revision, after = 0) { const p = get(id); if (revision !== p.state.attempt.answers_revision) throw failure('Đáp án đã thay đổi. Hãy tải lại bài.', 'ANSWERS_CHANGED'); const items = Object.entries(p.answers).map(([position, selected]) => ({ position: Number(position), selected_option_position: selected })).filter(a => a.position > after).sort((a, b) => a.position - b.position); return { exam_id: p.state.exam_id, answers_revision: revision, answer_count: p.state.attempt.answer_count, items: items.slice(0, 100), next_after_position: items.length > 100 ? items[99].position : null } },
    async getExamSection(id, section, after = 0) { const p = get(id); const s = p.state.sections.find(s => s.position === section); if (!s || section !== p.state.current_section_position) throw failure('Phần thi đã thay đổi.', 'SECTION_CHANGED'); const groups = (p.groups.get(section) ?? []).filter(g => g.group_position > after); return clone({ exam_id: p.state.exam_id, section: s, groups: groups.slice(0, 20), next_after_group_position: groups.length > 20 ? groups[19].group_position : null }) },
    async getExamAsset(id, assetId) { get(id); const metadata = SCENARIO_ASSETS.find(a => a.id === assetId); if (!metadata) throw failure('Không có tệp minh họa.'); return { metadata: clone(metadata), url: SCENARIO_ASSET_PATHS[assetId] } },
    async saveExamAnswer(id, position, selected) { const p = get(id); if (p.state.status !== 'running' || p.state.result) throw failure('Bài làm đã kết thúc.'); const question = (p.groups.get(p.state.current_section_position!) ?? []).flatMap(g => g.questions).find(q => q.position === position); if (!question || (selected !== null && !question.options.some(o => o.position === selected))) throw failure('Lựa chọn không hợp lệ.'); if (selected === null) delete p.answers[position]; else p.answers[position] = selected; p.state.attempt.answer_count = Object.keys(p.answers).length; return { answers_revision: ++p.state.attempt.answers_revision } },
    async submitExam(id) { const p = get(id); if (p.state.status === 'waiting') throw failure('Bài thi chưa bắt đầu.'); finish(p, 'manual'); return clone(p.state.result!) },
    async getRoomDetails(id) { const p = get(id); return { room: { exam_id: p.state.exam_id, room_code: p.room ?? 'UI-021', owner_id: userId, owner_name: 'Bạn', status: p.state.status, member_count: 19, question_count: p.state.question_count, duration_seconds: p.state.config.duration_seconds, deadline_at: p.state.deadline_at, exam_format: p.state.config.exam_format, jlpt_level: p.state.config.jlpt_level, selection_mode: p.state.config.selection_mode } } },
    async getRoomResults(id, offset) { const p = get(id); if (p.state.status !== 'finished') throw failure('Kết quả toàn phòng chưa được công bố.'); const base = p.state.result!; const rows: RoomResult[] = Array.from({ length: 19 }, (_, i) => ({ ...base, user_id: i === 0 ? userId : userId + i + 100, mode: 'room', room_code: p.room ?? 'UI-021', display_name: i === 0 ? 'Bạn' : 'Thành viên ' + String(i + 1).padStart(2, '0'), correct_count: i === 0 ? base.correct_count : Math.max(0, base.question_count - i % 9) })); return { items: rows.slice(offset, offset + 100), limit: 100, offset, has_more: offset + 100 < rows.length } },
    subscribeRoomChanges() { return () => {} },
    dispose() { papers.clear(); disposed = true },
  }
}
