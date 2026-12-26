import { useRef, useState } from 'react'
import type { ContentDocument } from '@shared/models'
import { Button } from '@/components/ui/button'
import type { PickMedia } from '../contentEditor'
import { SimpleContentInput } from './simpleContentInput'
import { annotateSimpleText, simpleText } from '../../model/simpleText'
import { managedText } from '../../model/questionAuthoring'

export function ManagedTextInput({ value, onChange, label, onPick, rows = 3, mark = false, onBlank }: {
  value: ContentDocument; onChange: (doc: ContentDocument) => void; label: string; onPick: PickMedia; rows?: number; mark?: boolean
  onBlank?: (start: number, end: number, id: string) => void
}) {
  const input = useRef<HTMLTextAreaElement>(null), [hint, setHint] = useState('')
  const managed = managedText(value), projected = managed && simpleText(managed.text)
  function insert(blank: boolean) {
    if (!managed || !input.current) return
    const { selectionStart: start, selectionEnd: end } = input.current, id = `ref-${crypto.randomUUID()}`
    if (blank && onBlank) { onBlank(start, end, id); return }
    const next = annotateSimpleText(managed.text, start, end, 'marked_text', id)
    if (!next) { setHint('Bôi chọn phần chữ cần đánh dấu.'); return }
    onChange(managed.update(next)); setHint('')
  }
  return <div className="min-w-0 space-y-2" data-slot="managed-text-input">
    <SimpleContentInput value={managed?.text ?? value} onChange={doc => onChange(managed ? managed.update(doc) : doc)} label={label} rows={rows} inputRef={input} onPick={onPick}/>
    {projected && (mark || onBlank) && <div className="flex flex-wrap gap-2">{mark && <Button type="button" size="sm" variant="outline" onMouseDown={event => event.preventDefault()} onClick={() => insert(false)}>Đánh dấu từ</Button>}{onBlank && <Button type="button" size="sm" variant="outline" onMouseDown={event => event.preventDefault()} onClick={() => insert(true)}>Chèn ô trống</Button>}</div>}
    {hint && <p role="status" className="text-xs text-muted-foreground">{hint}</p>}
  </div>
}
