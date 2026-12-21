import { ArrowRight, LoaderCircle } from "lucide-react";
import { getQuestionPresentation } from "@/features/questions";
import { Button } from "@/components/ui/button";
import type { useExamConfiguration } from "../model/useExamConfiguration";

export function ExamConfigurationSummary({ model: m, purpose, showSubmit }: { model: ReturnType<typeof useExamConfiguration>; purpose:"room"|"practice"; showSubmit:boolean }) {
  const { draft } = m;
  const topic = m.catalog?.topics.find(t => String(t.id) === draft.topic)?.name;
  const quantities = draft.rows.map(row => ({ row, type: m.types.find(t => t.question_type === row.type) }));
  const questions = quantities.filter(item => item.type?.selection_unit === "question")
    .reduce((n, item) => n + Math.max(0, Number(item.row.quantity) || 0), 0);
  const groups = quantities.filter(item => item.type?.selection_unit === "group")
    .reduce((n, item) => n + Math.max(0, Number(item.row.quantity) || 0), 0);

  return (
    <aside aria-label={purpose==="room"?"Tóm tắt phòng thi":"Tóm tắt luyện tập"} className="min-w-0 self-start overflow-hidden @min-[880px]/config:sticky @min-[880px]/config:top-0 rounded-2xl border border-[#dfdbd4] bg-[#fcfbf8]">
      <div className="p-5">
        <h3 className="text-sm font-semibold text-[#746f69]">{purpose==="room"?"Xem lại trước khi tạo":"Tóm tắt bài luyện tập"}</h3>
        <p className="mt-4 text-xl font-bold tracking-tight text-[#292725]">{draft.level} <span className="mx-1 font-normal text-[#b3aaa0]">·</span> {m.minutes} phút</p>
        <p className="mt-1.5 text-sm text-[#817b75]">{draft.mode === "total" ? "Theo độ khó" : "Theo dạng bài"}</p>
        {draft.mode === "total"
          ? <p className="mt-5 text-3xl font-bold tabular-nums text-[#91363a]">{m.total}<span className="ml-2 text-sm font-medium text-[#746f69]">câu hỏi</span></p>
          : <div className="mt-5 flex flex-wrap gap-x-5 gap-y-2 text-lg font-bold tabular-nums text-[#91363a]">
              <span>{questions} <span className="text-sm font-medium text-[#746f69]">câu độc lập</span></span>
              <span>{groups} <span className="text-sm font-medium text-[#746f69]">nhóm bài</span></span>
            </div>}
        {topic && <p className="mt-3 break-words text-xs leading-5 text-[#817b75]">Chủ đề: {topic}</p>}
      </div>
      <div className="border-t border-[#e8e3dc] px-5 py-4">
        <h4 className="text-xs font-semibold uppercase tracking-wide text-[#817b75]">{draft.mode === "total" ? "Phân bố độ khó" : "Dạng bài đã chọn"}</h4>
        {draft.mode === "total" ? (
          <dl className="mt-3 space-y-2.5 text-sm">
            {Object.entries(draft.counts).filter(([, value]) => Number(value) > 0).map(([key, value]) =>
              <div key={key} className="flex justify-between gap-3"><dt className="text-[#746f69]">Mức {key}</dt><dd className="font-semibold tabular-nums">{value} câu</dd></div>)}
            {!Object.values(draft.counts).some(value => Number(value) > 0) && <p className="text-xs text-[#817b75]">Chưa có câu hỏi.</p>}
          </dl>
        ) : (
          <ul className="mt-3 space-y-3 text-sm">
            {quantities.filter(item => item.type).map(({ row, type }) =>
              <li key={row.id} className="flex items-start justify-between gap-3">
                <div className="min-w-0"><p className="break-words text-[#45413e]">{getQuestionPresentation(type!.question_type).title}</p>
                  <p className="mt-0.5 text-xs text-[#817b75]">{row.difficulty === "any" ? "Bất kỳ độ khó" : `Mức ${row.difficulty}`}</p>
                </div>
                <span className="shrink-0 text-right font-semibold tabular-nums">{row.quantity || "0"} {type!.selection_unit === "group" ? "nhóm" : "câu"}</span>
              </li>)}
            {!quantities.some(item => item.type) && <li className="text-xs text-[#817b75]">Chưa chọn dạng bài.</li>}
          </ul>
        )}
      </div>
      {(showSubmit || m.error || m.validationError) && <div className="border-t border-[#e8e3dc] p-6">
        {m.error && <p role="alert" className="mb-4 rounded-lg border border-[#e0cbc8] bg-[#fffafa] p-3 text-sm leading-6 text-[#a53a3d]">{m.error}</p>}
        {!m.error && m.validationError && <p className="mb-4 text-xs leading-5 text-[#817b75]">{m.validationError}</p>}
        {showSubmit && <Button type="submit" className="h-10 w-full" disabled={!m.canSubmit}>
          {m.busy ? <LoaderCircle className="size-4 animate-spin" /> : <ArrowRight className="size-4" />}
          {m.busy ? purpose==="room"?"Đang tạo phòng…":"Đang chuẩn bị…" : purpose==="room"?"Tạo phòng thi":"Bắt đầu luyện tập"}
        </Button>}
      </div>}
    </aside>
  );
}