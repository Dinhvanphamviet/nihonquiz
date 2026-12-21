import { useBankConfirm } from './bankConfirm'
import type { ContentDocument } from '@shared/models'
import { Button } from '@/components/ui/button'
import { appendDocumentMedia, documentMedia, updateDocumentMedia } from '../model/documentMedia'
import { MediaPreview, type PickMedia } from './contentEditor'

export function MediaAttachmentField({ value, onChange, onPick, kind, label, addLabel, optional = false }: {
  value: ContentDocument; onChange: (document: ContentDocument) => void; onPick: PickMedia
  kind: 'image' | 'audio'; label: string; addLabel?: string; optional?: boolean
}) {
  const confirm = useBankConfirm()
  const attachments = documentMedia(value).filter(item => item.node.type === kind)
  if (optional && attachments.length === 0) return <section className="flex flex-wrap items-center gap-2" aria-label={label} data-slot="media-attachments">
    <Button type="button" size="sm" variant="ghost" className="text-muted-foreground" onClick={event => onPick(kind, id => onChange(appendDocumentMedia(value, kind, id)), event.currentTarget)}>{addLabel ?? 'Thêm ảnh'}</Button>
    <span className="text-xs text-muted-foreground">Tùy chọn</span>
  </section>
  return <section className="space-y-3" aria-label={label} data-slot="media-attachments">
    <div className="flex flex-wrap items-center justify-between gap-2"><h4 className="text-sm font-medium">{label}{optional && <span className="ml-1 text-xs font-normal text-muted-foreground">(tùy chọn)</span>}</h4><Button type="button" size="sm" variant="outline" onClick={event => onPick(kind, id => onChange(appendDocumentMedia(value, kind, id)), event.currentTarget)}>{addLabel ?? (kind === 'audio' ? 'Thêm âm thanh' : 'Thêm ảnh')}</Button></div>
    {attachments.map(({ node, path }, index) => <div key={`${path.join('.')}:${node.asset_version_id}`} className="rounded-lg border bg-secondary/20 p-3">
      <div className="flex flex-wrap items-center justify-between gap-2"><span className="text-xs text-muted-foreground">{kind === 'audio' ? 'Âm thanh' : 'Ảnh'} {index + 1}</span><div className="flex gap-1">
        <Button type="button" size="sm" variant="ghost" aria-label={`Thay ${label.toLocaleLowerCase('vi')} ${index + 1}`} onClick={event => onPick(kind, id => onChange(updateDocumentMedia(value, path, { ...node, asset_version_id: id })), event.currentTarget)}>Thay tệp</Button>
        <Button type="button" size="sm" variant="ghost" aria-label={`Xóa ${label.toLocaleLowerCase('vi')} ${index + 1}`} onClick={async () => { if (await confirm('Bỏ tệp khỏi nội dung này? Tệp trong kho và các đề thi cũ vẫn được giữ.')) onChange(updateDocumentMedia(value, path, null)) }}>Bỏ tệp</Button>
      </div></div>
      {node.asset_version_id && <MediaPreview assetId={node.asset_version_id} />}
      {node.type === 'image' && <label className="mt-2 block text-xs">Mô tả ảnh<input aria-label={`${label} ${index + 1} mô tả`} className="mt-2 w-full rounded-lg border bg-white px-3 py-2 text-sm" value={node.alt ?? ''} onChange={event => onChange(updateDocumentMedia(value, path, { ...node, alt: event.target.value }))} /></label>}
    </div>)}
  </section>
}
