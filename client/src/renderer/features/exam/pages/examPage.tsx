import {
  ArrowLeft,
  ArrowRight,
  LoaderCircle,
  LockKeyhole,
  Flag,
} from "lucide-react";
import { useState } from "react";
import { Link, Navigate, useParams } from "react-router";
import { ExamTimer } from "@/features/exam/model/gateway";

import { QuestionWorkspace } from "@/features/exam/components/questionWorkspace";
import { useQuestionMarks } from "@/features/exam/model/marks";
import { SubmitExamButton } from "@/features/exam/components/submitExamButton";
import { PageHeader } from "@/components/layout/pageHeader";
import { Button } from "@/components/ui/button";
import { ExitExamButton } from "../components/exitExamButton";
import { useExamMedia } from "../model/useExamMedia";
import { useExam } from "../model/useExam";
import { PreviewNotice } from "../components/previewNotice";

const sectionNames: Record<string, string> = {
  custom: "Bài thi tùy chỉnh",
  knowledge_reading: "Kiến thức ngôn ngữ & Đọc hiểu",
  vocabulary: "Từ vựng",
  grammar_reading: "Ngữ pháp & Đọc hiểu",
  listening: "Nghe hiểu",
};

export function ExamPage() {
  const { examId = "" } = useParams();
  const {marked,toggle:toggleMark}=useQuestionMarks(examId);
  const {
    data,
    error,
    saveError,
    loading,
    saving,
    submitting,
    now,
    remaining,
    sectionRemaining,
    closed,
    reload,
    choose,
    submit,
  } = useExam(examId);
  const [activePosition, setActivePosition] = useState<number | null>(null);
  const exam = data?.session.exam;
  const entries =
    data?.groups.flatMap((group) =>
      group.questions.map((question) => ({ group, question })),
    ) ?? [];
  const index = Math.max(
    0,
    entries.findIndex((entry) => entry.question.position === activePosition),
  );
  const entry = entries[index];
  const media = useExamMedia(examId, entry?.group, !closed);
  const answered = data ? Object.keys(data.answers).length : 0;
  const total = exam?.question_count ?? 0;
  const result = exam?.result;
  const disabled = closed || loading || saving || submitting;
  const backUrl = examId.startsWith("preview-") ? examId.includes("room") ? "/app/rooms" : "/app/practice" : data?.session.room_code
    ? `/app/rooms/${examId}`
    : "/app/practice";
  function goTo(position: number) {
    setActivePosition(position);
    document
      .querySelector('[data-slot="exam-question"]')
      ?.scrollIntoView({ block: "nearest", behavior: "smooth" });
  }

  if (!loading && exam?.mode === "room" && exam.status === "waiting" && !examId.startsWith("preview-"))
    return <Navigate to={`/app/rooms/${examId}`} replace />;
  if (result) return <Navigate to={`/app/${exam?.mode==="practice"?"practice":"rooms"}/${examId}/result`} replace />;

  return (
    <>
      <PageHeader
        title={
          data?.session.room_code
            ? `Bài thi ${data.session.room_code}`
            : "Luyện tập"
        }
        actions={exam?.status === "running" && !result
          ? <ExitExamButton disabled={saving || submitting || loading} onSubmit={submit} />
          : <Button variant="outline" asChild>
            <Link to={backUrl}>
              <ArrowLeft className="size-4" />
              {data?.session.room_code ? "Thông tin phòng" : "Luyện tập"}
            </Link>
          </Button>
        }
      />
      <PreviewNotice examId={examId} />
      {error && (
        <div
          role="alert"
          className="mt-6 rounded-xl border border-[#e0cbc8] bg-[#fffafa] p-5"
        >
          <p className="text-sm text-[#91363a]">{error}</p>
          <Button
            className="mt-3"
            variant="outline"
            size="sm"
            onClick={() => void reload()}
          >
            Thử lại
          </Button>
        </div>
      )}
      {!data && loading && (
        <p
          role="status"
          className="mt-8 flex items-center gap-2 text-sm text-[#746f69]"
        >
          <LoaderCircle className="size-4 animate-spin" />
          Đang tải bài thi…
        </p>
      )}
      {data && exam && !result && (
        <>
          {exam.sections.length > 1 && (
            <ol aria-label="Các phần thi" className="mt-4 flex flex-wrap gap-2">
              {exam.sections.map((section) => {
                const active =
                  section.position === exam.current_section_position;
                const passed =
                  exam.started_at !== null &&
                  now >=
                    exam.started_at +
                      section.start_offset_seconds +
                      section.duration_seconds;
                return (
                  <li
                    key={section.position}
                    aria-current={active ? "step" : undefined}
                    className={`flex items-center gap-2 rounded-lg border px-3 py-2 text-xs ${active ? "border-[#a53a3d] bg-[#f5eae8] font-semibold text-[#91363a]" : "border-[#e2ded7] text-[#817b75]"}`}
                  >
                    {!active && <LockKeyhole className="size-3" />}
                    {sectionNames[section.section_code]} ·{" "}
                    {active ? "Đang làm" : passed ? "Đã qua" : "Chưa mở"}
                  </li>
                );
              })}
            </ol>
          )}
          <div data-slot="exam-desktop-grid" className="mt-5 grid min-h-0 flex-1 grid-cols-[minmax(0,1fr)_220px] grid-rows-[minmax(0,1fr)] items-stretch gap-4 min-[1200px]:grid-cols-[minmax(0,1fr)_240px] min-[1600px]:grid-cols-[minmax(0,1fr)_280px] max-[900px]:grid-cols-[minmax(0,1fr)_200px]">
            <div data-slot="exam-workspace-card" className="flex min-h-0 min-w-0 flex-col overflow-hidden rounded-2xl border border-[#dfdbd4] bg-white">
              {entry ? (<>
                {media.pending && <p role="status">Đang tải ảnh và âm thanh…</p>}
                {media.failed && <div role="status">
                  Một số tệp ảnh hoặc âm thanh chưa tải được.{" "}
                  <Button variant="outline" size="sm" onClick={media.reload}>Tải lại tệp</Button>
                </div>}
                <QuestionWorkspace
                  embedded
                  key={`${exam.current_section_position}:${entry.question.position}`}
                  group={entry.group}
                  question={entry.question}
                  answers={data.answers}
                  assets={examId.startsWith("preview-") ? data.assets : media.assets}
                  disabled={disabled}
                  marked={marked.includes(entry.question.position)}
                  markDisabled={closed || loading || submitting}
                  onToggleMark={()=>toggleMark(entry.question.position)}
                  saving={saving}
                  saveError={saveError}
                  onSave={() => {
                    const selected = data.answers[entry.question.position];
                    if (selected !== undefined) void choose(entry.question.position, selected);
                  }}
                  onChoose={(option) =>
                    void choose(entry.question.position, option)
                  }
                  onClear={() => void choose(entry.question.position, null)}
                  onNavigate={goTo}
                />
              </>) : (
                <div
                  role="status"
                  className="rounded-xl border border-[#dfdbd4] bg-white p-8 text-sm text-[#746f69]"
                >
                  {loading
                    ? "Đang tải phần thi…"
                    : exam.status === "waiting" ? "Đang chờ chủ phòng bắt đầu bài thi." : exam.status === "finished" ? "Bài thi đã kết thúc. Kết quả sẽ hiển thị khi được công bố." : "Phần thi chưa có câu hỏi. Hãy tải lại hoặc quay về."}
                </div>
              )}
              {entries.length > 0 && (
                <div data-slot="exam-question-actions" className="mt-auto flex shrink-0 justify-between gap-3 border-t border-[#eeeae4] px-5 py-5 [@media(max-height:800px)]:py-3">
                  <Button
                    variant="outline"
                    disabled={index === 0 || loading || saving || submitting}
                    onClick={() => goTo(entries[index - 1].question.position)}
                  >
                    <ArrowLeft className="size-4" />
                    Câu trước
                  </Button>
                  <Button
                    variant="outline"
                    disabled={index === entries.length - 1 || loading || saving || submitting}
                    onClick={() => goTo(entries[index + 1].question.position)}
                  >
                    Câu tiếp
                    <ArrowRight className="size-4" />
                  </Button>
                </div>
              )}
            </div>
            <aside
              aria-label="Điều hướng câu hỏi"
              className="flex min-h-0 min-w-0 flex-col overflow-hidden rounded-2xl border border-[#dfdbd4] bg-white p-5 max-[1100px]:px-3 [@media(max-height:800px)]:py-3"
            >
              <div className="mb-4 shrink-0 border-b border-[#eeeae4] pb-3">
                <p className="mb-3 text-sm font-medium text-[#746f69]">Thời gian còn lại</p>
                {exam.deadline_at !== null && (
                  <ExamTimer remaining={remaining} deadline={exam.deadline_at}
                    sectionRemaining={exam.sections.length > 1 ? sectionRemaining : undefined} />
                )}
                <p className="mt-3 text-xs leading-5 tabular-nums text-[#817b75]">{total} câu · {Math.round(exam.config.duration_seconds / 60)} phút</p>
              </div>
              <h3 className="text-base font-bold">Tiến độ làm bài</h3>
              <p className="mt-2 text-sm text-[#746f69]">
                Đã trả lời{" "}
                <strong className="text-[#35322f]">
                  {answered}/{total}
                </strong>{" "}
                câu
              </p>
              <div
                role="progressbar"
                aria-label="Tiến độ trả lời"
                aria-valuenow={answered}
                aria-valuemin={0}
                aria-valuemax={total || 1}
                className="mt-3 h-2 overflow-hidden rounded-full bg-[#eee9e3]"
              >
                <div
                  className="h-full rounded-full bg-[#a53a3d] transition-[width]"
                  style={{ width: `${total ? (answered / total) * 100 : 0}%` }}
                />
              </div>

              <p className="mt-4 text-xs text-[#817b75]">
                Câu hỏi phần hiện tại
              </p>
              <nav
                aria-label="Chọn câu hỏi"
                className="mb-3 mt-3 grid min-h-0 flex-1 auto-rows-min grid-cols-5 content-start gap-2 overflow-y-auto overscroll-contain p-1"
              >
                {entries.map(({ question }) => (
                  <Button variant="outline" size="icon"
                    key={question.position}
                    type="button"
                    disabled={loading || saving || submitting}
                    aria-label={`Câu ${question.position}${data.answers[question.position] !== undefined ? ", đã trả lời" : ", chưa trả lời"}${marked.includes(question.position) ? ", đã đánh dấu" : ""}`}
                    aria-current={
                      entry?.question.position === question.position
                        ? "true"
                        : undefined
                    }
                    onClick={() => goTo(question.position)}
                    className={`relative h-9 w-full p-0 min-h-9 rounded-lg border text-xs font-semibold focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-[#a53a3d]/35 ${entry?.question.position === question.position ? "border-[#a53a3d] bg-[#a53a3d] text-white hover:bg-[#8e3034] hover:text-white" : data.answers[question.position] !== undefined ? "border-[#d9c1bd] bg-[#f5eae8] text-[#91363a]" : "border-[#dfdbd4] bg-[#fcfbf8] text-[#746f69]"}`}
                  >
                    {question.position}
                    {marked.includes(question.position) && <Flag aria-hidden="true" className={`pointer-events-none absolute -right-1 -top-1 size-[18px] fill-current ${entry?.question.position===question.position?"text-white":"text-[#9a702e]"}`} />}
                  </Button>
                ))}
              </nav>
              <ul aria-label="Chú thích trạng thái câu hỏi" className="mb-5 grid shrink-0 gap-2 text-xs text-[#746f69]">
                <li className="flex items-center gap-2"><span aria-hidden="true" className="size-4 shrink-0 rounded border border-[#dfdbd4] bg-[#fcfbf8]" />Chưa trả lời</li>
                <li className="flex items-center gap-2"><span aria-hidden="true" className="size-4 shrink-0 rounded border border-[#d9c1bd] bg-[#f5eae8]" />Đã trả lời</li>
                <li className="flex items-center gap-2"><span aria-hidden="true" className="size-4 shrink-0 rounded border border-[#a53a3d] bg-[#a53a3d]" />Đang xem</li>
              </ul>
              <div data-slot="exam-submit-actions" className="mt-auto shrink-0 border-t border-[#eeeae4] pt-5 [@media(max-height:800px)]:pt-3">
                <SubmitExamButton
                  answered={answered}
                  total={total}
                  disabled={disabled || submitting || !entry}
                  onSubmit={submit}
                />
              </div>
            </aside>
          </div>
        </>
      )}
    </>
  );
}
