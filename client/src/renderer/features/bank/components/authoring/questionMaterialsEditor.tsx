import { useBankConfirm } from '../bankConfirm'
import type { BankEntryInput } from '@shared/models'
import { Button } from '@/components/ui/button'
import { authoringPolicy } from '../../model/authoringPolicy'
import { textDocument, reorder } from '../../model/editor'
import type { AuthoringIssue } from '../../model/authoring'
import type { BankType } from '@shared/models'
import type { PickMedia } from '../contentEditor'
import { addLinkedBlank, replaceStimulusContent } from '../../model/questionAuthoring'
import { PassageEditor } from './passageEditor'
import { FieldFeedback } from './feedback'

export function QuestionMaterialsEditor({ entry, type, issues, onChange, onPick, allowAdd = true, heading }: {
  entry: BankEntryInput; type?: BankType; issues: AuthoringIssue[]; onChange: (entry: BankEntryInput) => void; onPick: PickMedia; allowAdd?: boolean; heading?: string
}) {
  const confirm = useBankConfirm()
  const policy = authoringPolicy(type), reading = policy.family === 'reading', cloze = policy.family === 'cloze', listening = policy.promptAudio && policy.variant !== 'custom'
  const label = heading ?? (reading || cloze ? 'Đoạn đọc' : listening ? 'Âm thanh' : 'Ngữ liệu')
  function appendMedia(kind: 'audio' | 'image', opener: HTMLButtonElement) {
    onPick(kind, id => onChange({ ...entry, stimuli: [...entry.stimuli, { position: entry.stimuli.length + 1, label: null, content: { blocks: [{ type: kind, asset_version_id: id }] } }] }), opener)
  }
  const textButton = <Button type="button" size="sm" variant={reading || cloze ? 'default' : 'outline'} onClick={() => onChange({ ...entry, stimuli: [...entry.stimuli, { position: entry.stimuli.length + 1, label: policy.variant === 'comparison' ? `Đoạn ${String.fromCharCode(65 + entry.stimuli.length)}` : null, content: textDocument() }] })}>{reading || cloze ? 'Thêm đoạn đọc' : 'Thêm ngữ liệu'}</Button>
  return <section id="shared" tabIndex={-1} className="space-y-4" aria-label={label} data-slot="shared-materials" data-shared-variant={policy.variant}>
    <div className="flex flex-wrap items-center justify-between gap-3"><h3 className="font-semibold">{label}</h3>{allowAdd && <div className="flex flex-wrap gap-2">
      {(reading || cloze) && textButton}
      {listening && <Button type="button" size="sm" variant="outline" onClick={event => appendMedia('audio', event.currentTarget)}>Thêm âm thanh</Button>}
      {(reading || cloze || policy.promptImage || policy.variant === 'custom') && <Button type="button" size="sm" variant="outline" onClick={event => appendMedia('image', event.currentTarget)}>{reading ? 'Thêm ảnh tài liệu' : 'Thêm ảnh'}</Button>}
      {!reading && !cloze && textButton}
    </div>}</div>
    <FieldFeedback issues={issues} field="shared" />
    {policy.variant === 'comparison' && <p className="text-xs text-muted-foreground">Thêm ít nhất hai đoạn đọc A/B để đối chiếu thông tin.</p>}
    {cloze && <p className="text-xs text-muted-foreground">Chèn một ô trống cho câu hỏi này.</p>}
    
    {entry.stimuli.map((stimulus, i) => <div key={i} className="space-y-4 rounded-xl border bg-secondary/20 p-3">
      <h4 className="text-sm font-semibold">{reading || cloze ? (policy.variant === 'comparison' ? `Ngữ liệu ${String.fromCharCode(65 + i)}` : `Đoạn ${i + 1}`) : `Ngữ liệu ${i + 1}`}</h4>
      <div className="flex flex-wrap items-center justify-between gap-2"><label className="flex min-w-0 flex-1 flex-col gap-2 text-sm"><span>{reading || cloze ? 'Tên đoạn đọc' : 'Tên ngữ liệu'} {i + 1}</span><input aria-label={`Nhãn ngữ liệu ${i + 1}`} className="block w-full max-w-md rounded-lg border bg-white px-3 py-2" placeholder="Không bắt buộc" value={stimulus.label ?? ''} onChange={event => onChange({ ...entry, stimuli: entry.stimuli.map((old, j) => j === i ? { ...old, label: event.target.value || null } : old) })} /></label><div className="flex gap-1"><Button type="button" size="sm" variant="ghost" aria-label={`Đưa ngữ liệu ${i + 1} lên`} disabled={!i} onClick={() => onChange({ ...entry, stimuli: reorder(entry.stimuli, i, i - 1).map((s, j) => ({ ...s, position: j + 1 })) })}>↑</Button><Button type="button" size="sm" variant="ghost" aria-label={`Đưa ngữ liệu ${i + 1} xuống`} disabled={i === entry.stimuli.length - 1} onClick={() => onChange({ ...entry, stimuli: reorder(entry.stimuli, i, i + 1).map((s, j) => ({ ...s, position: j + 1 })) })}>↓</Button><Button type="button" size="sm" variant="ghost" onClick={async () => { if (await confirm('Xóa ngữ liệu này? Câu hỏi có thể cần chọn lại vị trí được hỏi.')) onChange({ ...replaceStimulusContent(entry, i, { blocks: [] }), stimuli: entry.stimuli.filter((_, j) => j !== i).map((s, j) => ({ ...s, position: j + 1 })) }) }}>Xóa ngữ liệu</Button></div></div>
      <PassageEditor label={`Ngữ liệu ${i + 1}`} value={stimulus.content} onPick={onPick} image={reading || cloze || policy.promptImage} audio={listening} compactText={listening} textFirst={reading || cloze} table={policy.variant === 'information'} blanks={cloze} onBlank={(start, end, id) => {
        const next = addLinkedBlank(entry, i, start, end, id)
        if (next) onChange(next)
      }} onChange={content => onChange(replaceStimulusContent(entry, i, content.blocks.length ? content : textDocument()))} />
    </div>)}
  </section>
}
