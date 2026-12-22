import { Plus, Trash2 } from "lucide-react";
import { getQuestionPresentation } from "@/features/questions";
import type { ExamConfigInput } from "@shared/protocol";
import { Button } from "@/components/ui/button";
import { Label } from "@/components/ui/label";
import { Input } from "@/components/ui/input";
import { ToggleGroup, ToggleGroupItem } from "@/components/ui/toggle-group";
import { Table, TableHeader, TableBody, TableRow, TableHead, TableCell, TableCaption } from "@/components/ui/table";
import { ConfigSelect } from "./configSelect";
import { useExamConfiguration } from "../model/useExamConfiguration";
import type { ExamConfigDraft } from "../model/validation";
import { ExamConfigurationSummary } from "./examConfigurationSummary";
import { PageSkeleton } from "@/components/layout/pageSkeleton";

const field = "mt-2 block h-10 w-full min-w-0 box-border leading-5 rounded-lg border border-[#d9d5ce] bg-white px-3 text-sm font-normal text-[#35322f] shadow-none outline-none focus-visible:border-[#a53a3d] focus-visible:ring-2 focus-visible:ring-[#a53a3d]/15 disabled:bg-[#f4f1eb] disabled:text-[#999]";
const levels = ["N5", "N4", "N3", "N2", "N1"] as const;
const levelKeys = ["1", "2", "3", "4", "5"] as const;
const choiceClass = "h-9 w-full min-w-0 rounded-md border border-transparent px-3 text-sm font-semibold text-[#77716c] hover:bg-transparent data-[state=on]:border-[#e1d1cc] data-[state=on]:bg-white data-[state=on]:text-[#91363a] data-[state=on]:shadow-sm";

