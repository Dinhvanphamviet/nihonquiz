import { CheckCircle2, Headphones, RotateCcw, Save } from "lucide-react";
import { useState } from "react";
import { learnerInstructions } from "@/features/questions/model/learnerInstructions";
import { ContentDocumentView, contentText, getQuestionPresentation, type ExamGroup, type ExamQuestion } from "@/features/questions";
import { MarkQuestionButton } from "@/features/exam/model/marks";
import { AnswerOptions } from "@/features/exam/components/answerOptions";
import { Button } from "@/components/ui/button";

type AnswerControlsProps = {
  question: ExamQuestion;
  initialChoice: number | null;
  savedChoice: number | null;
  assets: Record<string, string>;
  mediaPending?: boolean;
  tiles: boolean;
  disabled: boolean;
  saveError: string;
  marked: boolean;
  markDisabled: boolean;
  onToggleMark: () => void;
  onDraftChange: (choice: number | null) => void;
  onSave: () => void;
};

function QuestionAnswerControls({ question, initialChoice, savedChoice, assets, mediaPending, tiles, disabled, saveError,
  marked, markDisabled, onToggleMark, onDraftChange, onSave }: AnswerControlsProps) {
  const [draft, setDraft] = useState({ source: initialChoice, selected: initialChoice });
  if (draft.source !== initialChoice) setDraft({ source: initialChoice, selected: initialChoice });

  function choose(selected: number | null) {
    setDraft({ source: initialChoice, selected });
    onDraftChange(selected);
  }

  return <>
    <AnswerOptions question={question} selected={draft.selected ?? undefined} disabled={disabled} assets={assets}
      tiles={tiles} mediaPending={mediaPending} onChoose={choose} />
    <div className="mt-4 flex flex-wrap items-center justify-between gap-3">
      {saveError ? <p role="alert" className="text-xs text-[#a53a3d]">{saveError}</p>
        : <p role="status" className="flex items-center gap-2 text-xs text-[#627d56]">
            {savedChoice !== null && <>
              <CheckCircle2 aria-hidden="true" className="size-3.5 shrink-0" />Đã lưu đáp án
            </>}
          </p>}
      <div className="ml-auto flex flex-wrap items-center gap-2">
        <Button size="sm" variant="ghost" disabled={disabled || draft.selected === null} onClick={() => choose(null)}>
          <RotateCcw className="size-3.5" />Bỏ lựa chọn
        </Button>
        <MarkQuestionButton marked={marked} disabled={markDisabled} onToggle={onToggleMark} />
        <Button size="sm" variant="outline" disabled={disabled || draft.selected === savedChoice} onClick={onSave}>
          <Save className="size-3.5" />Lưu đáp án
        </Button>
      </div>
    </div>
  </>;
}

