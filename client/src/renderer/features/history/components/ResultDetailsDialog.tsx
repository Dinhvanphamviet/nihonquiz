import { Link } from "react-router";
import { Button } from "@/components/ui/button";
import type { Result } from "@shared/models";
import { Dialog, DialogContent, DialogHeader, DialogTitle, DialogDescription } from "@/components/ui/dialog";
import { formatDuration, formatResultDate, resultName, resultPercent, resultSeconds, resultReason } from "../lib/format-result";
export function ResultDetailsDialog({ result, onClose, returnFocus }: { result: Result | null; onClose: () => void; returnFocus: () => void }) {
  return <Dialog open={!!result} onOpenChange={open => { if (!open) onClose(); }}>
    <DialogContent onCloseAutoFocus={event => { event.preventDefault(); returnFocus(); }}>
      <DialogHeader><DialogTitle>Kết quả bài làm</DialogTitle><DialogDescription>{result ? resultName(result) : ""}</DialogDescription></DialogHeader>
      {result && <>
        <div className="mt-5 rounded-xl bg-[#f4eeea] px-5 py-5">
          <p className="text-sm text-[#746f69]">Tỷ lệ trả lời đúng</p>
          <p className="mt-2 text-4xl font-bold tabular-nums text-[#a53a3d]">{resultPercent(result).toFixed(1)}<span className="ml-1 text-xl">%</span></p>
          <p className="mt-2 text-sm text-[#57524e]">{result.correct_count} / {result.question_count} câu đúng</p>
        </div>
        <dl className="mt-4 divide-y divide-[#eeeae4] text-sm">{[
          ["Chế độ", result.mode === "room" ? "Thi phòng" : "Luyện tập"],
          ["Bắt đầu", formatResultDate(result.started_at)], ["Nộp bài", formatResultDate(result.submitted_at)],
          ["Thời gian làm bài", formatDuration(resultSeconds(result))],
          ["Hình thức nộp", resultReason(result)],
        ].map(([label,value]) => <div key={label} className="flex justify-between gap-4 py-3"><dt className="text-[#817b75]">{label}</dt><dd className="text-right font-medium">{value}</dd></div>)}</dl>
        {result.mode === "practice" && <Button asChild className="mt-4">
          <Link to={"/app/practice/" + result.exam_id + "/review"}>Xem lại từng câu</Link>
        </Button>}
        <p className="mt-3 text-xs leading-5 text-[#817b75]">Câu chưa trả lời được tính là sai. Kết quả là số câu đúng, chưa quy đổi sang thang điểm JLPT.</p>
      </>}
    </DialogContent>
  </Dialog>;
}
