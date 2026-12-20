import { Table, TableHeader, TableBody, TableRow, TableHead, TableCell, TableCaption } from "@/components/ui/table";
import { ChevronLeft, ChevronRight, ArrowUpRight } from "lucide-react";
import type { Result } from "@shared/models";
import { Button } from "@/components/ui/button";
import { Pagination, PaginationContent, PaginationItem } from "@/components/ui/pagination";
import { formatDuration, formatResultDate, resultName, resultPercent, resultSeconds } from "../lib/format-result";
const pageSize=8;
export function HistoryTable({results,page,onPage,onSelect}:{results:Result[];page:number;onPage:(page:number)=>void;onSelect:(result:Result,opener:HTMLButtonElement)=>void}) {
  const start=(page-1)*pageSize;
  const totalPages=Math.max(1,Math.ceil(results.length/pageSize));
  return <section aria-label="Lịch sử bài làm" className="mt-5 overflow-hidden rounded-2xl border border-[#dfdbd4] bg-white">
    <div className="flex items-center justify-between gap-3 border-b border-[#eeeae4] px-5 py-4"><h3 className="text-base font-bold">Bài làm đã hoàn thành</h3><span className="text-xs text-[#817b75]">{results.length} bài</span></div>
    <Table className="w-full min-w-[720px] text-left text-sm">
      <TableCaption className="sr-only">Kết quả cá nhân, mới nhất trước</TableCaption>
      <TableHeader className="bg-[#fcfbf8] text-xs font-medium text-[#817b75] [&_tr]:border-[#eeeae4]"><TableRow>{["Bài thi","Nộp bài lúc","Số câu đúng","Tỷ lệ đúng","Thời gian làm",""].map((label,i)=><TableHead key={i} scope="col" aria-label={label || "Thao tác"} className="whitespace-nowrap px-5 py-3 font-medium text-[#817b75]">{label}</TableHead>)}</TableRow></TableHeader>
      <TableBody className="divide-y divide-[#eeeae4]">{results.slice(start,start+pageSize).map(result=><TableRow key={result.exam_id} className="border-[#eeeae4] hover:bg-[#fdfbf8]">
        <TableHead scope="row" className="px-5 py-4 font-semibold text-[#35322f]"><span className="block whitespace-nowrap">{resultName(result)}</span><span className="mt-1 block text-xs font-normal text-[#817b75]">{result.mode==="room"?"Thi phòng":"Luyện tập"}</span></TableHead>
        <TableCell className="whitespace-nowrap px-5 py-4 text-[#746f69]">{formatResultDate(result.submitted_at)}</TableCell>
        <TableCell className="whitespace-nowrap px-5 py-4 tabular-nums"><strong className="font-semibold">{result.correct_count}</strong><span className="text-[#817b75]"> / {result.question_count}</span></TableCell>
        <TableCell className="min-w-[110px] px-5 py-4"><span className="font-semibold tabular-nums text-[#91363a]">{resultPercent(result).toFixed(1)}%</span><div aria-hidden className="mt-1.5 h-1 w-16 overflow-hidden rounded-full bg-[#f0e9e5]"><div className="h-full rounded-full bg-[#a53a3d]" style={{width:`${resultPercent(result)}%`}} /></div></TableCell>
        <TableCell className="whitespace-nowrap px-5 py-4 text-[#746f69]">{formatDuration(resultSeconds(result))}</TableCell>
        <TableCell className="px-3 py-4"><Button size="sm" variant="ghost" aria-label={`Xem kết quả ${resultName(result)}`} onClick={event=>onSelect(result,event.currentTarget)}><ArrowUpRight className="size-4" /></Button></TableCell>
      </TableRow>)}</TableBody>
    </Table>
    <div className="flex flex-wrap items-center justify-between gap-3 border-t border-[#eeeae4] px-5 py-3 text-xs text-[#817b75]">
      <span>Hiển thị {start+1}–{Math.min(start+pageSize,results.length)} / {results.length} bài</span>
      <Pagination aria-label="Phân trang lịch sử" className="mx-0 w-auto">
        <PaginationContent>
          <PaginationItem><Button size="sm" variant="ghost" disabled={page===1} onClick={()=>onPage(page-1)}><ChevronLeft className="size-4" />Trước</Button></PaginationItem>
          {Array.from(new Set([1, page-1, page, page+1, totalPages].filter(value=>value>=1 && value<=totalPages))).sort((a,b)=>a-b).map((value,index,array)=><PaginationItem key={value} className="flex items-center gap-1">
            {index>0 && value-array[index-1]>1 && <span aria-hidden className="px-2">…</span>}
            <Button size="icon" variant={value===page?"default":"ghost"} aria-label={`Trang ${value}`} aria-current={value===page?"page":undefined} onClick={()=>onPage(value)}>{value}</Button>
          </PaginationItem>)}
          <PaginationItem><Button size="sm" variant="ghost" disabled={page===totalPages} onClick={()=>onPage(page+1)}>Tiếp<ChevronRight className="size-4" /></Button></PaginationItem>
        </PaginationContent>
      </Pagination>
    </div>
  </section>;
}
