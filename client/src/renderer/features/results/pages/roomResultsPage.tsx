import { useState } from "react";
import { Link, useParams } from "react-router";
import { ArrowLeft, RefreshCw, Search, UsersRound, Target, Trophy, CircleAlert } from "lucide-react";
import { useAuth } from "@/features/auth/hooks/useAuth";
import { PreviewNotice } from "@/features/exam/components/previewNotice";
import { formatResultDate, formatDuration } from "@/features/results/model/resultFormat";
import { PageHeader } from "@/components/layout/pageHeader";
import { PageSkeleton } from "@/components/layout/pageSkeleton";
import { Button } from "@/components/ui/button";
import { Badge } from "@/components/ui/badge";
import { Input } from "@/components/ui/input";
import { Card, CardContent } from "@/components/ui/card";
import { Table, TableHeader, TableBody, TableRow, TableHead, TableCell, TableCaption } from "@/components/ui/table";
import { useRoomResults } from "../model/useRoomResults";

export function RoomResultsPage(){
  const {examId=""}=useParams();
  const {state:auth}=useAuth();
  const {details,results,loading,error,reload}=useRoomResults(examId);
  const [search,setSearch]=useState("");
  const [page,setPage]=useState(1);
  const room=details?.room;
  const filtered=results.filter(r=>r.display_name.toLocaleLowerCase("vi-VN").includes(search.trim().toLocaleLowerCase("vi-VN")));
  const pages=Math.max(1,Math.ceil(filtered.length/8)),currentPage=Math.min(page,pages),start=(currentPage-1)*8;
  const percent=(correct:number,total:number)=>total>0?correct/total*100:0;
  const totalQuestions=results.reduce((n,r)=>n+r.question_count,0),correct=results.reduce((n,r)=>n+r.correct_count,0);
  const best=results.reduce((n,r)=>Math.max(n,percent(r.correct_count,r.question_count)),0);
  return <>
    <PageHeader title={room?`Kết quả phòng ${room.room_code}`:"Kết quả phòng thi"} compact
      actions={<><Button variant="outline" disabled={loading} onClick={()=>void reload()}><RefreshCw className={`size-4 ${loading?"animate-spin":""}`} />Tải lại</Button><Button variant="outline" asChild><Link to={examId.startsWith("preview-") ? "/app/rooms" : `/app/rooms/${examId}`}><ArrowLeft className="size-4" />Thông tin phòng</Link></Button></>} />
    <PreviewNotice examId={examId} />
    {error && room && <p role="alert" className="mt-4 text-sm text-primary">{error}</p>}
    {loading&&!room?<div className="mt-6"><PageSkeleton layout="history" header={false} label="Đang tải kết quả phòng thi" /></div>
    :error&&!room?<Card className="mt-6 border-[#e0cbc8] bg-white shadow-none"><CardContent className="pt-6"><div role="alert"><CircleAlert className="size-5 text-[#a53a3d]" /><h3 className="mt-3 font-semibold">Chưa tải được kết quả</h3><p className="mt-2 text-sm text-[#746f69]">{error}</p><Button variant="outline" className="mt-4" onClick={()=>void reload()}>Thử lại</Button></div></CardContent></Card>
    :room?.status!=="finished"?<Card className="mt-6 border-[#dfdbd4] bg-white shadow-none"><CardContent className="py-10 text-center"><h3 className="text-lg font-semibold">Kết quả chưa được công bố</h3><p className="mt-3 text-sm text-[#817b75]">Kết quả toàn phòng chỉ hiển thị sau khi bài thi kết thúc.</p><Button className="mt-5" variant="outline" asChild><Link to={examId.startsWith("preview-") ? "/app/rooms" : `/app/rooms/${examId}`}>Về thông tin phòng</Link></Button></CardContent></Card>
    :<>
      <section aria-label="Tổng quan kết quả phòng" className="mt-6 grid grid-cols-3 gap-4">{[
        {label:"Bài đã chấm",value:`${results.length} / ${room.member_count}`,icon:UsersRound},
        {label:"Tỷ lệ đúng toàn phòng",value:`${percent(correct,totalQuestions).toFixed(1)}%`,icon:Target},
        {label:"Tỷ lệ đúng cao nhất",value:results.length?`${best.toFixed(1)}%`:"—",icon:Trophy},
      ].map(({label,value,icon:Icon})=><Card key={label} className="gap-0 border-[#dfdbd4] bg-white py-0 shadow-none"><CardContent className="px-5 py-4"><p className="flex items-center justify-between gap-2 text-xs text-[#746f69]">{label}<Icon className="size-4 shrink-0 text-[#a53a3d]" /></p><p className="mt-3 text-2xl font-bold tabular-nums">{value}</p></CardContent></Card>)}</section>
      <section aria-label="Kết quả từng thành viên" className="mt-5 flex min-w-0 flex-1 flex-col overflow-hidden rounded-2xl border border-[#dfdbd4] bg-white [&>[data-slot=table-container]]:shrink-0">
        <div className="flex flex-wrap items-center justify-between gap-4 border-b border-[#eeeae4] px-5 py-4"><div><h3 className="text-base font-bold">Kết quả thành viên</h3><p className="mt-1 text-xs text-[#817b75]">Sắp xếp theo số câu đúng, từ cao xuống thấp.</p></div><div className="relative"><Search aria-hidden className="pointer-events-none absolute left-3 top-1/2 size-4 -translate-y-1/2 text-[#817b75]" /><Input aria-label="Tìm thành viên" placeholder="Tìm theo tên thành viên" value={search} onChange={e=>{setSearch(e.target.value);setPage(1);}} className="h-9 w-[240px] rounded-lg border-[#d9d5ce] bg-white pl-9 text-sm shadow-none" /></div></div>
        <Table className="min-w-[650px]"><TableCaption className="sr-only">Kết quả các thành viên sau khi phòng kết thúc</TableCaption><TableHeader className="bg-[#fcfbf8] [&_tr]:border-[#eeeae4]"><TableRow className="hover:bg-transparent">{["Thành viên","Số câu đúng","Tỷ lệ đúng","Thời gian làm","Nộp bài lúc"].map(label=><TableHead key={label} scope="col" className="px-5 py-3 text-xs text-[#817b75]">{label}</TableHead>)}</TableRow></TableHeader>
          <TableBody>{filtered.slice(start,start+8).map(result=><TableRow key={result.user_id} className={`border-[#eeeae4] hover:bg-[#fdfbf8] ${result.user_id===auth.user?.id?"bg-[#faf3ef]":""}`}>
            <TableHead scope="row" className="px-5 py-4 font-semibold text-[#35322f]"><span className="flex flex-wrap items-center gap-2">{result.display_name}{result.user_id===auth.user?.id&&<Badge variant="secondary" className="bg-[#f0e4e2] text-[#96383b]">Bạn</Badge>}{result.user_id===room.owner_id&&<Badge variant="outline" className="border-[#dfdbd4] text-[#746f69]">Chủ phòng</Badge>}</span></TableHead>
            <TableCell className="px-5 py-4 tabular-nums"><strong>{result.correct_count}</strong><span className="text-[#817b75]"> / {result.question_count}</span></TableCell>
            <TableCell className="px-5 py-4 font-semibold tabular-nums text-[#91363a]">{percent(result.correct_count,result.question_count).toFixed(1)}%</TableCell>
            <TableCell className="px-5 py-4 text-[#746f69]">{formatDuration(Math.max(0,result.submitted_at-result.started_at))}</TableCell>
            <TableCell className="px-5 py-4 text-[#746f69]">{formatResultDate(result.submitted_at)}</TableCell>
          </TableRow>)}{!filtered.length&&<TableRow><TableCell colSpan={5} className="py-12 text-center text-[#817b75]">{results.length?"Không tìm thấy thành viên phù hợp.":"Chưa có kết quả bài làm."}</TableCell></TableRow>}</TableBody>
        </Table>
        <div className="mt-auto flex shrink-0 flex-wrap items-center justify-between gap-3 border-t border-[#eeeae4] px-5 py-3 text-xs text-[#817b75]"><span>{filtered.length?`${start+1}–${Math.min(start+8,filtered.length)} / ${filtered.length} thành viên`:"0 thành viên"}</span><nav aria-label="Phân trang kết quả phòng" className="flex items-center gap-2"><Button size="sm" variant="ghost" disabled={currentPage===1} onClick={()=>setPage(currentPage-1)}>Trước</Button><span>{currentPage} / {pages}</span><Button size="sm" variant="ghost" disabled={currentPage===pages} onClick={()=>setPage(currentPage+1)}>Tiếp</Button></nav></div>
      </section>
    </>}
  </>;
}
