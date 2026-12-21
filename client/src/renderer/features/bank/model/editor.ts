import type { BankGroupInput, BankGroupDetail, BankQuestionInput, ContentDocument, ContentNode } from '@shared/models'
export const emptyDocument = (): ContentDocument => ({ blocks: [] })
export const textDocument = (text = ''): ContentDocument => ({ blocks: [{ type: 'text', text }] })
export const newQuestion = (topic = 0): BankQuestionInput => ({ position: 1, topic_id: topic, difficulty: 1,
  jlpt_level: null, question_type: null, prompt: textDocument(), target_ref_id: null,
  correct_option_position: 1, is_active: true,
  options: [1, 2].map(position => ({ position, presentation: 'content' as const, content: textDocument() })) })
export const newGroup = (topic = 0): BankGroupInput => ({ instructions: emptyDocument(), transcript: null,
  difficulty: null, is_active: false, stimuli: [], questions: [newQuestion(topic)] })
/** Only legacy stimuli are normalized on read → edit. Keep IDs in document nodes and other positions. */
export function prepareGroupEdit(detail: BankGroupDetail): BankGroupInput {
  return structuredClone({ instructions: detail.instructions, transcript: detail.transcript, difficulty: detail.difficulty,
    is_active: detail.is_active, stimuli: [...detail.stimuli].sort((a, b) => a.position - b.position).map((item, index) => ({ ...item, position: index + 1 })),
    questions: detail.questions.map(({ id: _id, ...question }) => question) })
}
export function reorder<T>(items: T[], from: number, to: number): T[] {
  const copy = [...items]
  if (to < 0 || to >= copy.length) return copy
  const [item] = copy.splice(from, 1); copy.splice(to, 0, item); return copy
}
export function referenceIds(documents: ContentDocument[]): string[] {
  const stack: ContentNode[] = documents.flatMap(document => document.blocks), ids: string[] = []
  while (stack.length) { const node = stack.pop()!; if ('id' in node) ids.push(node.id); if ('children' in node) stack.push(...node.children) }
  return ids
}
export const uploadMime = (file: { name: string; type: string }): string => file.type || ({
  png: 'image/png', jpg: 'image/jpeg', jpeg: 'image/jpeg', gif: 'image/gif', webp: 'image/webp',
  wav: 'audio/wav', mp3: 'audio/mpeg', ogg: 'audio/ogg', opus: 'audio/ogg', flac: 'audio/flac',
} as Record<string, string>)[file.name.split('.').pop()?.toLowerCase() ?? ''] || ''

/** Form hints only; Main and server validate the full authoritative contract. */
export function validEditorInput(group: BankGroupInput): boolean {
  return group.stimuli.every((item,index)=>item.position===index+1) && group.questions.every((question,index)=>
    question.position===index+1 && Number.isSafeInteger(question.topic_id) && question.topic_id>0
    && question.options.length>0 && question.options.every((option,index)=>option.position===index+1)
    && question.options.some(option=>option.position===question.correct_option_position))
}

export const typeLabels: Record<string,string> = {
  kanji_reading: 'Đọc kanji',
  orthography: 'Chọn cách viết',
  word_formation: 'Cấu tạo từ',
  contextual_expression: 'Chọn từ theo ngữ cảnh',
  paraphrase: 'Chọn cách diễn đạt tương đương',
  usage: 'Chọn cách dùng từ',
  grammar_form: 'Chọn mẫu ngữ pháp',
  sentence_composition: 'Sắp xếp câu, chọn mảnh tại ★',
  text_grammar: 'Ngữ pháp trong văn bản',
  reading_short: 'Đoạn ngắn',
  reading_medium: 'Đoạn vừa',
  reading_long: 'Đoạn dài',
  reading_integrated: 'Tổng hợp nhiều văn bản',
  reading_thematic: 'Hiểu chủ đề hoặc luận điểm',
  reading_information: 'Tra cứu thông tin',
  listening_task: 'Hiểu nhiệm vụ',
  listening_points: 'Nắm điểm chính',
  listening_outline: 'Hiểu khái quát',
  listening_utterance: 'Chọn lời nói theo tình huống',
  listening_quick: 'Phản hồi nhanh',
  listening_integrated: 'Hiểu tổng hợp',
}

export { bankEntryLabel } from './classification'
/** Show existing shared content instead of silently hiding it in a compact editor. */
export const hasSharedContent = (group:BankGroupInput) => group.difficulty!==null || group.instructions.blocks.length>0
  || group.transcript!==null || group.stimuli.length>0
/** Complex documents stay in the full editor; never flatten rich content into plain text. */
export function plainTextContent(document:ContentDocument):string|null {
  return document.blocks.length===1 && document.blocks[0].type==='text' ? document.blocks[0].text : null
}
