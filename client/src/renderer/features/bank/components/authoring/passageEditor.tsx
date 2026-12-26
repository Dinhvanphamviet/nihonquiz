import { useBankConfirm } from '../bankConfirm'
import type { ContentDocument } from '@shared/models'
import { Button } from '@/components/ui/button'
import { type PickMedia } from '../contentEditor'
import { MediaAttachmentField } from '../mediaAttachmentField'
import { documentMedia } from '../../model/documentMedia'
import { managedText } from '../../model/questionAuthoring'
import { simpleText } from '../../model/simpleText'
import { ManagedTextInput } from './managedTextInput'
import { editableTable, emptyTable, TableEditor } from './tableEditor'

export function PassageEditor({ value, onChange, onPick, label, image = false, audio = false, table = false, blanks = false, onBlank, compactText = false, textFirst = false }: {
  value: ContentDocument; onChange: (document: ContentDocument) => void; onPick: PickMedia; label: string
  image?: boolean; audio?: boolean; table?: boolean; blanks?: boolean; compactText?: boolean; textFirst?: boolean; onBlank?: (start: number, end: number, id: string) => void
}) {
  const confirm = useBankConfirm()
  const media = documentMedia(value), showImage = image || media.some(item => item.node.type === 'image'), showAudio = audio || media.some(item => item.node.type === 'audio')
  const tables = value.blocks.map((node, index) => ({ node, index })).filter(item => item.node.type === 'table')
  const managedTables = tables.length > 0 && tables.every(item => editableTable(item.node))
  const managed = managedText(value), text = managed && simpleText(managed.text)
  const content = <ManagedTextInput onBlank={blanks ? onBlank : undefined} rows={compactText ? 2 : 6} label={label} value={value} onChange={onChange} onPick={onPick}/>
  const textControl = compactText && !text?.text.trim() ? <details><summary className="cursor-pointer text-xs text-muted-foreground">Nội dung kèm theo (tùy chọn)</summary><div className="mt-2">{content}</div></details> : content
  const imageControl = showImage && <MediaAttachmentField kind="image" label={`${label} · Ảnh tài liệu`} addLabel="Thêm ảnh tài liệu" optional={textFirst} value={value} onChange={onChange} onPick={onPick} />
  return <div className="space-y-4">
    {textFirst && textControl}
    {showAudio && <MediaAttachmentField kind="audio" label={`${label} · Âm thanh ngữ liệu`} addLabel="Thêm âm thanh vào ngữ liệu" value={value} onChange={onChange} onPick={onPick} />}
    {!textFirst && imageControl}
    {!textFirst && textControl}
    {(table || tables.length > 0) && <Button type="button" size="sm" variant="outline" onClick={() => onChange({ ...value, blocks: [...value.blocks, emptyTable()] })}>Thêm bảng</Button>}
    {managedTables && tables.map(({ node, index }, i) => 'children' in node && <div key={index} className="space-y-2"><TableEditor label={`${label} bảng ${i + 1}`} value={node} onPick={onPick} onChange={next => onChange({ ...value, blocks: value.blocks.map((old, j) => j === index ? next : old) })} /><Button type="button" size="sm" variant="ghost" onClick={async () => { if (await confirm('Bỏ bảng và toàn bộ nội dung của bảng này?')) onChange({ ...value, blocks: value.blocks.filter((_, j) => j !== index) }) }}>Bỏ bảng</Button></div>)}
    {textFirst && imageControl}
  </div>
}
