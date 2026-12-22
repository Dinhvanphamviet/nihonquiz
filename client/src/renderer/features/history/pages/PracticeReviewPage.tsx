import { useEffect, useState } from "react";
import { Link, useParams } from "react-router";
import { ArrowLeft } from "lucide-react";
import { Button } from "@/components/ui/button";
import { PageHeader } from "@/components/layout/pageHeader";
import { PageSkeleton } from "@/components/layout/pageSkeleton";
import { ContentDocumentView, contentText } from "@/features/questions";
import { learnerInstructions } from "@/features/questions/model/learnerInstructions";
import { useExamMedia } from "@/features/exam/model/useExamMedia";
import { loadPracticeReview } from "../model/loadPracticeReview";

export function PracticeReviewPage() {
  const { examId = "" } = useParams();
  return <PracticeReview key={examId} examId={examId} />;
}

function PracticeReview({ examId }: { examId: string }) {
  const [data, setData] = useState<Awaited<ReturnType<typeof loadPracticeReview>>>();
  const [error, setError] = useState("");
  const [retry, setRetry] = useState(0);
  const [index, setIndex] = useState(0);
  useEffect(() => {
    let active = true;
    void loadPracticeReview(window.desktop, examId).then(result => {
      if (active) setData(result);
    }).catch((cause: unknown) => {
      if (active) setError(cause instanceof Error ? cause.message : "Không thể tải bài luyện tập.");
    });
    return () => { active = false; };
  }, [examId, retry]);

  const entry = data?.questions[index];
  const media = useExamMedia(examId, entry?.group, !!entry, true);
  const selectedOption = entry?.question.options.find(option => option.position === entry.selected);
  const fills = entry?.question.target_ref_id && selectedOption?.presentation === "content"
    ? { [entry.question.target_ref_id]: contentText(selectedOption.content) }
    : undefined;

  return <>
    <PageHeader title={(data?.result.mode === 'room' ? "Xem lại bài thi #" : "Xem lại bài luyện tập #") + examId} compact actions={<Button asChild variant="outline">
      <Link to="/app/history"><ArrowLeft className="size-4" />Về lịch sử</Link>
    </Button>} />
    {error ? <div role="alert" className="mt-6 rounded-xl border bg-card p-5">
      <p>{error}</p>
      <Button variant="outline" className="mt-3" onClick={() => { setError(""); setRetry(value => value + 1); }}>Thử lại</Button>
    </div> : !data || !entry ? <div className="mt-6"><PageSkeleton layout="review" header={false} label="Đang tải bài làm" /></div> : <>
      <p className="mt-5 font-semibold">{data.result.correct_count} / {data.result.question_count} câu đúng</p>
      <nav aria-label="Chọn câu để xem lại" className="my-4 flex flex-wrap gap-2">
        {data.questions.map(({ question }, position) => <Button key={question.position} size="sm"
          variant={position === index ? "default" : "outline"} aria-current={position === index ? "true" : undefined}
          onClick={() => setIndex(position)}>Câu {question.position}</Button>)}
      </nav>

      <section aria-label={"Xem lại câu " + entry.question.position} data-slot="practice-review-question" className="min-w-0 flex-1 space-y-4 rounded-2xl border bg-card p-5 sm:p-6">
        <h2 className="text-lg font-bold">Câu {entry.question.position}</h2>
        {media.failed && <p role="status">Chưa tải được một số tệp. <Button variant="outline" size="sm" onClick={media.reload}>Tải lại tệp</Button></p>}
        <ContentDocumentView document={learnerInstructions(entry.group.instructions)} assets={media.assets} mediaPending={media.pending} />
        {entry.group.stimuli.map(stimulus => <div key={stimulus.position} className="rounded-lg bg-muted p-4">
          {stimulus.label && <p className="font-semibold">{stimulus.label}</p>}
          <ContentDocumentView document={stimulus.content} assets={media.assets} mediaPending={media.pending} fills={fills} />
        </div>)}
        <ContentDocumentView document={entry.question.prompt} assets={media.assets} mediaPending={media.pending} fills={fills} />
        {entry.selected === undefined && <p className="text-sm text-muted-foreground">Bạn chưa chọn đáp án.</p>}
        <ul aria-label="Các phương án" className="space-y-2">
          {entry.question.options.map(option => {
            const correct = option.position === entry.question.correct_option_position;
            const chosen = option.position === entry.selected;
            return <li key={option.position} className={"flex flex-wrap items-start gap-3 rounded-lg border p-3 " +
              (correct ? "border-emerald-700/40 bg-emerald-50" : chosen ? "border-primary/40 bg-primary/5" : "")}>
              <span className="font-semibold">{option.position}.</span>
              {option.content && <ContentDocumentView document={option.content} assets={media.assets} mediaPending={media.pending} />}
              {chosen && <span className="text-sm font-semibold">Bạn đã chọn</span>}
              {correct && <span className="text-sm font-semibold text-emerald-800">Đáp án đúng</span>}
            </li>;
          })}
        </ul>
        {entry.question.explanation?.trim() && <div className="rounded-lg bg-muted p-4">
          <h3 className="mb-1 font-semibold">Giải thích</h3>
          <p className="whitespace-pre-wrap">{entry.question.explanation}</p>
        </div>}
      </section>
    </>}
  </>;
}
