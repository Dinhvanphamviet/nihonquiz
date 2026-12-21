import { useState } from 'react'
import { Button } from '@/components/ui/button'
import { useBankConfirm } from '../bankConfirm'
import { chooseStar, compositionSlots } from '../../model/authoring'
import { compositionParts, newCompositionIds, prepareCompositionQuestion } from '../../model/composition'
import { hasDocumentContent } from '../../model/simpleText'
import { applyOptionTemplate } from '../../model/authoringOptions'
import { textDocument } from '../../model/editor'
import { SimpleContentInput } from './simpleContentInput'
import { FieldFeedback } from './feedback'
import type { QuestionEditorProps } from './types'

export function SentenceCompositionEditor({ group, index, type, issues, onChange, onPick }: QuestionEditorProps) {
  const [ids] = useState(newCompositionIds)
  const confirm = useBankConfirm(), expected = type?.option_count ?? 4
  const q = prepareCompositionQuestion(group.questions[index], () => ids, expected)
  const slots = compositionSlots(q.prompt), parts = compositionParts(q.prompt), prefix = `q-${index}`
  const star = slots.filter(node => node.type === 'star')
  async function fitOptions() {
    if ((q.correct_option_position > expected || q.options.slice(expected).some(option => option.presentation === 'number_only' || hasDocumentContent(option.content))) && !await confirm('Các lựa chọn dư và nội dung bên trong sẽ bị bỏ. Tiếp tục?', { action: 'Bỏ lựa chọn dư' })) return
    onChange(applyOptionTemplate(q, expected, 'content'))
  }
  const slotButtons = <div className="flex flex-wrap gap-2" role="group" aria-label={`Vị trí dấu sao câu ${index + 1}`}>{slots.map((node, slot) => <Button type="button" key={node.id} size="sm" variant={node.type === 'star' ? 'default' : 'outline'} aria-pressed={node.type === 'star'} aria-label={`Đặt dấu sao ở vị trí ${slot + 1}`} onClick={() => onChange({ ...q, prompt: chooseStar(q.prompt, node.id), target_ref_id: node.id })}>{node.type === 'star' ? '★' : '＿'}<span className="text-xs">{slot + 1}</span></Button>)}</div>
  return <div className="space-y-6" data-slot="composition-editor">
    <section id={`${prefix}-prompt`} tabIndex={-1} className="space-y-4 border-t pt-5">
      <div className="space-y-1"><h3 className="font-semibold">Câu cần sắp xếp</h3><p className="text-sm text-muted-foreground">Nhập phần đầu, phần cuối nếu có và chọn vị trí ★.</p></div>
      {parts ? <div className="grid min-w-0 items-start gap-4 xl:grid-cols-[minmax(0,1fr)_auto_minmax(0,1fr)]">
        <div className="min-w-0 space-y-2"><p className="text-sm font-medium">Đầu câu</p><SimpleContentInput value={parts.before} onChange={before => onChange({ ...q, prompt: parts.update(before, parts.after) })} label={`Đầu câu ${index + 1}`} rows={2} placeholder="Ví dụ: わたしは" onPick={onPick}/></div>
        <div className="space-y-2"><p className="text-sm font-medium">Vị trí ★</p>{slotButtons}</div>
        <div className="min-w-0 space-y-2"><p className="text-sm font-medium">Cuối câu</p><SimpleContentInput value={parts.after} onChange={after => onChange({ ...q, prompt: parts.update(parts.before, after) })} label={`Cuối câu ${index + 1}`} rows={2} placeholder="Ví dụ: です。" onPick={onPick}/></div>
      </div> : <div className="space-y-3 rounded-lg border bg-secondary/20 p-3"><SimpleContentInput value={q.prompt} onChange={prompt => onChange({ ...q, prompt })} label={`Câu ${index + 1}`} rows={3} onPick={onPick}/><p className="text-sm text-muted-foreground">Nội dung cũ được giữ nguyên.</p>{slots.length === 4 && slotButtons}</div>}
      <FieldFeedback issues={issues} field={`${prefix}-prompt`}/>
      <div id={`${prefix}-target`} tabIndex={-1} className="space-y-2"><FieldFeedback issues={issues} field={`${prefix}-target`}/>{star.length === 1 && q.target_ref_id !== star[0].id && <Button type="button" size="sm" variant="outline" onClick={() => onChange({ ...q, target_ref_id: star[0].id })}>Dùng dấu ★ hiện tại</Button>}</div>
    </section>
    <section id={`${prefix}-options`} tabIndex={-1} className="space-y-3 border-t pt-5" aria-label={`Đáp án câu ${index + 1}`}>
      <div className="flex flex-wrap items-center justify-between gap-2"><h3 className="font-semibold">Các lựa chọn</h3><span className="text-sm text-muted-foreground">Chọn đáp án đúng tại ★</span></div>
      <FieldFeedback issues={issues} field={`${prefix}-options`}/>
      {q.options.map((option, i) => <div key={option.position} id={`${prefix}-option-${i}`} tabIndex={-1} className={`rounded-lg border p-2 ${q.correct_option_position === option.position ? 'border-primary/35 bg-primary/5' : 'border-transparent'}`}>
        <div className="flex min-w-0 items-start gap-3"><label className="flex h-10 shrink-0 cursor-pointer items-center gap-2 px-1 text-sm font-semibold"><input type="radio" name={`correct-${index}`} aria-label={`Câu ${index + 1} đáp án đúng ${option.position}`} checked={q.correct_option_position === option.position} onChange={() => onChange({ ...q, correct_option_position: option.position })}/>{option.position}</label><div className="min-w-0 flex-1">
          {option.presentation === 'content' ? <SimpleContentInput value={option.content} onChange={content => onChange({ ...q, options: q.options.map(old => old.position === option.position ? { ...old, presentation: 'content', content } : old) })} label={`Câu ${index + 1} lựa chọn ${option.position}`} rows={1} placeholder={`Nhập lựa chọn ${option.position}…`} onPick={onPick} invalid={issues.some(issue => issue.field === `${prefix}-option-${i}`)} errorId={`${prefix}-option-${i}-error`}/>
            : <div className="flex flex-wrap items-center gap-2 py-1 text-sm"><span>Lựa chọn {option.position} đang chỉ hiển thị số.</span><Button type="button" size="sm" variant="outline" onClick={() => onChange({ ...q, options: q.options.map(old => old.position === option.position ? { ...old, presentation: 'content', content: textDocument() } : old) })}>Nhập nội dung</Button></div>}
          <FieldFeedback issues={issues} field={`${prefix}-option-${i}`}/>
        </div></div>
      </div>)}
    </section>
    {(q.options.length !== expected || q.options.some(option => option.presentation !== 'content')) && <Button type="button" size="sm" variant="outline" onClick={() => void fitOptions()}>Dùng {expected} lựa chọn nhập chữ</Button>}
  </div>
}
