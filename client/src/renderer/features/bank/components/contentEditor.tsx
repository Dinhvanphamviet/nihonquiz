import { useEffect, useId, useRef, useState } from 'react'
import { ArrowDown, ArrowUp, Plus, Trash2 } from 'lucide-react'
import type { ContentDocument, ContentNode } from '@shared/models'
import { Button } from '@/components/ui/button'
import { bankData } from '../model/useBank'
import { reorder,plainTextContent } from '../model/editor'
import { field } from './common'
import { EditorSelect } from './editorSelect'
export type PickMedia = (kind: 'image'|'audio', accept: (id: string)=>void, opener?: HTMLButtonElement) => void
const kinds: [Exclude<ContentNode['type'], 'ruby'>,string][] = [['text','Văn bản'],['paragraph','Đoạn văn'],['marked_text','Từ được đánh dấu'],['blank','Ô trống'],['star','Ô ★'],['line_break','Xuống dòng'],['table','Bảng'],['table_row','Hàng'],['table_cell','Ô trong bảng'],['image','Ảnh'],['audio','Âm thanh']]
function fresh(type: Exclude<ContentNode['type'], 'ruby'>): ContentNode {
  if (type==='text') return {type,text:''}
  if (type==='marked_text') return {type,id:`ref-${crypto.randomUUID()}`,text:''}
  if (type==='blank'||type==='star') return {type,id:`ref-${crypto.randomUUID()}`}
  if (type==='image'||type==='audio') return {type,asset_version_id:''}
  if (type==='line_break') return {type}
  return {type,children:[]}
}
export type ContentTool = 'blank' | 'marked_text'
export function ContentEditor({ value, onChange, onPick, label, depth=0, compact=false, tools=['blank','marked_text'], rows=4, mediaManaged=false, tablesManaged=false }: { value: ContentDocument; onChange:(value:ContentDocument)=>void; onPick:PickMedia; label:string; depth?:number; compact?:boolean; tools?:readonly ContentTool[]; rows?:number; mediaManaged?:boolean; tablesManaged?:boolean }) {
  const [kind,setKind]=useState<Exclude<ContentNode['type'], 'ruby'>>('text'), [expanded,setExpanded]=useState(false)
  const editorId=useId(), textarea=useRef<HTMLTextAreaElement|null>(null)
  const update=(index:number,node:ContentNode)=>onChange({blocks:value.blocks.map((old,i)=>i===index?node:old)})
  const optional=(index:number,node:ContentNode,key:'label'|'alt',text:string)=>{
    const copy={...node} as ContentNode & {label?:string;alt?:string}
    if(text) copy[key]=text; else delete copy[key]
    update(index,copy)
  }
  const textIndex=value.blocks.findIndex(node=>node.type==='text')
  const simpleManaged=(mediaManaged||tablesManaged)&&value.blocks.filter(node=>node.type==='text').length<=1&&value.blocks.every(node=>node.type==='text'||(mediaManaged&&(node.type==='image'||node.type==='audio'))||(tablesManaged&&node.type==='table'))
  const text=simpleManaged?(textIndex<0?'':(value.blocks[textIndex] as Extract<ContentNode,{type:'text'}>).text):plainTextContent(value)
  const changeText=(next:string)=>textIndex>=0?update(textIndex,{...value.blocks[textIndex],type:'text',text:next}):onChange({...value,blocks:[{type:'text',text:next},...value.blocks]})
  function insert(type:'blank'|'marked_text') {
    if(text===null)return
    const start=textarea.current?.selectionStart??text.length,end=textarea.current?.selectionEnd??start
    if(type!=='blank'&&start===end){textarea.current?.focus();return}
    const selected=text.slice(start,end)
    const node:ContentNode=type==='blank'?{type,id:`ref-${crypto.randomUUID()}`}:
      {type,id:`ref-${crypto.randomUUID()}`,text:selected,underline:true}
    const replacement:ContentNode[]=[...(start?[{type:'text' as const,text:text.slice(0,start)}]:[]),node,...(end<text.length?[{type:'text' as const,text:text.slice(end)}]:[])]
    onChange({...value,blocks:textIndex<0?[...replacement,...value.blocks]:value.blocks.flatMap((old,index)=>index===textIndex?replacement:[old])})
    setExpanded(true)
  }
  if(compact && !expanded && text!==null)return <div aria-label={label} className="space-y-2">
    <textarea ref={textarea} aria-label={`${label} văn bản 1`} className={field} rows={rows} value={text} onChange={event=>changeText(event.target.value)}/>
    <div className="flex flex-wrap gap-1">{tools.includes('blank')&&<Button type="button" size="sm" variant="ghost" onMouseDown={event=>event.preventDefault()} onClick={()=>insert('blank')}>Chèn ô trống</Button>}{tools.includes('marked_text')&&<Button type="button" size="sm" variant="ghost" title="Chọn từ trong ô nhập trước khi bấm" onMouseDown={event=>event.preventDefault()} onClick={()=>insert('marked_text')}>Gạch chân phần chọn</Button>}<Button type="button" size="sm" variant="ghost" onClick={()=>setExpanded(true)}>Định dạng nâng cao</Button></div>
  </div>
  return <div className="min-w-0 space-y-2" aria-label={label}>
    {value.blocks.map((node,index)=>(mediaManaged&&(node.type==='image'||node.type==='audio'))||(tablesManaged&&node.type==='table')?null:<details key={index} open={depth<2} className="min-w-0 rounded-lg border border-[#e8e3dc] bg-[#fcfbf8] p-3">
      <summary className="cursor-pointer text-xs font-semibold text-[#746f69]">{index+1}. {kinds.find(([type])=>type===node.type)?.[1] ?? 'Văn bản'}</summary>
      <div className="mt-3 min-w-0 space-y-2">
        {'text' in node && <textarea aria-label={`${label} văn bản ${index+1}`} className={field} rows={2} value={node.text} onChange={event=>update(index,{...node,text:event.target.value})}/>}
        {node.type==='ruby' && <textarea aria-label={`${label} văn bản ${index+1}`} className={field} rows={2} value={node.base} onChange={event=>update(index,{...node,base:event.target.value})}/>}
        {'id' in node && <details className="text-xs"><summary className="cursor-pointer text-muted-foreground">Mã liên kết nâng cao</summary><label className="mt-2 block">Mã đánh dấu<input className={`${field} mt-1`} value={node.id} onChange={event=>update(index,{...node,id:event.target.value})}/></label></details>}
        {(node.type==='marked_text'||node.type==='blank'||node.type==='star') && <label className="block text-xs">Nhãn hiển thị (tùy chọn)<input className={`${field} mt-1`} value={node.label??''} onChange={event=>optional(index,node,'label',event.target.value)}/></label>}
        {node.type==='marked_text' && <label className="flex gap-2 text-xs"><input type="checkbox" checked={node.underline??false} onChange={event=>update(index,{...node,underline:event.target.checked})}/>Gạch chân</label>}
        {(node.type==='image'||node.type==='audio') && <div><div className="flex flex-wrap items-center gap-2"><span className="text-xs text-muted-foreground">{node.asset_version_id?'Đã chọn tệp':'Chưa chọn tệp'}</span><Button type="button" size="sm" variant="outline" onClick={event=>onPick(node.type,id=>update(index,{...node,asset_version_id:id}),event.currentTarget)}>Chọn {node.type==='image'?'ảnh':'âm thanh'}</Button></div>{node.asset_version_id&&<><MediaPreview assetId={node.asset_version_id}/><details className="text-xs text-muted-foreground"><summary className="cursor-pointer">Thông tin tệp</summary><p className="break-all">{node.asset_version_id}</p></details></>}{node.type==='image'&&<input className={`${field} mt-2`} aria-label="Mô tả ảnh" placeholder="Mô tả ảnh" value={node.alt??''} onChange={event=>optional(index,node,'alt',event.target.value)}/>}</div>}
        {'children' in node && <ContentEditor depth={depth+1} value={{blocks:node.children}} label={`${label} nội dung ${index+1}`} onPick={onPick} tools={tools} mediaManaged={mediaManaged} onChange={document=>update(index,{...node,children:document.blocks})}/>}
        <div className="flex justify-end gap-1"><Button type="button" size="icon" variant="ghost" aria-label="Đưa nội dung lên" disabled={!index} onClick={()=>onChange({blocks:reorder(value.blocks,index,index-1)})}><ArrowUp/></Button><Button type="button" size="icon" variant="ghost" aria-label="Đưa nội dung xuống" disabled={index===value.blocks.length-1} onClick={()=>onChange({blocks:reorder(value.blocks,index,index+1)})}><ArrowDown/></Button><Button type="button" size="icon" variant="ghost" aria-label="Xóa nội dung" onClick={()=>onChange({blocks:value.blocks.filter((_,i)=>i!==index)})}><Trash2/></Button></div>
      </div>
    </details>)}
    <div className="flex flex-wrap items-end gap-2"><div className="w-56 max-w-full"><EditorSelect id={`${editorId}-kind`} label={`${label} loại nội dung`} displayLabel="Loại nội dung" value={kind} options={kinds.filter(([value])=>!mediaManaged||(value!=='image'&&value!=='audio')).map(([value,label])=>({value,label}))} onChange={value=>setKind(value as Exclude<ContentNode['type'], 'ruby'>)}/></div><Button type="button" size="sm" variant="outline" onClick={()=>onChange({blocks:[...value.blocks,fresh(kind)]})}><Plus/>Thêm nội dung</Button>{depth===0&&tools.includes('blank')&&<Button type="button" size="sm" variant="ghost" onClick={()=>onChange({...value,blocks:[...value.blocks,fresh('blank')]})}>Chèn ô trống</Button>}</div>
  </div>
}
export function MediaPreview({ assetId, autoLoad=false, presentation='inline' }: { assetId:string; autoLoad?:boolean; presentation?:'inline'|'dialog' }) {
  const [revision,setRevision]=useState(autoLoad?1:0), [state,setState]=useState<{url:string;kind:'image'|'audio';error:string;loading:boolean}>({url:'',kind:'image',error:'',loading:false})
  useEffect(()=>{
    if(!revision) return
    let active=true, url=''
    setState({url:'',kind:'image',error:'',loading:true})
    // StrictMode dọn lượt khởi tạo đầu ngay lập tức. Bỏ qua lượt tải qua IPC ở lần đó.
    void Promise.resolve().then(()=>active?bankData(window.desktop.previewBankAsset({asset_id:assetId})):undefined).then(result=>{
      if(!result) return
      if(!active) return
      url=URL.createObjectURL(new Blob([new Uint8Array(result.bytes)],{type:result.metadata.media_type}))
      setState({url,kind:result.metadata.kind,error:'',loading:false})
    },error=>{if(active)setState({url:'',kind:'image',error:error instanceof Error?error.message:'Chưa thể xem trước tệp. Vui lòng thử lại.',loading:false})})
    return ()=>{active=false;if(url)URL.revokeObjectURL(url)}
  },[assetId,revision])
  return <div className="my-2 min-w-0">
    {(!autoLoad||state.error)&&<Button type="button" size="sm" variant="outline" disabled={state.loading} onClick={()=>setRevision(value=>value+1)}>{state.loading?'Đang tải…':state.error?'Thử lại':'Xem trước media'}</Button>}
    {autoLoad&&state.loading&&<p role="status" className="py-6 text-center text-sm text-muted-foreground">Đang tải tệp…</p>}
    {state.error&&<p role="alert" className="mt-3 text-sm text-destructive">{state.error}</p>}
    {state.url&&(state.kind==='image'?<img className={presentation==='dialog'?'mx-auto mt-4 max-h-[65vh] max-w-full rounded-lg object-contain':'mt-3 max-h-72 max-w-full rounded-lg object-contain'} src={state.url} alt="Xem trước media" onError={()=>setState(old=>({...old,error:'Không hiển thị được ảnh này.'}))}/>:<audio className={`mt-4 max-w-full ${presentation==='dialog'?'w-full':''}`} controls src={state.url} onError={()=>setState(old=>({...old,error:'Không phát được âm thanh này.'}))}/>)}
  </div>
}
export function ContentView({ document, composition = false }: { document:ContentDocument; composition?:boolean }) {
  const nodes=(items:ContentNode[])=>items.map((node,index)=>{
    if(node.type==='text')return <span key={index}>{node.text}</span>
    if(node.type==='marked_text')return <span key={index} className={node.underline?'underline underline-offset-4':''}>{node.text}{node.label&&<sup>{node.label}</sup>}</span>
    if(node.type==='ruby')return <span key={index}>{node.base}</span>
    if(node.type==='blank'||node.type==='star')return <span key={index} className="mx-1 inline-block min-w-8 border-b text-center">{node.type==='star'?'★':node.label||'　'}</span>
    if(node.type==='line_break')return <br key={index}/>
    if(node.type==='image'||node.type==='audio')return <MediaPreview key={`${index}:${node.asset_version_id}`} assetId={node.asset_version_id}/>
    if(node.type==='table')return <table key={index} className="my-2 border-collapse"><tbody>{nodes(node.children)}</tbody></table>
    if(node.type==='table_row')return <tr key={index}>{nodes(node.children)}</tr>
    if(node.type==='table_cell')return <td key={index} className="border p-2">{nodes(node.children)}</td>
    if(composition && node.type==='paragraph' && node.children.length===4 && node.children.every(child=>child.type==='blank'||child.type==='star'))return <span key={index} className="whitespace-nowrap" data-slot="composition-slots">{nodes(node.children)}</span>
    return <div key={index} className="my-1 whitespace-pre-wrap">{'children' in node?nodes(node.children):null}</div>
  })
  return <div className="min-w-0 break-words whitespace-pre-wrap text-sm leading-7">{nodes(document.blocks)}</div>
}
