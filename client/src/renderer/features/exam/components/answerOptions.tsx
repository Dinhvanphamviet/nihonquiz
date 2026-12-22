import type { ExamQuestion } from "@/features/questions";
import { ContentDocumentView } from "@/features/questions";
import { Label } from "@/components/ui/label";
import { RadioGroup, RadioGroupItem } from "@/components/ui/radio-group";

export function AnswerOptions({ question, selected, disabled, assets, mediaPending, onChoose, tiles = false }: {
  mediaPending?: boolean;
  question: ExamQuestion; selected: number | undefined; disabled: boolean;
  assets: Record<string, string>; onChoose: (option: number) => void; tiles?: boolean;
}) {
  const numeric = question.options.every(option => option.presentation === "number_only");
  return (
    <fieldset disabled={disabled} data-slot="answer-options" data-number-only={numeric || undefined}
      className="mt-6">
      <legend className="sr-only">Chọn đáp án cho câu {question.position}</legend>
      <RadioGroup name={`question-${question.position}`} aria-label={`Chọn đáp án cho câu ${question.position}`}
        value={selected === undefined ? "" : String(selected)} disabled={disabled}
        onValueChange={value => onChoose(Number(value))}
        className={numeric ? "grid-cols-3 gap-3" : tiles ? "grid-cols-2 gap-3" : "grid-cols-1 gap-3"}>
      {question.options.map((option, index) => <Label key={option.position} htmlFor={`answer-${question.position}-${option.position}`}
        className={`flex font-normal leading-normal cursor-pointer gap-3 rounded-xl border px-4 py-3.5 transition-colors has-[:focus-visible]:ring-2 has-[:focus-visible]:ring-[#a53a3d]/35 ${numeric ? "min-h-24 flex-col items-center justify-center" : "items-start"} ${disabled ? "cursor-default opacity-70" : "hover:border-[#bf8d8d]"} ${selected === option.position ? "border-[#a53a3d] bg-[#f5eae8]" : "border-[#dfdbd4] bg-white"}`}>
        <RadioGroupItem id={`answer-${question.position}-${option.position}`} value={String(option.position)}
          aria-label={numeric ? `Phương án ${option.position}` : undefined}
          className="mt-1 size-4 shrink-0 border-[#a39d97] text-[#a53a3d] shadow-none data-[state=checked]:border-[#a53a3d]" />
        {numeric ? <span className="text-2xl font-bold text-[#91363a]">{option.position}</span> : <>
          <span className="mt-0.5 text-sm font-semibold text-[#8a7d73]">{String.fromCharCode(65 + index)}.</span>
          <div className="min-w-0 text-base font-medium text-[#35322f]">
            {option.presentation === "content" && <ContentDocumentView document={option.content} assets={assets} mediaPending={mediaPending} />}
          </div>
        </>}
      </Label>)}
      </RadioGroup>
    </fieldset>
  );
}
