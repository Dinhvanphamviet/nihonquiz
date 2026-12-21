import { Clock3 } from "lucide-react";
export function formatExamTime(seconds: number) {
  const value = Math.max(0, Math.floor(seconds));
  const hh = Math.floor(value / 3600), mm = Math.floor(value % 3600 / 60), ss = value % 60;
  return [ ...(hh ? [hh] : []), mm, ss ].map(n => String(n).padStart(2, "0")).join(":");
}
export function ExamTimer({ remaining, deadline, sectionRemaining }: { remaining: number; deadline: number; sectionRemaining?: number }) {
  return <div data-slot="exam-deadline" data-deadline={new Date(deadline * 1000).toISOString()} className="text-left">
    <div role="timer" aria-label="Thời gian còn lại" data-slot="exam-countdown" data-seconds={remaining}
      className={`flex items-center gap-2.5 ${remaining <= 60 ? "text-[#a53a3d]" : "text-[#35322f]"}`}>
      <span aria-hidden="true" className={`grid size-8 shrink-0 place-items-center rounded-lg ${remaining <= 60 ? "bg-[#f5eae8]" : "bg-[#f6f3ee] text-[#817b75]"}`}><Clock3 className="size-4" /></span>
      <span className="font-mono text-[clamp(1.5rem,2.2vw,2rem)] font-semibold leading-none tracking-[-0.04em] tabular-nums">{formatExamTime(remaining)}</span>
    </div>
    {sectionRemaining !== undefined && <p className="mt-3 text-xs leading-5 text-[#746f69]">Phần hiện tại: <span className="font-medium tabular-nums text-[#57524e]">{formatExamTime(sectionRemaining)}</span></p>}
  </div>;
}