export function ExamConfigurationForm({onSubmit,purpose="room",blocked=false}:{onSubmit?:(config:ExamConfigInput)=>Promise<void>;purpose?:"room"|"practice";blocked?:boolean}) {
  const m=useExamConfiguration(onSubmit,blocked), {draft}=m;
  if (!m.catalog && !m.catalogError) return <div className="mt-6"><PageSkeleton layout="form" header={false} label="Đang tải cấu hình luyện tập" /></div>;
  return <form onSubmit={event=>void m.handleSubmit(event)} data-slot="exam-configuration" className="@container/config mt-6 min-w-0">
    <div data-slot="exam-configuration-grid" className="grid min-w-0 items-start gap-5 @min-[880px]/config:grid-cols-[minmax(0,1fr)_280px] @min-[1200px]/config:grid-cols-[minmax(0,1fr)_300px]">
      <fieldset disabled={m.busy} data-slot="room-creation-config" className="@container/fields min-w-0 overflow-hidden rounded-2xl border bg-card">
        <legend className="sr-only">Cấu hình luyện tập</legend>
        <div className="px-4 py-5 @min-[600px]/fields:px-6">
          <h3 className="text-lg font-bold">Cấu hình bài luyện tập</h3>
          <div className="mt-5 grid grid-cols-1 gap-5 @min-[480px]/fields:grid-cols-3">
            <ConfigSelect id="room-level" label="Trình độ" value={draft.level} disabled={m.busy} onChange={level=>m.update({level:level as ExamConfigDraft["level"]})} options={levels.map(level=>({value:level,label:level}))} />
            <ConfigSelect id="room-topic" label="Chủ đề" value={draft.topic||"all"} disabled={!m.catalog||m.busy} onChange={topic=>m.update({topic:topic==="all"?"":topic})} options={[{value:"all",label:"Tất cả chủ đề"},...(m.catalog?.topics.map(t=>({value:String(t.id),label:t.name}))??[])]} />
            <div><Label htmlFor="room-duration" className="text-sm font-semibold leading-5">Thời lượng</Label>
              <div className="relative mt-2"><Input id="room-duration" aria-label="Thời lượng (phút)" type="number" min="1" step="1" value={draft.minutes} onChange={e=>m.update({minutes:e.target.value})} className={field+" !mt-0 pr-16"} /><span className="pointer-events-none absolute inset-y-0 right-4 flex items-center text-xs text-muted-foreground">phút</span></div>
            </div>
          </div>
          {m.catalogError&&<div role="alert" className="mt-4 text-sm text-primary">{m.catalogError}<Button size="sm" variant="ghost" onClick={m.retry}>Thử lại</Button></div>}
          {!m.catalog&&!m.catalogError&&<p role="status" className="mt-4 text-xs text-muted-foreground">Đang tải danh mục…</p>}
        </div>
        <section aria-labelledby="question-allocation-title" className="border-t border-[#eeeae4] px-4 py-5 @min-[600px]/fields:px-6">
          <h3 id="question-allocation-title" className="text-base font-bold">Phân bổ câu hỏi</h3>
          <ToggleGroup type="single" value={draft.mode} disabled={m.busy} onValueChange={value=>{if(value)m.update({mode:value as ExamConfigDraft["mode"]});}} aria-label="Cách chọn câu hỏi" spacing={1} className="mt-3 grid w-full max-w-sm grid-cols-2 gap-1 rounded-lg bg-[#f3f0eb] p-1">
            <ToggleGroupItem value="total" className={choiceClass}>Theo độ khó</ToggleGroupItem>
            <ToggleGroupItem value="by_type" className={choiceClass}>Tự chọn dạng bài</ToggleGroupItem>
          </ToggleGroup>
          {draft.mode === "total" ? <>
            <p className="mt-3 text-sm leading-6 text-[#817b75]">Chọn số câu ở mỗi mức khó, hệ thống sẽ chọn câu phù hợp với trình độ.</p>
            <div className="mt-4">
              <Table className="w-full min-w-0 table-fixed text-sm">
                <TableCaption className="sr-only">Số câu theo năm mức độ khó</TableCaption>
                <TableHeader className="[&_tr]:border-0"><TableRow className="border-0 hover:bg-transparent"><TableHead scope="col" className="w-16 pb-2 text-left text-xs font-medium text-[#817b75]">Độ khó</TableHead>
                  {levelKeys.map(key => <TableHead key={key} scope="col" className="pb-2 text-center text-xs font-medium text-[#817b75]">Mức {key}</TableHead>)}
                </TableRow></TableHeader>
                <TableBody><TableRow className="border-0 hover:bg-transparent"><TableHead scope="row" className="pr-3 text-left text-sm font-semibold text-[#45413e]">Số câu</TableHead>
                  {levelKeys.map(key => <TableCell key={key} className="px-1.5 py-1.5">
                    <Input type="number" aria-label={`Số câu mức ${key}`} min="0" step="1" value={draft.counts[key]} onChange={e => m.update({ counts: { ...draft.counts, [key]: e.target.value } })} className={field + " !mt-0 text-center tabular-nums"} />
                  </TableCell>)}
                </TableRow></TableBody>
              </Table>
            </div>
            <p className="mt-4 text-right text-sm font-semibold text-[#45413e]">Tổng: <span className="text-[#91363a]">{m.total} câu</span></p>
          </> : <>
            <p className="mt-3 text-sm leading-6 text-[#817b75]">Chọn dạng bài, độ khó và số lượng. Bài đọc/nghe được lấy trọn nhóm.</p>
            {m.typesLoading && <p role="status" className="mt-4 text-sm text-[#817b75]">Đang tải dạng bài phù hợp…</p>}
            {m.typesError && <p role="alert" className="mt-4 text-sm text-[#a53a3d]">{m.typesError}<Button size="sm" variant="ghost" onClick={m.retry}>Thử lại</Button></p>}
            {!m.typesLoading && !m.typesError && m.types.length === 0 && <p className="mt-4 rounded-lg bg-[#f8f6f2] p-4 text-sm text-[#746f69]">Chưa có dạng bài phù hợp với bộ lọc này.</p>}
            <div className="mt-4 space-y-3">
              {draft.rows.map((row, index) => {
                const type = m.types.find(t => t.question_type === row.type);
                const count = type ? row.difficulty === "any" ? type.available_count : type[(`level_${row.difficulty}_count`) as keyof typeof type] as number : 0;
                return <div key={row.id} data-slot="type-quota-row" className="rounded-xl border border-[#e5e0d9] bg-[#fcfbf8] p-3.5">
                  <div className="grid min-w-0 grid-cols-[minmax(0,1fr)_minmax(0,1fr)_40px] items-end gap-3 @min-[600px]/fields:grid-cols-[minmax(0,1fr)_100px_86px_40px]">
                    <ConfigSelect className="col-span-full @min-[600px]/fields:col-span-1" id={`room-type-${row.id}`} label="Dạng bài" ariaLabel={`Dạng bài ${index+1}`} compact value={row.type} placeholder="Chọn dạng" disabled={m.typesLoading || m.busy} onChange={type=>m.patchRow(row.id,{type:type as typeof row.type})} options={m.types.map(t=>({value:t.question_type,label:getQuestionPresentation(t.question_type).title}))} />
                    <ConfigSelect id={`room-difficulty-${row.id}`} label="Độ khó" ariaLabel={`Độ khó dòng ${index+1}`} compact value={row.difficulty} disabled={m.busy} onChange={difficulty=>m.patchRow(row.id,{difficulty})} options={[{value:"any",label:"Bất kỳ"},...levelKeys.map(key=>({value:key,label:`Mức ${key}`}))]} />
                    <div><Label htmlFor={`room-quantity-${row.id}`} className="text-xs font-semibold leading-5">Số lượng</Label><Input id={`room-quantity-${row.id}`} aria-label={`Số lượng dòng ${index+1}`} type="number" min="1" step="1" value={row.quantity} onChange={e=>m.patchRow(row.id,{quantity:e.target.value})} className={field} /></div>
                    <Button variant="ghost" size="sm" aria-label={`Xóa dòng ${index + 1}`} className="h-10 w-10 px-2" onClick={() => m.update({ rows: draft.rows.filter(r => r.id !== row.id) })}><Trash2 className="size-4" /></Button>
                  </div>
                  {type && <p className="mt-2 text-xs text-[#817b75]">Đơn vị: <strong>{type.selection_unit === "group" ? "nhóm bài" : "câu"}</strong><span className="mx-2">·</span>{m.previewOnly ? "Kho mẫu:" : "Kho hiện có:"} {count} {type.selection_unit === "group" ? "nhóm" : "câu"}</p>}
                </div>;
              })}
            </div>
            <Button variant="outline" size="sm" className="mt-3" disabled={m.typesLoading || !m.types.length} onClick={m.addRow}><Plus className="size-4" />Thêm dạng bài</Button>
          </>}
        </section>
      </fieldset>
      <ExamConfigurationSummary model={m} purpose={purpose} showSubmit={!!onSubmit} />
    </div>
  </form>
}
