import { useMemo, useRef, useState } from "react";
import { BookOpenCheck, ChartNoAxesCombined, CircleAlert, Clock3, History, RefreshCw, Target, Trophy, UsersRound } from "lucide-react";
import type { Result } from "@shared/models";
import { useAuth } from "@/features/auth/hooks/useAuth";
import { ResultDetailsDialog } from "../components/ResultDetailsDialog";
import { formatDuration } from "../lib/format-result";
import { Button } from "@/components/ui/button";
import { PageHeader } from "@/components/layout/pageHeader";
import { filterHistory, summarizeHistory, type HistoryMode, type HistoryPeriod } from "../model/history-statistics";
import { useExamHistory } from "../model/useExamHistory";
import { HistoryTrend } from "../components/HistoryTrend";
import { HistoryTable } from "../components/HistoryTable";
import { HistoryFilters } from "../components/HistoryFilters";

export function ExamHistoryPage() {
  const {state}=useAuth();
  const {results,loading,error,reload,loaded}=useExamHistory();
  const [mode,setMode]=useState<HistoryMode>("all");
  const [period,setPeriod]=useState<HistoryPeriod>("all");
  const [page,setPage]=useState(1);
  const [selected,setSelected]=useState<Result|null>(null);
  const resultOpener=useRef<HTMLButtonElement|null>(null);
  function returnResultFocus() {
    const opener = resultOpener.current;
    if (opener?.isConnected && !opener.disabled) opener.focus();
  }
  const filtered=useMemo(()=>filterHistory(results,mode,period),[results,mode,period]);
  const stats=useMemo(()=>summarizeHistory(filtered),[filtered]);
  function refresh(){ setPage(1);setSelected(null);reload(); }
  return <>
    <PageHeader title="Lịch sử & thống kê" compact actions={<Button variant="outline" disabled={loading} onClick={refresh}><RefreshCw className={`size-4 ${loading?"animate-spin":""}`} />Tải lại</Button>} />
    <HistoryFilters mode={mode} period={period} onModeChange={value=>{setMode(value);setPage(1);}} onPeriodChange={value=>{setPeriod(value);setPage(1);}} />
    {loading ? <div role="status" className="mt-5 space-y-5"><p className="text-sm text-[#817b75]">Đang tải toàn bộ lịch sử… {loaded > 0 ? `${loaded} bài` : ""}</p><div className="grid grid-cols-2 gap-4 xl:grid-cols-4">{[1,2,3,4].map(i=><div key={i} className="h-28 animate-pulse rounded-xl border border-[#e8e3dc] bg-white" />)}</div><div className="h-72 animate-pulse rounded-2xl border border-[#e8e3dc] bg-white" /></div>
    : error ? <div role="alert" className="mt-5 rounded-xl border border-[#e0cbc8] bg-white p-6"><CircleAlert className="size-5 text-[#a53a3d]" /><h3 className="mt-3 font-semibold">Chưa tải được lịch sử</h3><p className="mt-2 text-sm text-[#746f69]">{error}</p><Button variant="outline" size="sm" className="mt-4" onClick={refresh}>Thử lại</Button></div>
    : !filtered.length ? <section className="mt-5 grid min-h-80 place-items-center rounded-2xl border border-[#dfdbd4] bg-white p-6 text-center"><div><History className="mx-auto size-8 text-[#a53a3d]" /><h3 className="mt-4 text-lg font-semibold">{results.length?"Không có bài làm phù hợp":"Chưa có lịch sử làm bài"}</h3><p className="mx-auto mt-2 max-w-md text-sm leading-6 text-[#817b75]">{results.length?"Thử chọn chế độ khác hoặc mở rộng khoảng thời gian.":"Kết quả thi phòng và luyện tập sẽ xuất hiện tại đây sau khi bạn nộp bài."}</p>{!!results.length && <Button className="mt-4" variant="outline" onClick={()=>{setMode("all");setPeriod("all");setPage(1);}}>Xóa bộ lọc</Button>}</div></section>
    : <>
      <section aria-label="Thống kê bài làm" className="mt-5 grid grid-cols-2 gap-4 xl:grid-cols-4">{[
        {label:"Bài đã hoàn thành",value:String(stats.count),detail:`${filtered.filter(r=>r.mode==="room").length} thi phòng · ${filtered.filter(r=>r.mode==="practice").length} luyện tập`,icon:ChartNoAxesCombined},
        {label:"Tỷ lệ đúng tổng thể",value:`${stats.percent.toFixed(1)}%`,detail:`${stats.correct} / ${stats.questions} câu đúng`,icon:Target},
        {label:"Kết quả tốt nhất",value:`${stats.best.toFixed(1)}%`,detail:"Tỷ lệ đúng cao nhất trong một bài",icon:Trophy},
        {label:"Thời gian làm bài",value:formatDuration(stats.seconds),detail:"Tổng thời gian từ bắt đầu đến nộp",icon:Clock3},
      ].map(({label,value,detail,icon:Icon})=><article key={label} className="min-w-0 rounded-xl border border-[#dfdbd4] bg-white px-5 py-4"><p className="flex items-center justify-between gap-2 text-xs text-[#746f69]">{label}<Icon className="size-4 shrink-0 text-[#a53a3d]" /></p><p className="mt-3 text-2xl font-bold tabular-nums tracking-tight text-[#35322f]">{value}</p><p className="mt-2 text-xs leading-5 text-[#817b75]">{detail}</p></article>)}</section>
      <div className="mt-5 grid items-stretch gap-5 min-[1350px]:grid-cols-[minmax(0,2fr)_minmax(270px,1fr)]">
        <HistoryTrend results={filtered} />
        <section className="rounded-2xl border border-[#dfdbd4] bg-white p-5"><h3 className="text-base font-bold">Theo chế độ</h3><p className="mt-2 text-xs leading-5 text-[#817b75]">Cùng bộ lọc thời gian đang chọn.</p>
          <div className="mt-5 space-y-6">{([['room','Thi phòng',UsersRound],['practice','Luyện tập',BookOpenCheck]] as const).map(([value,label,Icon])=>{const summary=summarizeHistory(filtered.filter(r=>r.mode===value));return <div key={value}><div className="flex items-center justify-between gap-3 text-sm"><span className="flex items-center gap-2 font-semibold"><Icon className="size-4 text-[#a53a3d]" />{label}</span><span className="text-xs text-[#817b75]">{summary.count} bài</span></div><div className="mt-3 flex items-center justify-between text-xs text-[#746f69]"><span>{summary.count?`${summary.correct} / ${summary.questions} câu đúng`:"Chưa có dữ liệu"}</span><strong className="text-sm font-semibold tabular-nums">{summary.count?`${summary.percent.toFixed(1)}%`:"—"}</strong></div><div aria-hidden className="mt-2 h-1.5 overflow-hidden rounded-full bg-[#f2eeea]"><div className={`h-full rounded-full ${value==="room"?"bg-[#a53a3d]":"bg-[#788568]"}`} style={{width:`${summary.percent}%`}} /></div></div>;})}</div>
          <p className="mt-6 border-t border-[#eeeae4] pt-4 text-xs leading-5 text-[#817b75]">Thống kê chỉ gồm bài đã nộp. Tỷ lệ đúng chưa quy đổi sang thang điểm JLPT.</p>
        </section>
      </div>
      <HistoryTable results={filtered} page={Math.min(page,Math.ceil(filtered.length/8))} onPage={setPage} onSelect={(result,opener)=>{resultOpener.current=opener;setSelected(result);}} />
    </>}
    {selected && results.includes(selected) && selected.user_id === state.user?.id && <ResultDetailsDialog result={selected} onClose={()=>setSelected(null)} returnFocus={returnResultFocus} />}
  </>;
}
