import { typeLabels } from '../model/editor'
import { bankEntryLabel,classifyBankPage } from '../model/classification'
import { useState } from 'react'
import { Link } from 'react-router'
import type { BankFilter, Difficulty, JlptLevel, QuestionTypeCode } from '@shared/models'
import { Button } from '@/components/ui/button'
import { Skeleton } from '@/components/ui/skeleton'
import { BankFilterSelect } from '../components/filterSelect'
import { updateBankFilter } from '../model/filters'
import { PageHeader } from '@/components/layout/pageHeader'
import { bankData,useBank,useBankRead } from '../model/useBank'
import { loadBankTopics } from '../model/catalog'
import { BankPager,ReadStatus,panel } from '../components/common'
export function BankPage(){
  const ops=useBank(),[filter,setFilter]=useState<BankFilter>({}),[offsets,setOffsets]=useState([0])
  const catalog=useBankRead(async()=>{
    const [topics,types]=await Promise.all([loadBankTopics(),bankData(window.desktop.getBankTypeCatalog({}))])
    return {topics,types:types.items}
  },[])
  const offset=offsets.at(-1)!,data=useBankRead(async signal=>{
    if(!catalog.data)return null
    const page=await bankData(window.desktop.listBankGroups({...updateBankFilter(filter),limit:12,offset}))
    return classifyBankPage(page,catalog.data.types,async id=>(await bankData(window.desktop.getBankGroup({group_id:id}))).group,signal,filter.entry_kind)
  },[filter,offset,catalog.data])
  function change(patch:Partial<BankFilter>){setFilter(old=>updateBankFilter(old,patch));setOffsets([0])}
  const difficulties=[1,2,3,4,5].map(value=>({value:String(value),label:String(value)}))
  const loading=data.loading||catalog.loading
  return <><PageHeader compact title="Ngân hàng câu hỏi" description="Quản lý câu đơn và nhóm câu hỏi dùng chung đoạn đọc, ảnh hoặc âm thanh." actions={<Link to="questions/new" className="rounded-lg bg-[#a53a3d] px-4 py-2.5 text-sm font-semibold text-white">Thêm câu hỏi</Link>}/>
    <div data-slot="bank-filters" className={`${panel} mt-6 grid gap-3 sm:grid-cols-2 ${filter.entry_kind?'xl:grid-cols-3':'xl:grid-cols-4'}`}>
      <BankFilterSelect id="bank-entry-kind" label="Loại nội dung" value={filter.entry_kind??'all'} options={[{value:'all',label:'Tất cả loại nội dung'},{value:'single',label:'Câu đơn'},{value:'group',label:'Nhóm câu hỏi'}]} onChange={value=>change({entry_kind:value==='all'?undefined:value as 'single'|'group'})}/>
      <BankFilterSelect id="bank-active" label="Trạng thái" value={filter.is_active===undefined?'all':String(filter.is_active)} options={[{value:'all',label:'Tất cả trạng thái'},{value:'true',label:'Đang bật'},{value:'false',label:'Đang tắt / nháp'}]} onChange={value=>change({is_active:value==='all'?undefined:value==='true'})}/>
      <BankFilterSelect id="bank-topic" label="Chủ đề" value={filter.topic_id===undefined?'all':String(filter.topic_id)} options={[{value:'all',label:'Tất cả chủ đề'},...(catalog.data?.topics.map(topic=>({value:String(topic.id),label:topic.name}))??[])]} onChange={value=>change({topic_id:value==='all'?undefined:Number(value)})}/>
      <BankFilterSelect id="bank-level" label="Trình độ" value={filter.jlpt_level===undefined?'all':filter.jlpt_level??'none'} options={[{value:'all',label:'Mọi trình độ'},{value:'none',label:'Chưa gắn trình độ'},...['N5','N4','N3','N2','N1'].map(value=>({value,label:value}))]} onChange={value=>change({jlpt_level:value==='all'?undefined:value==='none'?null:value as JlptLevel})}/>
      <BankFilterSelect id="bank-type" label="Dạng câu" value={filter.question_type===undefined?'all':filter.question_type??'none'} options={[{value:'all',label:'Mọi dạng câu'},{value:'none',label:'Chưa gắn dạng'},...(catalog.data?.types.map(type=>({value:type.code,label:typeLabels[type.code]??type.code}))??[])]} onChange={value=>change({question_type:value==='all'?undefined:value==='none'?null:value as QuestionTypeCode})}/>
      {filter.entry_kind!=='group'&&<BankFilterSelect id="bank-question-difficulty" label="Độ khó câu" value={filter.question_difficulty===undefined?'all':String(filter.question_difficulty)} options={[{value:'all',label:'Mọi độ khó câu'},...difficulties]} onChange={value=>change({question_difficulty:value==='all'?undefined:Number(value) as Difficulty})}/>}
      {filter.entry_kind!=='single'&&<BankFilterSelect id="bank-group-difficulty" label="Độ khó nhóm" value={filter.group_difficulty===undefined?'all':filter.group_difficulty===null?'none':String(filter.group_difficulty)} options={[{value:'all',label:'Mọi độ khó nhóm'},{value:'none',label:'Chưa gắn độ khó'},...difficulties]} onChange={value=>change({group_difficulty:value==='all'?undefined:value==='none'?null:Number(value) as Difficulty})}/>}
    </div>
    <div className="my-4 flex h-9 items-center justify-end gap-3">{loading&&data.data&&<span role="status" className="text-xs text-muted-foreground">Đang cập nhật…</span>}<Button size="sm" variant="outline" disabled={loading} onClick={data.reload}>Tải lại kho</Button></div>
    <ReadStatus loading={false} error={data.error||catalog.error} retry={()=>{data.reload();catalog.reload()}}/>
    {loading&&!data.data&&<div role="status" aria-label="Đang tải danh sách câu hỏi" className="grid gap-3 xl:grid-cols-2"><span className="sr-only">Đang tải danh sách câu hỏi</span>{[0,1,2,3,4,5].map(key=><div key={key} className="flex items-center justify-between gap-4 rounded-xl border border-[#dfdbd4] bg-white px-4 py-3" aria-hidden="true"><div className="w-1/2 space-y-2"><Skeleton className="h-5 w-32 motion-reduce:animate-none"/><Skeleton className="h-4 w-4/5 max-w-60 motion-reduce:animate-none"/></div><Skeleton className="h-9 w-24 shrink-0 motion-reduce:animate-none"/></div>)}</div>}
    {data.data&&data.data.items.length>0&&<div className="grid gap-3 xl:grid-cols-2">{data.data.items.map(group=><article key={group.id} className="flex min-w-0 flex-col gap-3 rounded-xl border border-[#dfdbd4] bg-white px-4 py-3 sm:flex-row sm:items-center sm:justify-between">
      <div className="min-w-0 flex-1 space-y-1">
        <div className="flex flex-wrap items-baseline gap-x-3 gap-y-1"><h3 className="text-sm font-semibold">{bankEntryLabel(group.id,group.entryKind)}</h3><span className="text-xs text-muted-foreground">{group.entryKind==='single'?(group.question_difficulty!=null?`Độ khó ${group.question_difficulty}`:'Chưa tải được độ khó'):<>{group.question_count} câu{group.entryKind==='group'&&group.difficulty!==null?` · Độ khó ${group.difficulty}`:''}</>}</span></div>
        <p className="text-xs text-muted-foreground">{group.entryKind==='unknown'?'Chưa xác định loại. Mở để kiểm tra.':!group.is_active?'Bật để dùng cho đề mới.':group.eligible_now?(group.jlpt_options_valid?'Sẵn sàng ra đề.':'Dùng được cho đề tùy chỉnh.'):'Chưa sẵn sàng ra đề.'}</p>
      </div>
      <div className="flex shrink-0 flex-wrap items-center justify-between gap-3 sm:justify-end"><span className="rounded-full bg-[#f2efeb] px-3 py-1 text-xs">{group.is_active?'Đang bật':'Đang tắt'}</span><div className="flex gap-2"><Button variant="outline" size="sm" aria-label={`${group.is_active?'Tắt':'Bật'} ${bankEntryLabel(group.id,group.entryKind)}`} disabled={ops.pending||ops.uncertain||data.loading} onClick={async()=>{if(await ops.write(()=>window.desktop.setBankGroupActive({group_id:group.id,is_active:!group.is_active})))data.reload()}}>{group.is_active?'Tắt':'Bật'}</Button><Link aria-label={`Chỉnh sửa ${bankEntryLabel(group.id,group.entryKind)}`} className="rounded-lg bg-[#a53a3d] px-3 py-2 text-sm font-semibold text-white" to={`groups/${group.id}`}>Chỉnh sửa</Link></div></div>
    </article>)}</div>}
    {!loading&&!data.error&&!catalog.error&&!data.data?.items.length&&<p className="py-12 text-center text-muted-foreground">Không có nội dung phù hợp với bộ lọc.</p>}
    {data.data&&<BankPager index={offsets.length-1} count={data.data.items.length} loading={loading} previous={()=>setOffsets(old=>old.slice(0,-1))} next={data.data.has_more?()=>setOffsets(old=>[...old,offset+data.data!.items.length]):null}/>}
  </>
}
