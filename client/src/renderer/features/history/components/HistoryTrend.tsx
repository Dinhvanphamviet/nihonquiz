import { useEffect, useRef } from "react";
import { Chart, LineController, LineElement, PointElement, CategoryScale, LinearScale, Tooltip, Filler } from "chart.js";
import type { Result } from "@shared/models";
import { buildHistorySeries } from "../model/history-statistics";
import { resultDate } from "../lib/format-result";
Chart.register(LineController, LineElement, PointElement, CategoryScale, LinearScale, Tooltip, Filler);
export function HistoryTrend({results}:{results:Result[]}) {
  const canvas=useRef<HTMLCanvasElement>(null);
  const undated = results.filter(result => !resultDate(result.submitted_at)).length;
  useEffect(() => {
    if (!canvas.current) return;
    const data=buildHistorySeries(results);
    const chart=new Chart(canvas.current,{
      type:"line",
      data:{labels:data.map(d=>new Intl.DateTimeFormat("vi-VN",{day:"2-digit",month:"2-digit",year:"2-digit"}).format(d.date)),datasets:[
        {label:"Thi phòng",data:data.map(d=>d.room),borderColor:"#a53a3d",backgroundColor:"rgba(165,58,61,0.06)",pointBackgroundColor:"#a53a3d",spanGaps:true,fill:true},
        {label:"Luyện tập",data:data.map(d=>d.practice),borderColor:"#788568",backgroundColor:"rgba(120,133,104,0.04)",pointBackgroundColor:"#788568",spanGaps:true,borderDash:[5,3],fill:false},
      ]},
      options:{responsive:true,maintainAspectRatio:false,animation:false,interaction:{intersect:false,mode:"index"},
        elements:{line:{tension:0.25,borderWidth:2},point:{radius:4,hoverRadius:6,hitRadius:8}},
        scales:{y:{min:0,max:100,ticks:{stepSize:25,color:"#817b75",callback:value=>`${value}%`},border:{display:false},grid:{color:"#eeeae4"}},
          x:{ticks:{maxTicksLimit:7,maxRotation:0,color:"#817b75"},grid:{display:false},border:{display:false}}},
        plugins:{tooltip:{backgroundColor:"#35322f",padding:12,callbacks:{label:context=>`${context.dataset.label}: ${Number(context.raw).toFixed(1)}%`}}}},
    });
    const frame = requestAnimationFrame(() => { chart.resize(); chart.update("none"); });
    return () => { cancelAnimationFrame(frame); chart.destroy(); };
  },[results]);
  return <section className="min-w-0 rounded-2xl border border-[#dfdbd4] bg-white p-5">
    <div className="flex flex-wrap items-center justify-between gap-3"><h3 className="text-base font-bold">Tiến bộ qua các lần làm bài</h3>
      <div className="flex gap-4 text-xs text-[#746f69]"><span className="flex items-center gap-2"><i className="size-2 rounded-full bg-[#a53a3d]" />Thi phòng</span><span className="flex items-center gap-2"><i className="size-2 rounded-full bg-[#788568]" />Luyện tập</span></div></div>
    <p className="mt-2 text-xs leading-5 text-[#817b75]">Tỷ lệ đúng theo ngày, tính trên tổng số câu đã làm.</p>
    {undated > 0 && <p role="status" className="mt-2 text-xs leading-5 text-[#817b75]">{undated} bài chưa hiển thị được ngày trên biểu đồ. Các bài này vẫn có trong bảng và thống kê.</p>}
    <div className="relative mt-5 h-56"><canvas ref={canvas} role="img" aria-label="Biểu đồ tỷ lệ trả lời đúng theo ngày"><p>Đỏ trầm: thi phòng. Xanh ô liu: luyện tập. Xem kết quả từng bài trong bảng lịch sử.</p></canvas></div>
  </section>;
}
