import type { BankEntryInput } from '@shared/models'
import type { AuthoringIssue } from '../../model/authoring'
import { textDocument } from '../../model/editor'
import type { PickMedia } from '../contentEditor'
import { FieldFeedback } from './feedback'
import { PassageEditor } from './passageEditor'

/** Đoạn văn thuộc riêng câu này. Giữ dữ liệu ngữ liệu đi kèm đã có. */
export function ShortReadingPassage({ entry, issues, onChange, onPick }: {
  entry: BankEntryInput; issues: AuthoringIssue[]; onChange: (entry: BankEntryInput) => void; onPick: PickMedia
}) {
  const passages = entry.stimuli.length ? entry.stimuli : [{ position: 1, label: null, content: textDocument() }]
  return <section id="shared" tabIndex={-1} className="space-y-4" data-slot="short-reading-passage" aria-label="Đoạn đọc">
    <h3 className="font-semibold">Đoạn đọc</h3>
    <FieldFeedback issues={issues} field="shared"/>
    {passages.map((passage, i) => <div key={i} className="space-y-3">
      {passages.length > 1 && <h4 className="text-sm font-medium">Đoạn đọc {i + 1}</h4>}
      <PassageEditor value={passage.content} label={passages.length === 1 ? 'Đoạn đọc' : `Đoạn đọc ${i + 1}`} image textFirst onPick={onPick} onChange={content => onChange({ ...entry,
        stimuli: entry.stimuli.length ? entry.stimuli.map((old, j) => j === i ? { ...old, content } : old) : [{ ...passage, content }],
      })}/>
    </div>)}
  </section>
}
