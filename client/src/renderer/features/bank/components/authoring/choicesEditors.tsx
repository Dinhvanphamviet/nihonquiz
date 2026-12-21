import { useBankConfirm } from '../bankConfirm'
import { Button } from '@/components/ui/button'
import { ManagedTextInput } from './managedTextInput'
import { MediaAttachmentField } from '../mediaAttachmentField'
import { documentMedia } from '../../model/documentMedia'
import { applyOptionTemplate } from '../../model/authoringOptions'
import { textDocument } from '../../model/editor'
import { prepareTextQuestion } from '../../model/simpleText'
import { FieldFeedback } from './feedback'
import type { QuestionEditorProps } from './types'

type ChoicesProps = QuestionEditorProps & { preferred?: 'content' | 'number_only'; images?: boolean; heading?: string }
function ChoiceList({ group, index, onChange, onPick, type, policy, issues, preferred = 'content', images = false, heading = 'Lựa chọn và đáp án đúng' }: ChoicesProps) {
  const confirm = useBankConfirm()
  const expected = type?.option_count, q = prepareTextQuestion(group.questions[index], preferred === 'content' ? expected : undefined)
  const textFirst = policy.family === 'reading'
  const numbered = q.options.every(option => option.presentation === 'number_only')
  const mismatch = expected && (q.options.length !== expected || (preferred === 'number_only' && q.options.some(option => option.presentation !== 'number_only')))
  async function useTemplate() {
    if (!expected || !await confirm(`Dùng ${expected} lựa chọn${preferred === 'number_only' ? ' chỉ hiện số' : ''}? Nội dung bị thay đổi hoặc lựa chọn dư sẽ được bỏ.`)) return
    onChange(applyOptionTemplate(q, expected, preferred))
  }
  return <section id={`q-${index}-options`} tabIndex={-1} className="space-y-3 border-t pt-5" aria-label={`Đáp án câu ${index + 1}`}>
    <div className="flex flex-wrap items-center justify-between gap-2"><h3 className="font-semibold">{heading}</h3><span className="text-xs text-muted-foreground">Chọn một đáp án đúng</span></div>
    <FieldFeedback issues={issues} field={`q-${index}-options`} />
    {mismatch && <div className="rounded-lg bg-secondary p-3 text-sm"><p>Nội dung cũ được giữ nguyên. Mẫu này dùng {expected} lựa chọn{preferred === 'number_only' ? ' chỉ hiện số, được đọc trong âm thanh' : ''}.</p><Button type="button" size="sm" variant="outline" className="mt-2" onClick={useTemplate}>Dùng mẫu {expected} lựa chọn</Button></div>}
    <div className={numbered ? 'grid grid-cols-2 gap-3 sm:grid-cols-4' : 'space-y-2'}>{q.options.map((option, j) => {
      const imageField = option.presentation === 'content' && (images || documentMedia(option.content).some(item => item.node.type === 'image'))
      const audioField = option.presentation === 'content' && documentMedia(option.content).some(item => item.node.type === 'audio')
      const setContent = (content: typeof option.content) => { if (content) onChange({ ...q, options: q.options.map((old, i) => i === j ? { position: old.position, presentation: 'content', content: content.blocks.length ? content : textDocument() } : old) }) }
      const textControl = option.presentation === 'content' && <ManagedTextInput rows={1} label={`Câu ${index + 1} lựa chọn ${j + 1}`} value={option.content} onChange={setContent} onPick={onPick} />
      return <div key={j} id={`q-${index}-option-${j}`} tabIndex={-1} className={`space-y-3 rounded-xl border p-3 ${q.correct_option_position === option.position ? 'border-primary/40 bg-primary/5' : 'bg-white'}`}>
        <div className="flex flex-wrap items-center justify-between gap-2"><label className="flex cursor-pointer items-center gap-2 text-sm font-medium"><input type="radio" name={`correct-${index}`} aria-label={`Câu ${index + 1} đáp án đúng ${option.position}`} checked={q.correct_option_position === option.position} onChange={() => onChange({ ...q, correct_option_position: option.position })} />{numbered ? option.position : `Lựa chọn ${option.position}`}{!numbered && q.correct_option_position === option.position && <span className="text-xs text-primary">Đáp án đúng</span>}</label></div>
        {option.presentation === 'content' ? <>
          {textFirst && textControl}
          {imageField && <MediaAttachmentField kind="image" optional={textFirst} label={`Ảnh lựa chọn ${j + 1} câu ${index + 1}`} addLabel={`Thêm ảnh lựa chọn ${j + 1}`} value={option.content} onChange={setContent} onPick={onPick} />}
          {audioField && <MediaAttachmentField kind="audio" label={`Âm thanh lựa chọn ${j + 1} câu ${index + 1}`} value={option.content} onChange={setContent} onPick={onPick} />}
          {!textFirst && textControl}
        </> : null}
        <FieldFeedback issues={issues} field={`q-${index}-option-${j}`} />
        {policy.variant === 'custom' && <label className="flex items-center gap-2 text-xs text-muted-foreground"><input type="checkbox" checked={option.presentation === 'number_only'} onChange={async event => {
          const checked = event.target.checked
          if (checked && option.presentation === 'content' && !await confirm('Chuyển sang chỉ hiện số sẽ bỏ nội dung lựa chọn này. Tiếp tục?')) return
          onChange({ ...q, options: q.options.map((old, i) => i !== j ? old : checked ? { position: old.position, presentation: 'number_only', content: null } : { position: old.position, presentation: 'content', content: textDocument() }) })
        }} />Chỉ hiển thị số</label>}
      </div>
    })}</div>
    {(!expected || q.options.length < expected) && <Button type="button" size="sm" variant="outline" onClick={() => onChange({ ...q, options: [...q.options, preferred === 'number_only' ? { position: q.options.length + 1, presentation: 'number_only', content: null } : { position: q.options.length + 1, presentation: 'content', content: textDocument() }] })}>Thêm lựa chọn</Button>}
  </section>
}
export function TextChoicesEditor(props: ChoicesProps) { return <ChoiceList {...props} /> }
export function ImageChoicesEditor(props: ChoicesProps) { return <ChoiceList {...props} images /> }
export function NumberedChoicesEditor(props: ChoicesProps) { return <ChoiceList {...props} preferred="number_only" /> }