export function QuestionWorkspace({ group, question, answers, draftChoice, assets, mediaPending, disabled, onDraftChange, onSave, saveError, marked, markDisabled, onToggleMark, onNavigate, embedded = false }: {
  mediaPending?: boolean;
  embedded?: boolean; group: ExamGroup; question: ExamQuestion; answers: Record<number, number>; assets: Record<string, string>; disabled: boolean;
  marked: boolean; markDisabled: boolean; onToggleMark: () => void;
  saveError: string; onSave: () => void;
  draftChoice: number | null; onDraftChange: (option: number | null) => void; onNavigate: (position: number) => void;
}) {
  const presentation = getQuestionPresentation(question.question_type);
  const instructions = learnerInstructions(group.instructions);
  const passage = presentation.layout === "passage" && group.stimuli.length > 0;
  const listening = presentation.layout === "listening";
  const fills: Record<string, string> = {};
  for (const item of group.questions) {
    const option = item.options.find(value => value.position === answers[item.position]);
    if (item.target_ref_id && option?.presentation === "content") fills[item.target_ref_id] = contentText(option.content);
  }
  return <section data-slot="exam-question" data-question-type={question.question_type ?? "general"}
    data-question-layout={presentation.layout} className={`min-w-0 overflow-hidden bg-white ${embedded ? "flex min-h-0 flex-1 flex-col" : "rounded-2xl border border-[#dfdbd4]"}`}>
    {group.questions.length > 1 && <header className="shrink-0 border-b border-[#eeeae4] px-6 py-4 max-[1100px]:px-4 [@media(max-height:800px)]:py-3">
      <nav aria-label="Câu hỏi cùng ngữ liệu" className="flex flex-wrap justify-end gap-2">
        {group.questions.map(item => <Button variant="outline" size="sm" key={item.position} type="button" disabled={disabled} onClick={() => onNavigate(item.position)}
          aria-current={item.position === question.position ? "true" : undefined}
          className={`rounded-lg border px-3 py-2 text-xs font-semibold focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-[#a53a3d]/35 ${item.position === question.position ? "border-[#a53a3d] bg-[#f5eae8] text-[#91363a]" : "border-[#dfdbd4] text-[#746f69]"}`}>Câu {item.position}{answers[item.position] !== undefined ? " ✓" : ""}</Button>)}
      </nav>
    </header>}
    <div className={`${embedded ? "min-h-0 flex-1 overflow-y-auto overscroll-contain" : ""} ${passage ? "grid min-[1550px]:grid-cols-2" : ""}`}>
      {group.stimuli.length > 0 && <section aria-label={listening ? "Ngữ liệu nghe" : "Ngữ liệu đọc"}
        className={`${passage ? "border-b border-[#eeeae4] min-[1550px]:border-r min-[1550px]:border-b-0" : "border-b border-[#eeeae4]"} bg-white p-6 max-[1100px]:p-4`}>
        {listening && <div className="mb-3 flex items-center gap-2 text-sm font-semibold text-[#91363a]">
          <Headphones aria-hidden="true" className="size-4" /><span lang="ja">音声</span>
        </div>}
        <div data-slot="question-stimuli" className={`max-h-[60dvh] space-y-4 overflow-y-auto overscroll-contain text-base leading-8 ${listening ? "" : "pr-2"}`} lang="ja">
          {group.stimuli.map(stimulus => <div key={stimulus.position} className={listening ? "min-w-0" : "rounded-lg border border-[#e8e3dd] bg-white p-4"}>
            {stimulus.label && !(listening && stimulus.label === "音声") && <p className="mb-3 text-xs font-semibold text-[#8b8176]">{stimulus.label}</p>}
            <ContentDocumentView document={stimulus.content} assets={assets} mediaPending={mediaPending} activeTarget={question.target_ref_id} fills={fills} />
          </div>)}
        </div>
      </section>}
      <div className="min-w-0 p-6 max-[1100px]:p-4">
        {instructions.blocks.length > 0 && <div className="text-base leading-7 text-[#57524e]" lang="ja"><ContentDocumentView document={instructions} assets={assets} mediaPending={mediaPending} /></div>}
        <h4 className="mt-4 text-sm font-bold text-[#a53a3d]">Câu {question.position}</h4>
        <div className={`mt-3 font-semibold leading-relaxed text-[#292725] ${presentation.layout === "composition" ? "rounded-xl bg-[#fcfbf8] p-4 text-lg leading-[2.5]" : "text-xl"}`} lang="ja">
          <ContentDocumentView document={question.prompt} assets={assets} mediaPending={mediaPending} activeTarget={question.target_ref_id} fills={fills} />
        </div>
        <QuestionAnswerControls question={question} initialChoice={draftChoice} savedChoice={answers[question.position] ?? null}
          assets={assets} mediaPending={mediaPending} tiles={presentation.layout === "composition"} disabled={disabled} saveError={saveError}
          marked={marked} markDisabled={markDisabled} onToggleMark={onToggleMark}
          onDraftChange={onDraftChange} onSave={onSave} />
      </div>
    </div>
  </section>;
}
