import { useCallback, useEffect, useRef, useState } from "react";
import { Link, Navigate, useParams } from "react-router";
import { ArrowLeft, ArrowRight, CheckCircle2, Clock3, RefreshCw } from "lucide-react";
import { useExamGateway, type ExamSession } from "@/features/exam/model/gateway";
import { PreviewNotice } from "@/features/exam/components/previewNotice";
import { formatDuration, formatResultDate } from "@/features/results/model/resultFormat";
import { resultReason } from "@/features/history/lib/format-result";
import { ReviewExamButton } from '@/features/history/components/reviewExamButton';
import { PageHeader } from "@/components/layout/pageHeader";
import { PageSkeleton } from "@/components/layout/pageSkeleton";
import { Button } from "@/components/ui/button";
import { Card, CardContent } from "@/components/ui/card";
import { Badge } from "@/components/ui/badge";

export function ExamResultPage(){
  const {examId=""}=useParams();
  const api=useExamGateway();
  const [session,setSession]=useState<ExamSession|null>(null);
  const [loading,setLoading]=useState(true);
  const [error,setError]=useState("");
  const generation=useRef(0);
  const reload=useCallback(async()=>{
    const request=++generation.current;setError("");setLoading(true);
    try {const next=await api.getExamState(examId);if(request===generation.current)setSession(next);}
    catch(e){if(request===generation.current)setError(e instanceof Error?e.message:"Không thể tải kết quả bài làm.");}
    finally{if(request===generation.current)setLoading(false);}
  },[examId,api]);
  useEffect(()=>{setSession(null);setLoading(true);const unsubscribe=api.subscribeRoomChanges(id=>{if(id===examId)void reload();});void reload();return()=>{generation.current++;unsubscribe();};},[examId,reload,api]);
  const exam=session?.exam,result=exam?.result;
  const room=session?.room_code;
  const backUrl=examId.startsWith("preview-") ? room ? "/app/rooms" : "/app/practice" : room?`/app/rooms/${examId}`:"/app/practice";
  if(!loading && !error && exam?.status==="running" && !result) return <Navigate to={`/app/${exam.mode==="practice"?"practice":"rooms"}/${examId}/exam`} replace />;
  const percent=result?result.correct_count/result.question_count*100:0;
  const unanswered=result?Math.max(0,result.question_count-(exam?.attempt.answer_count??0)):0;
  const wrong=result?Math.max(0,result.question_count-result.correct_count-unanswered):0;
  return <>
    <PageHeader title={exam?.mode==="practice"?"Kết quả luyện tập":"Kết quả bài thi"} compact actions={<Button variant="outline" asChild><Link to={backUrl}><ArrowLeft className="size-4" />{room?"Thông tin phòng":"Luyện tập"}</Link></Button>} />
    <PreviewNotice examId={examId} />
    {error && result && <p role="alert" className="mt-4 text-sm text-primary">{error}<Button variant="ghost" onClick={()=>void reload()}>Thử lại</Button></p>}
    {loading&&!session?<div className="mt-6"><PageSkeleton layout="result" header={false} label="Đang tải kết quả" /></div>
    :error&&!result?<Card className="mt-6 border-[#e0cbc8] bg-white shadow-none"><CardContent role="alert"><h3 className="font-semibold">Chưa tải được kết quả</h3><p className="mt-2 text-sm text-[#746f69]">{error}</p><Button className="mt-4" variant="outline" onClick={()=>void reload()}><RefreshCw className="size-4" />Thử lại</Button></CardContent></Card>
    :!result?<Card className="mt-6 border-[#dfdbd4] bg-white shadow-none"><CardContent><p className="text-sm text-[#746f69]">Bài thi chưa có kết quả.</p><Button className="mt-4" variant="outline" asChild><Link to={backUrl}>Quay lại</Link></Button></CardContent></Card>
    :<section data-slot="exam-result" aria-label="Kết quả bài làm cá nhân" aria-busy={loading} className="mt-6 w-full pb-6">
      <div className="grid items-stretch gap-5 min-[1200px]:grid-cols-[minmax(0,1.5fr)_minmax(300px,1fr)]">
        <Card className="min-w-0 gap-0 overflow-hidden rounded-2xl border-[#dfdbd4] bg-white py-0 shadow-none">
          <div className="flex flex-wrap items-center justify-between gap-3 border-b border-[#eeeae4] px-6 py-5">
            <h3 className="flex items-center gap-2.5 text-base font-semibold"><CheckCircle2 className="size-5 text-[#627d56]" />Bài làm đã hoàn thành</h3>
            <Badge variant="secondary" className="border-0 bg-[#f3f0eb] px-3 py-1 text-[#746f69]">{room?`Phòng ${room}`:"Luyện tập"}</Badge>
          </div>
          <CardContent className="flex flex-1 flex-col px-6 py-6 min-[1600px]:px-8 min-[1600px]:py-7">
            <p className="text-sm font-medium text-[#746f69]">Tỷ lệ trả lời đúng</p>
            <div className="mt-3 flex flex-wrap items-end justify-between gap-4">
              <p className="text-6xl font-bold leading-none tracking-[-0.05em] tabular-nums text-[#a53a3d] min-[1600px]:text-7xl">{percent.toFixed(1)}<span className="ml-1 text-3xl font-medium">%</span></p>
              <p className="pb-1 text-sm text-[#817b75]"><strong className="font-semibold tabular-nums text-[#45413e]">{result.correct_count} / {result.question_count}</strong> câu đúng</p>
            </div>
            <div aria-hidden className="mb-6 mt-5 h-2 overflow-hidden rounded-full bg-[#eee9e3]"><div className="h-full rounded-full bg-[#a53a3d]" style={{width:`${percent}%`}} /></div>
            <dl className="mt-auto grid grid-cols-3 gap-3">{[
              {label:"Đúng",value:result.correct_count,color:"text-[#627d56]",background:"bg-[#f2f5ee]"},
              {label:"Sai",value:wrong,color:"text-[#a53a3d]",background:"bg-[#f7efed]"},
              {label:"Chưa trả lời",value:unanswered,color:"text-[#746f69]",background:"bg-[#f5f3ef]"},
            ].map(({label,value,color,background})=><div key={label} className={`rounded-xl px-4 py-4 ${background}`}><dt className="text-xs text-[#746f69]">{label}</dt><dd className={`mt-2 text-3xl font-semibold tabular-nums ${color}`}>{value}</dd></div>)}</dl>
          </CardContent>
        </Card>
        <Card className="min-w-0 gap-0 overflow-hidden rounded-2xl border-[#dfdbd4] bg-white py-0 shadow-none">
          <div className="border-b border-[#eeeae4] px-6 py-5"><h3 className="text-base font-semibold">Thông tin bài làm</h3></div>
          <CardContent className="px-6 py-2">
            <dl className="divide-y divide-[#eeeae4] text-sm">{[
              ["Bài thi",room?`Phòng ${room}`:"Luyện tập cá nhân"],
              ["Số câu",`${result.question_count} câu`],
              ["Thời gian làm bài",formatDuration(Math.max(0,result.submitted_at-result.started_at))],
              ["Hoàn thành lúc",formatResultDate(result.submitted_at)],
              ["Lý do chốt bài",resultReason(result)],
            ].map(([label,value])=><div key={label} className="flex flex-wrap items-center justify-between gap-2 py-4"><dt className="text-[#817b75]">{label}</dt><dd className="font-medium tabular-nums text-[#45413e]">{value}</dd></div>)}</dl>
          </CardContent>
        </Card>
      </div>
      <Card className="mt-5 gap-0 rounded-2xl border-[#dfdbd4] bg-white py-0 shadow-none">
        <CardContent className="flex flex-wrap items-center justify-between gap-4 px-6 py-4">
          <p className="flex min-w-0 flex-[1_1_260px] items-start gap-2 text-sm leading-6 text-[#746f69]">
            {room&&exam?.status==="running"?<><Clock3 className="mt-1 size-4 shrink-0" /><span>Phòng vẫn đang thi. Kết quả toàn phòng hiển thị khi kết thúc.</span></>:<><CheckCircle2 className="mt-1 size-4 shrink-0 text-[#627d56]" /><span>Bài làm đã hoàn thành.</span></>}
          </p>
          <div className="flex flex-wrap items-center gap-3"><Button variant="outline" asChild><Link to="/app/history">Lịch sử làm bài</Link></Button>
            {!examId.startsWith('preview-') && <ReviewExamButton result={result} showUnavailableHint={false} />}
            {room&&exam?.status==="finished"?<Button asChild><Link to={`/app/rooms/${examId}/results`}>Kết quả phòng</Link></Button>:<Button asChild><Link to={backUrl}>{room?"Về phòng thi":"Về luyện tập"}<ArrowRight className="size-4" /></Link></Button>}
          </div>
        </CardContent>
      </Card>
    </section>}
  </>;
}
