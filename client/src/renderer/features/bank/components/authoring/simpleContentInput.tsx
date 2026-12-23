import { useState, type Ref } from 'react'
import type { ContentDocument } from '@shared/models'
import { ContentEditor, ContentView, type PickMedia } from '../contentEditor'
import { field } from '../common'
import { editSimpleText, simpleText } from '../../model/simpleText'

/** Giữ nguyên nội dung có định dạng cũ. Có thể sửa trực tiếp văn bản thường hoặc có chú giải. */
export function SimpleContentInput({ value, onChange, label, rows, onPick, inputRef, placeholder, invalid, errorId }: {
  value: ContentDocument; onChange: (value: ContentDocument) => void; label: string; rows: number
  onPick: PickMedia; inputRef?: Ref<HTMLTextAreaElement>; placeholder?: string; invalid?: boolean; errorId?: string
}) {
  const [editLegacy, setEditLegacy] = useState(false)
  const projected = simpleText(value)
  return projected ? <textarea ref={inputRef} aria-label={`${label} văn bản 1`} aria-invalid={invalid || undefined} aria-describedby={invalid ? errorId : undefined} className={`${field} min-h-10 resize-y`} rows={rows} placeholder={placeholder} value={projected.text} onChange={event => { const next = editSimpleText(value, event.target.value); if (next) onChange(next) }}/>
    : <div className="min-w-0 space-y-2 overflow-x-auto rounded-lg border bg-secondary/20 p-3"><ContentView document={value}/><details className="border-t pt-2" data-slot="legacy-content-edit" open={editLegacy} onToggle={event => setEditLegacy(event.currentTarget.open)}><summary className="cursor-pointer text-xs text-muted-foreground">Sửa nội dung cũ</summary>{editLegacy && <div className="mt-3"><ContentEditor label={label} value={value} onChange={onChange} onPick={onPick} tools={[]}/></div>}</details></div>
}
