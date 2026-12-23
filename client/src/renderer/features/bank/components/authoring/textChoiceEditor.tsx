import { useRef, useState } from 'react'
import type { ContentDocument } from '@shared/models'
import { Button } from '@/components/ui/button'
import { EditorSelect } from '../editorSelect'
import { useBankConfirm } from '../bankConfirm'
import { SimpleContentInput as TextInput } from './simpleContentInput'
import { referenceChoices } from '../../model/authoring'
import { annotateSimpleText, hasDocumentContent, prepareTextQuestion, removeSimpleAnnotation, simpleText } from '../../model/simpleText'
import { applyOptionTemplate } from '../../model/authoringOptions'
import { textDocument } from '../../model/editor'
import { FieldFeedback } from './feedback'
import type { QuestionEditorProps } from './types'

const letter = (index: number) => index < 26 ? String.fromCharCode(65 + index) : String(index + 1)

/** Form nhập văn bản có hướng dẫn. Năm nhóm trình soạn còn lại giữ điều khiển riêng. */
export function TextChoiceEditor({ group, index, type, policy, issues, onChange, onPick }: QuestionEditorProps) {
  const q = prepareTextQuestion(group.questions[index], type?.option_count), prefix = `q-${index}`
  const [hint, setHint] = useState('')
  const textarea = useRef<HTMLTextAreaElement>(null)
  const confirm = useBankConfirm(), projected = simpleText(q.prompt), refs = referenceChoices(group, q)
  const annotations = projected?.spans.filter(span => span.node.type === 'marked_text' || span.node.type === 'blank') ?? []
  function prompt(prompt: ContentDocument, target?: string) {
    const next = { ...q, prompt }, valid = referenceChoices(group, next)
    onChange({ ...next, target_ref_id: target ?? (valid.some(ref => ref.value === q.target_ref_id) ? q.target_ref_id : valid.length === 1 ? valid[0].value : null) }); setHint('')
  }
  function annotate(kind: 'marked_text' | 'blank') {
    if (!textarea.current) return
    const start = textarea.current.selectionStart, end = textarea.current.selectionEnd, id = `ref-${crypto.randomUUID()}`
    const next = annotateSimpleText(q.prompt, start, end, kind, id)
    if (!next) { setHint(kind === 'marked_text' ? 'Chọn từ trong ô câu hỏi rồi bấm Đánh dấu từ.' : 'Đặt con trỏ vào phần văn bản cần chèn ô trống.'); textarea.current.focus(); return }
    prompt(next, id)
    requestAnimationFrame(() => { textarea.current?.focus(); const cursor = kind === 'blank' ? start + 3 : end; textarea.current?.setSelectionRange(cursor, cursor) })
  }
  function option(position: number, content: ContentDocument) { onChange({ ...q, options: q.options.map(old => old.position === position ? { ...old, presentation: 'content', content } : old) }) }
  async function fitOptions() {
    if (!type) return
    const extras = q.options.slice(type.option_count)
    if ((q.correct_option_position > type.option_count || extras.some(answer => answer.presentation === 'number_only' || hasDocumentContent(answer.content))) && !await confirm('Các phương án dư và nội dung bên trong sẽ bị bỏ. Tiếp tục?', { action: 'Bỏ phương án dư' })) return
    onChange(applyOptionTemplate(q, type.option_count, 'content'))
  }
  return <div className="space-y-6" data-slot="simple-text-editor">
    <section id={`${prefix}-prompt`} tabIndex={-1} className="space-y-3 border-t pt-5">
      <h3 className="font-semibold">{policy.variant === 'usage' ? 'Từ hoặc cụm từ cần kiểm tra' : 'Nội dung câu hỏi'}</h3>
      <TextInput inputRef={textarea} value={q.prompt} onChange={prompt} label={`Câu ${index + 1}`} rows={3} onPick={onPick} invalid={issues.some(issue => issue.field === `${prefix}-prompt`)} placeholder="Nhập nội dung câu hỏi…"/>
      {projected && <div className="flex flex-wrap gap-2">
        {(policy.variant === 'marked' || policy.variant === 'usage' || policy.variant === 'custom') && <Button type="button" size="sm" variant="outline" onMouseDown={event => event.preventDefault()} onClick={() => annotate('marked_text')}>Đánh dấu từ</Button>}
        {(policy.variant === 'blank' || policy.variant === 'custom') && <Button type="button" size="sm" variant="outline" onMouseDown={event => event.preventDefault()} onClick={() => annotate('blank')}>Chèn ô trống</Button>}
      </div>}
      {hint && <p role="status" className="text-xs text-muted-foreground">{hint}</p>}
      {annotations.length > 0 && <div className="flex flex-wrap gap-2" aria-label="Các phần đã đánh dấu">{annotations.map(({ node }, i) => 'id' in node && <div key={node.id} className={`inline-flex max-w-full items-center gap-1 rounded-lg border px-2 py-1 text-xs ${q.target_ref_id === node.id ? 'border-primary/40 bg-primary/5' : 'bg-secondary/30'}`}>
        <button type="button" className="min-w-0 truncate px-1 py-1 text-left" aria-pressed={q.target_ref_id === node.id} onClick={() => onChange({ ...q, target_ref_id: node.id })}>{node.type === 'marked_text' ? `Từ được hỏi: ${node.text}` : `Ô trống ${i + 1}`}</button>
        <Button type="button" size="icon" variant="ghost" className="size-6 shrink-0" aria-label={`Bỏ ${node.type === 'marked_text' ? 'đánh dấu từ' : 'ô trống'} ${i + 1}`} onClick={() => { const next = removeSimpleAnnotation(q.prompt, node.id); if (next) prompt(next) }}>×</Button>
      </div>)}</div>}
      <FieldFeedback issues={issues} field={`${prefix}-prompt`}/>
      {issues.some(issue => issue.field === `${prefix}-target`) && <div id={`${prefix}-target`} tabIndex={-1} className="space-y-2"><FieldFeedback issues={issues} field={`${prefix}-target`}/></div>}
    </section>
    <section id={`${prefix}-options`} tabIndex={-1} className="space-y-3 border-t pt-5" aria-label={`Đáp án câu ${index + 1}`}>
      <div className="flex flex-wrap items-center justify-between gap-2"><h3 className="font-semibold">Phương án trả lời</h3><span className="text-xs text-muted-foreground">Chọn một đáp án đúng</span></div>
      <FieldFeedback issues={issues} field={`${prefix}-options`}/>
      {q.options.map((answer, i) => <div key={answer.position} id={`${prefix}-option-${i}`} tabIndex={-1} className={`rounded-lg border p-2 ${q.correct_option_position === answer.position ? 'border-primary/35 bg-primary/5' : 'border-transparent'}`}>
        <div className="flex min-w-0 items-start gap-3"><label className="flex h-10 shrink-0 cursor-pointer items-center gap-2 px-1 text-sm font-semibold"><input type="radio" name={`correct-${index}`} aria-label={`Câu ${index + 1} đáp án đúng ${answer.position}`} checked={q.correct_option_position === answer.position} onChange={() => onChange({ ...q, correct_option_position: answer.position })}/>{letter(i)}</label><div className="min-w-0 flex-1">
          {answer.presentation === 'content' ? <TextInput value={answer.content} onChange={content => option(answer.position, content)} label={`Câu ${index + 1} lựa chọn ${answer.position}`} rows={policy.variant === 'usage' ? 2 : 1} placeholder={`Nhập phương án ${letter(i)}…`} onPick={onPick} invalid={issues.some(issue => issue.field === `${prefix}-option-${i}`)}/>
            : <div className="flex flex-wrap items-center gap-2 py-1 text-sm"><span>Phương án {answer.position} đang chỉ hiển thị số.</span><Button type="button" size="sm" variant="outline" onClick={() => option(answer.position, textDocument())}>Nhập nội dung</Button></div>}
          <FieldFeedback issues={issues} field={`${prefix}-option-${i}`}/>
        </div></div>
      </div>)}
      {!type && <Button type="button" size="sm" variant="outline" onClick={() => onChange({ ...q, options: [...q.options, { position: q.options.length + 1, presentation: 'content', content: textDocument() }] })}>Thêm phương án</Button>}
    </section>
    {q.target_ref_id && !refs.some(ref => ref.value === q.target_ref_id) && <EditorSelect id={`${prefix}-repair-target`} label="Chọn lại vị trí được hỏi" value="none" options={[{ value: 'none', label: 'Không dùng' }, ...refs.map(ref => ({ ...ref, value: `ref:${ref.value}` }))]} onChange={value => onChange({ ...q, target_ref_id: value === 'none' ? null : value.slice(4) })}/>}
    {type && (q.options.length !== type.option_count || q.options.some(answer => answer.presentation !== 'content')) && <Button type="button" size="sm" variant="outline" onClick={() => void fitOptions()}>Dùng {type.option_count} phương án nhập chữ</Button>}
  </div>
}
