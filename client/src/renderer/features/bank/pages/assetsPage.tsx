import { useEffect, useRef, useState } from 'react'
import { FileAudio, Image as ImageIcon, Upload } from 'lucide-react'
import { toast } from 'sonner'
import { Skeleton } from '@/components/ui/skeleton'
import type { AssetMetadata } from '@shared/models'
import type { BankUploadProgress } from '@shared/ipc'
import { DEFAULT_BANK_MAX_FILE_BYTES } from '@shared/protocol'
import { Button } from '@/components/ui/button'
import { Dialog, DialogContent, DialogDescription, DialogHeader, DialogTitle } from '@/components/ui/dialog'
import { PageHeader } from '@/components/layout/pageHeader'
import { bankData, useBank, useBankRead } from '../model/useBank'
import { uploadMime } from '../model/editor'
import { BankPager, ReadStatus, panel } from '../components/common'
import { MediaPreview } from '../components/contentEditor'
export function AssetsPanel({kind,onChoose}:{kind?:'image'|'audio';onChoose?:(asset:AssetMetadata)=>void}) {
  const ops=useBank(), input=useRef<HTMLInputElement>(null), uploading=useRef(false)
  const [offsets,setOffsets]=useState([0]), [progress,setProgress]=useState<BankUploadProgress|null>(null)
  const [error,setError]=useState(''), [preview,setPreview]=useState<AssetMetadata|null>(null), [busy,setBusy]=useState(false)
  const previewOpener=useRef<HTMLButtonElement|null>(null)
  const offset=offsets.at(-1)!
  const data=useBankRead(()=>bankData(window.desktop.listBankAssets({limit:12,offset})),[offset])
  useEffect(()=>window.desktop.onBankUploadProgress(value=>{if(uploading.current)setProgress(value)}),[])
  useEffect(()=>()=>{if(uploading.current)void window.desktop.cancelBankUpload().catch(()=>{})},[])
  async function upload(file:File|undefined) {
    if(!file||uploading.current)return
    setError('');setProgress(null)
    if(!file.size){setError('Tệp đang trống. Hãy chọn tệp khác.');return}
    if(file.size>DEFAULT_BANK_MAX_FILE_BYTES){setError('Tệp quá lớn. Hãy chọn tệp không quá 100 MB.');return}
    const media_type=uploadMime(file), actualKind=media_type.startsWith('image/')?'image':media_type.startsWith('audio/')?'audio':null
    if(!actualKind || kind&&kind!==actualKind){setError(kind==='image'?'Hãy chọn tệp ảnh được hỗ trợ.':kind==='audio'?'Hãy chọn tệp âm thanh được hỗ trợ.':'Chọn ảnh PNG/JPEG/GIF/WebP hoặc âm thanh WAV/MP3/Ogg/FLAC.');return}
    uploading.current=true;setBusy(true)
    let bytes:Uint8Array
    try{bytes=new Uint8Array(await file.arrayBuffer())}catch{uploading.current=false;setBusy(false);setError('Không đọc được tệp đã chọn.');return}
    const asset=await ops.write(()=>window.desktop.uploadBankAsset({kind:actualKind,media_type,bytes}))
    uploading.current=false;setBusy(false)
    if(input.current)input.current.value=''
    setProgress(null)
    if(asset){
      if(onChoose){toast.success('Đã tải lên và gắn tệp.');onChoose(asset);return}
      toast.success('Đã tải tệp lên.');setOffsets([0]);data.reload()
    }
  }
  const locked=busy||ops.pending||ops.uncertain
  return <>
    <section className={`${panel} mt-6`} aria-label="Tải media lên">
      <div className="flex flex-wrap items-center justify-between gap-4">
        <div className="flex min-w-0 items-center gap-3"><div className="flex size-10 shrink-0 items-center justify-center rounded-lg bg-secondary text-primary"><Upload className="size-5" aria-hidden="true"/></div><div className="min-w-0"><h3 className="text-sm font-semibold">Thêm media</h3><p className="mt-1 text-xs leading-5 text-muted-foreground">{kind==='image'?'PNG, JPEG, GIF, WebP':kind==='audio'?'WAV, MP3, Ogg, FLAC':'Ảnh PNG, JPEG, GIF, WebP · Âm thanh WAV, MP3, Ogg, FLAC'} · Tối đa 100 MB</p></div></div>
        <Button type="button" size="sm" disabled={locked} onClick={()=>input.current?.click()}><Upload aria-hidden="true"/>{busy?'Đang tải lên…':'Tải tệp lên'}</Button>
        <input ref={input} aria-label="Tệp media" className="sr-only" tabIndex={-1} type="file" accept={kind==='image'?'image/png,image/jpeg,image/gif,image/webp':kind==='audio'?'audio/wav,audio/mpeg,audio/ogg,audio/flac':'.png,.jpg,.jpeg,.gif,.webp,.wav,.mp3,.ogg,.opus,.flac'} disabled={locked} onChange={event=>{const file=event.target.files?.[0];event.target.value='';void upload(file)}}/>
      </div>
      {progress&&<div role="status" className="mt-4 space-y-2"><progress aria-label="Tiến độ tải tệp" className="h-2 w-full accent-[#a53a3d]" max={progress.total} value={progress.sent}/><div className="flex items-center justify-between gap-3 text-xs"><span>{progress.phase==='finishing'?'Đang hoàn tất…':`Đã tải ${Math.floor(progress.sent/progress.total*100)}%`}</span>{progress.phase!=='finishing'&&<Button type="button" size="sm" variant="ghost" onClick={()=>void bankData(window.desktop.cancelBankUpload()).catch(()=>setError('Chưa hủy được. Vui lòng chờ kết quả.'))}>Hủy tải lên</Button>}</div></div>}
      {error&&<p role="alert" className="mt-3 text-sm text-destructive">{error}</p>}
    </section>
    <div className="my-4 flex h-9 items-center justify-end gap-3">{data.loading&&data.data&&<span role="status" className="text-xs text-muted-foreground">Đang cập nhật…</span>}<Button variant="outline" size="sm" disabled={data.loading} onClick={data.reload}>Tải lại media</Button></div>
    <ReadStatus loading={false} error={data.error} retry={data.reload}/>
    {data.loading&&!data.data&&<div role="status" aria-label="Đang tải danh sách media" className="grid gap-3 xl:grid-cols-2"><span className="sr-only">Đang tải danh sách media</span>{[0,1,2,3,4,5].map(key=><div key={key} className="flex items-center justify-between gap-4 rounded-xl border border-[#dfdbd4] bg-white px-4 py-3" aria-hidden="true"><div className="flex flex-1 items-center gap-3"><Skeleton className="size-10 shrink-0 rounded-lg motion-reduce:animate-none"/><div className="w-1/2 space-y-2"><Skeleton className="h-5 w-24 motion-reduce:animate-none"/><Skeleton className="h-4 w-full motion-reduce:animate-none"/></div></div><Skeleton className="h-9 w-20 shrink-0 motion-reduce:animate-none"/></div>)}</div>}
    {!!data.data?.items.length&&<div data-slot="bank-media-list" className="grid items-start gap-3 xl:grid-cols-2">{data.data.items.map(asset=>{
      const Icon=asset.kind==='image'?ImageIcon:FileAudio
      const format=asset.media_type.split('/')[1].replace('mpeg','MP3').replace('x-wav','WAV').toUpperCase()
      const size=asset.byte_size>=1024*1024?`${(asset.byte_size/(1024*1024)).toFixed(1)} MB`:`${(asset.byte_size/1024).toFixed(1)} KB`
      return <article key={asset.id} className="min-w-0 rounded-xl border border-[#dfdbd4] bg-white px-4 py-3">
        <div className="flex flex-wrap items-center justify-between gap-3"><div className="flex min-w-0 flex-1 items-center gap-3"><div className="flex size-10 shrink-0 items-center justify-center rounded-lg bg-secondary text-muted-foreground"><Icon className="size-5" aria-hidden="true"/></div><div className="min-w-0 space-y-1"><h3 className="text-sm font-semibold">{asset.kind==='image'?'Ảnh':'Âm thanh'} {format}</h3><p className="truncate text-xs text-muted-foreground" title={asset.id}>{size} · {asset.id}</p></div></div><div className="flex shrink-0 gap-2"><Button variant="outline" size="sm" aria-haspopup="dialog" onClick={event=>{previewOpener.current=event.currentTarget;setPreview(asset)}}>Xem tệp</Button>{onChoose&&<Button size="sm" disabled={!!kind&&asset.kind!==kind||locked} onClick={()=>onChoose(asset)}>Chọn tệp</Button>}</div></div>
      </article>
    })}</div>}
    <Dialog open={!!preview} onOpenChange={open=>{if(!open)setPreview(null)}}><DialogContent data-slot="bank-media-preview" className="max-h-[90vh] max-w-3xl overflow-y-auto" onCloseAutoFocus={event=>{event.preventDefault();if(previewOpener.current?.isConnected)previewOpener.current.focus()}}>
      <DialogHeader><DialogTitle>{preview?.kind==='audio'?'Nghe âm thanh':'Xem ảnh'}</DialogTitle><DialogDescription>{preview?.media_type} · {preview&&`${(preview.byte_size/1024).toFixed(1)} KB`}</DialogDescription></DialogHeader>
      {preview&&<MediaPreview key={preview.id} assetId={preview.id} autoLoad presentation="dialog"/>}
    </DialogContent></Dialog>
    {!data.loading&&!data.error&&!data.data?.items.length&&<p className="py-12 text-center text-muted-foreground">Chưa có media. Tải ảnh hoặc âm thanh lên để sử dụng.</p>}
    {data.data&&<BankPager index={offsets.length-1} loading={data.loading} count={data.data.items.length} previous={()=>setOffsets(old=>old.slice(0,-1))} next={data.data.has_more&&data.data.items.length?()=>setOffsets(old=>[...old,offset+data.data!.items.length]):null}/>}
  </>
}
export function AssetsPage(){return <><PageHeader compact title="Kho media"/><AssetsPanel/></>}
