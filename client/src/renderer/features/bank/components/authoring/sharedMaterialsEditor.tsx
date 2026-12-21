import { useBankConfirm } from '../bankConfirm'
import type { BankGroupInput } from '@shared/models'
import { Button } from '@/components/ui/button'
import { authoringPolicy } from '../../model/authoringPolicy'
import { textDocument, reorder } from '../../model/editor'
import type { AuthoringIssue } from '../../model/authoring'
import type { BankType } from '@shared/models'
import type { PickMedia } from '../contentEditor'
import { addLinkedBlank, replaceStimulusContent } from '../../model/groupAuthoring'
import { documentNodes } from '../../model/authoring'
import { PassageEditor } from './passageEditor'
import { FieldFeedback } from './feedback'

export function SharedMaterialsEditor({ group, type, issues, onChange, onPick, allowAdd = true, heading, onQuestionSelect }: {
  group: BankGroupInput; type?: BankType; issues: AuthoringIssue[]; onChange: (group: BankGroupInput) => void; onPick: PickMedia; allowAdd?: boolean; heading?: string; onQuestionSelect?: (index: number) => void
}) {
  const confirm = useBankConfirm()
  const policy = authoringPolicy(type), reading = policy.family === 'reading', cloze = policy.family === 'cloze', listening = policy.promptAudio && policy.variant !== 'custom'
  const label = heading ?? (reading || cloze ? 'Đoạn đọc dùng chung' : listening ? 'Âm thanh dùng chung' : 'Ngữ liệu chung')
  function appendMedia(kind: 'audio' | 'image', opener: HTMLButtonElement) {
    onPick(kind, id => onChange({ ...group, stimuli: [...group.stimuli, { position: group.stimuli.length + 1, label: null, content: { blocks: [{ type: kind, asset_version_id: id }] } }] }), opener)
  }
  const textButton = <Button type="button" size="sm" variant={reading || cloze ? 'default' : 'outline'} onClick={() => onChange({ ...group, stimuli: [...group.stimuli, { position: group.stimuli.length + 1, label: policy.variant === 'comparison' ? `Đoạn ${String.fromCharCode(65 + group.stimuli.length)}` : null, content: textDocument() }] })}>{reading || cloze ? 'Thêm đoạn đọc' : 'Thêm ngữ liệu'}</Button>
  return <section id="shared" tabIndex={-1} className="space-y-4" aria-label={label} data-slot="shared-materials" data-shared-variant={policy.variant}>
    <div className="flex flex-wrap items-center justify-between gap-3"><h3 className="font-semibold">{label}</h3>{allowAdd && <div className="flex flex-wrap gap-2">
      {(reading || cloze) && textButton}
      {listening && <Button type="button" size="sm" variant="outline" onClick={event => appendMedia('audio', event.currentTarget)}>Thêm âm thanh dùng chung</Button>}
      {(reading || cloze || policy.promptImage || policy.variant === 'custom') && <Button type="button" size="sm" variant="outline" onClick={event => appendMedia('image', event.currentTarget)}>{reading ? 'Thêm ảnh tài liệu chung' : 'Thêm ảnh dùng chung'}</Button>}
      {!reading && !cloze && textButton}
    </div>}</div>
    <FieldFeedback issues={issues} field="shared" />
    {policy.variant === 'comparison' && <p className="text-xs text-muted-foreground">Thêm ít nhất hai đoạn đọc A/B để đối chiếu thông tin.</p>}
    {cloze && <p className="text-xs text-muted-foreground">Chèn ô trống để tạo câu hỏi. Bấm vào ô bên dưới để nhập các lựa chọn.</p>}
    
    {group.stimuli.map((stimulus, i) => <div key={i} className="space-y-4 rounded-xl border bg-secondary/20 p-3">
      <h4 className="text-sm font-semibold">{reading || cloze ? (policy.variant === 'comparison' ? `Ngữ liệu ${String.fromCharCode(65 + i)}` : `Đoạn ${i + 1}`) : `Ngữ liệu ${i + 1}`}</h4>
      <div className="flex flex-wrap items-center justify-between gap-2"><label className="flex min-w-0 flex-1 flex-col gap-2 text-sm"><span>{reading || cloze ? 'Tên đoạn đọc' : 'Tên ngữ liệu'} {i + 1}</span><input aria-label={`Nhãn ngữ liệu ${i + 1}`} className="block w-full max-w-md rounded-lg border bg-white px-3 py-2" placeholder="Không bắt buộc" value={stimulus.label ?? ''} onChange={event => onChange({ ...group, stimuli: group.stimuli.map((old, j) => j === i ? { ...old, label: event.target.value || null } : old) })} /></label><div className="flex gap-1"><Button type="button" size="sm" variant="ghost" aria-label={`Đưa ngữ liệu ${i + 1} lên`} disabled={!i} onClick={() => onChange({ ...group, stimuli: reorder(group.stimuli, i, i - 1).map((s, j) => ({ ...s, position: j + 1 })) })}>↑</Button><Button type="button" size="sm" variant="ghost" aria-label={`Đưa ngữ liệu ${i + 1} xuống`} disabled={i === group.stimuli.length - 1} onClick={() => onChange({ ...group, stimuli: reorder(group.stimuli, i, i + 1).map((s, j) => ({ ...s, position: j + 1 })) })}>↓</Button><Button type="button" size="sm" variant="ghost" onClick={async () => { if (await confirm('Xóa ngữ liệu này? Các câu hỏi liên kết có thể cần chọn lại vị trí được hỏi.')) onChange({ ...replaceStimulusContent(group, i, { blocks: [] }), stimuli: group.stimuli.filter((_, j) => j !== i).map((s, j) => ({ ...s, position: j + 1 })) }) }}>Xóa ngữ liệu</Button></div></div>
      <PassageEditor label={`Ngữ liệu ${i + 1}`} value={stimulus.content} onPick={onPick} image={reading || cloze || policy.promptImage} audio={listening} compactText={listening} textFirst={reading || cloze} table={policy.variant === 'information'} blanks={cloze} onBlank={(start, end, id) => {
        const next = addLinkedBlank(group, i, start, end, id, type)
        if (next) { onChange(next.group); onQuestionSelect?.(next.questionIndex) }
      }} onChange={content => onChange(replaceStimulusContent(group, i, content.blocks.length ? content : textDocument()))} />
      {cloze && <div className="flex flex-wrap gap-2">{documentNodes(stimulus.content).filter(node => node.type === 'blank').map((node, gap) => 'id' in node && <Button key={node.id} type="button" size="sm" variant="outline" onClick={() => { const q = group.questions.findIndex(q => q.target_ref_id === node.id); if (q >= 0) onQuestionSelect?.(q) }}>Ô trống {gap + 1}</Button>)}</div>}
    </div>)}
  </section>
}
