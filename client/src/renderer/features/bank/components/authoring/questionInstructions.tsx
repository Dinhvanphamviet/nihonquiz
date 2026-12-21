import type { ContentDocument } from '@shared/models'
import type { PickMedia } from '../contentEditor'
import { panel } from '../common'
import { hasDocumentContent } from '../../model/simpleText'
import { SimpleContentInput } from './simpleContentInput'

export function QuestionInstructions({ value, onChange, onPick, single, fallbackId }: {
  value: ContentDocument; onChange: (value: ContentDocument) => void; onPick: PickMedia; single: boolean; fallbackId?: string
}) {
  return <details id={fallbackId} tabIndex={-1} className={`${panel} space-y-4`} data-slot="bank-instructions">
    <summary className="cursor-pointer text-sm font-semibold">{single ? 'Hướng dẫn làm bài' : 'Hướng dẫn chung'} (tùy chọn){hasDocumentContent(value) && <span className="ml-3 text-xs font-normal text-muted-foreground">Đã có nội dung</span>}</summary>
    <SimpleContentInput value={value} onChange={onChange} label="Hướng dẫn" rows={2} placeholder="Nhập hướng dẫn làm bài nếu cần…" onPick={onPick}/>
  </details>
}
