import { useBankConfirm } from '../bankConfirm'
import type { ContentNode } from '@shared/models'
import { SimpleContentInput } from './simpleContentInput'
import { Button } from '@/components/ui/button'
import { type PickMedia } from '../contentEditor'

type TableNode = Extract<ContentNode, { children: ContentNode[] }>
export const editableTable = (node: ContentNode) => node.type === 'table' && node.children.every(row => row.type === 'table_row' && row.children.every(cell => cell.type === 'table_cell'))
const cell = (): TableNode => ({ type: 'table_cell', children: [{ type: 'text', text: '' }] })
export const emptyTable = (): TableNode => ({ type: 'table', children: [0, 1].map(() => ({ type: 'table_row', children: [cell(), cell()] })) })
export function TableEditor({ value, onChange, onPick, label }: { value: TableNode; onChange: (table: TableNode) => void; onPick: PickMedia; label: string }) {
  const confirm = useBankConfirm()
  const width = Math.max(1, ...value.children.map(row => 'children' in row ? row.children.length : 0))
  return <section className="space-y-3 rounded-xl border bg-white p-3" aria-label={label}>
    <div className="flex flex-wrap items-center justify-between gap-2"><h4 className="text-sm font-medium">{label}</h4><div className="flex gap-2"><Button type="button" size="sm" variant="outline" onClick={() => onChange({ ...value, children: [...value.children, { type: 'table_row', children: Array.from({ length: width }, cell) }] })}>Thêm hàng</Button><Button type="button" size="sm" variant="outline" onClick={() => onChange({ ...value, children: value.children.map(row => 'children' in row ? { ...row, children: [...row.children, cell()] } : row) })}>Thêm cột</Button></div></div>
    <div className="overflow-x-auto"><table className="w-full border-collapse"><tbody>{value.children.map((row, r) => 'children' in row && <tr key={r}>{row.children.map((column, c) => 'children' in column && <td key={c} className="min-w-48 border p-2 align-top"><SimpleContentInput rows={1} label={`${label} hàng ${r + 1} cột ${c + 1}`} value={{ blocks: column.children }} onPick={onPick} onChange={document => onChange({ ...value, children: value.children.map((oldRow, ri) => ri === r && 'children' in oldRow ? { ...oldRow, children: oldRow.children.map((oldCell, ci) => ci === c ? { ...column, children: document.blocks } : oldCell) } : oldRow) })} /></td>)}<td className="w-10 border p-1"><Button type="button" variant="ghost" size="sm" disabled={value.children.length <= 1} aria-label={`Xóa hàng ${r + 1} của ${label}`} onClick={async () => { if (await confirm('Xóa hàng này và nội dung bên trong?')) onChange({ ...value, children: value.children.filter((_, i) => i !== r) }) }}>×</Button></td></tr>)}</tbody></table></div>
    <div className="flex flex-wrap gap-2">{Array.from({ length: width }, (_, c) => <Button type="button" key={c} variant="ghost" size="sm" disabled={width <= 1} onClick={async () => { if (await confirm(`Xóa cột ${c + 1} và nội dung bên trong?`)) onChange({ ...value, children: value.children.map(row => 'children' in row ? { ...row, children: row.children.filter((_, i) => i !== c) } : row) }) }}>Xóa cột {c + 1}</Button>)}</div>
  </section>
}
