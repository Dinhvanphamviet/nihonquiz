import type { ContentTool } from '../contentEditor'
import { ManagedTextInput } from './managedTextInput'
import { MediaAttachmentField } from '../mediaAttachmentField'
import { EditorSelect } from '../editorSelect'
import { documentMedia } from '../../model/documentMedia'
import { referenceChoices } from '../../model/authoring'
import { FieldFeedback } from './feedback'
import type { QuestionEditorProps } from './types'

export function QuestionPrompt(props: QuestionEditorProps & { heading?: string; tools?: readonly ContentTool[]; showTarget?: boolean }) {
  const { group, index, issues, onChange, onPick, policy, heading = 'Nội dung câu hỏi', tools = ['marked_text'], showTarget = true } = props
  const q = group.questions[index], prefix = `q-${index}`, media = documentMedia(q.prompt)
  const hasAudio = policy.promptAudio || media.some(item => item.node.type === 'audio')
  const hasImage = policy.promptImage || media.some(item => item.node.type === 'image')
  const refs = referenceChoices(group, q).filter((ref, index, all) => all.findIndex(other => other.value === ref.value) === index)
  const setPrompt = (prompt: typeof q.prompt) => {
    const next = { ...q, prompt }, choices = referenceChoices(group, next)
    onChange({ ...next, ...(q.target_ref_id && choices.some(ref => ref.value === q.target_ref_id) ? {} : { target_ref_id: choices.length === 1 ? choices[0].value : null }) })
  }
  const textFirst = policy.family === 'reading'
  const textControl = <ManagedTextInput rows={policy.promptAudio ? 2 : 3} mark={tools.includes('marked_text')} label={`Câu ${index + 1}`} value={q.prompt} onPick={onPick} onChange={setPrompt} />
  return <section id={`${prefix}-prompt`} tabIndex={-1} className="space-y-4 border-t pt-5" aria-label="Soạn câu hỏi">
    <h3 className="font-semibold">{heading}</h3>
    {textFirst && textControl}
    {hasAudio && <MediaAttachmentField kind="audio" label={`${group.questions.length === 1 ? 'Âm thanh' : 'Âm thanh riêng'} câu ${index + 1}`} addLabel="Thêm âm thanh cho câu" value={q.prompt} onChange={setPrompt} onPick={onPick} />}
    {hasImage && <MediaAttachmentField kind="image" label={`${policy.variant === 'picture' ? 'Tranh tình huống' : 'Ảnh'} câu ${index + 1}`} optional={textFirst} addLabel={policy.variant === 'picture' ? 'Thêm tranh tình huống' : 'Thêm ảnh cho câu'} value={q.prompt} onChange={setPrompt} onPick={onPick} />}
    {!textFirst && textControl}
    <FieldFeedback issues={issues} field={`${prefix}-prompt`} />
    {showTarget && (refs.length > 0 || q.target_ref_id || policy.family === 'cloze') && <EditorSelect id={`${prefix}-target`} label={policy.family === 'cloze' ? `Ô trống của câu ${index + 1}` : `Vị trí được hỏi câu ${index + 1}`} value={q.target_ref_id ? `ref:${q.target_ref_id}` : 'none'} invalid={issues.some(issue => issue.field === `${prefix}-target`)} options={[{ value: 'none', label: 'Không dùng' }, ...refs.map(ref => ({ ...ref, value: `ref:${ref.value}` })), ...(q.target_ref_id && !refs.some(ref => ref.value === q.target_ref_id) ? [{ value: `ref:${q.target_ref_id}`, label: 'Vị trí cũ không còn tồn tại — chọn lại' }] : [])]} onChange={value => onChange({ ...q, target_ref_id: value === 'none' ? null : value.slice(4) })} />}
    <FieldFeedback issues={issues} field={`${prefix}-target`} />
  </section>
}
