import { Check, RotateCcw } from "lucide-react";
import { useState } from "react";

import { Button } from "@/components/ui/button";

const answers = ["がっこう", "がくせい", "せんせい", "きょうしつ"];
const correctAnswer = "がっこう";

export function DemoQuestion() {
  const [selected, setSelected] = useState("");
  const [checked, setChecked] = useState(false);

  const resetQuestion = () => {
    setSelected("");
    setChecked(false);
  };

  return (
    <section className="welcome-question @container w-full min-w-0 max-w-[460px] rounded-2xl border border-[#e0dbd3] bg-white p-5 shadow-[0_2px_12px_rgba(41,39,37,0.04)] sm:p-6">
      <div className="flex flex-wrap items-center justify-between gap-2">
        <span className="question-caption rounded-md bg-[#f2e6e4] px-2.5 py-1 text-xs font-bold text-[#96383b]">
          Từ vựng N5
        </span>
      </div>

      <div className="mt-4 border-t border-[#f0ece6] pt-4 sm:mt-5 sm:pt-5">
        <p className="question-eyebrow text-[11px] font-semibold uppercase tracking-[0.1em] text-[#918b85]">
          Chọn đáp án đúng
        </p>
        <h2 className="question-heading mt-2 text-[clamp(1.0625rem,1.5vw,1.25rem)] font-bold leading-snug text-[#292725] break-words">
          「学校」の読み方はどれですか。
        </h2>
        <div className="mt-4 grid grid-cols-1 gap-2.5 @[310px]:grid-cols-2 sm:mt-5">
          {answers.map((answer, index) => {
            const isSelected = selected === answer;
            const isCorrect = checked && answer === correctAnswer;
            const isWrong = checked && isSelected && answer !== correctAnswer;
            return (
              <Button variant="outline"
                type="button"
                key={answer}
                disabled={checked}
                onClick={() => setSelected(answer)}
                className={`answer-option h-auto justify-start whitespace-normal disabled:opacity-100 flex min-h-11 min-w-0 items-center gap-2.5 rounded-lg border px-3 py-2 text-left text-sm font-semibold transition-colors focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-[#a53a3d]/35 ${
                  isCorrect
                    ? "border-[#7d9a70] bg-[#edf4e9] text-[#4e6745]"
                    : isWrong
                      ? "border-[#bd6666] bg-[#faeeee] text-[#923e3e]"
                      : isSelected
                        ? "border-[#a53a3d] bg-[#f6eceb] text-[#92383b]"
                        : "border-[#ddd9d2] bg-white text-[#57534f] hover:border-[#bcb6af] hover:bg-[#faf9f6]"
                }`}
              >
                <span className="answer-marker grid size-6 shrink-0 place-items-center rounded-md bg-[#f3f0eb] text-xs font-bold text-[#6f6964]">
                  {String.fromCharCode(65 + index)}
                </span>
                <span className="min-w-0 break-words">{answer}</span>
                {isCorrect && <Check className="ml-auto size-4 shrink-0" />}
              </Button>
            );
          })}
        </div>
      </div>

      {checked && (
        <div
          role="status"
          className={`mt-4 rounded-lg border p-3 text-sm leading-5 ${
            selected === correctAnswer
              ? "border-[#cadbc4] bg-[#f2f7ef] text-[#516a49]"
              : "border-[#e1c6c3] bg-[#fbf1ef] text-[#874746]"
          }`}
        >
          <p className="font-bold">
            {selected === correctAnswer ? "Chính xác!" : "Chưa chính xác."} Đáp
            án là がっこう.
          </p>
          <p className="question-explanation mt-0.5 text-xs opacity-85">
            学校（がっこう）có nghĩa là “trường học”.
          </p>
        </div>
      )}

      <div className="question-actions mt-4 flex flex-wrap items-center justify-end gap-2">
        {checked ? (
          <Button variant="outline" size="sm" onClick={resetQuestion}>
            <RotateCcw className="size-4" />
            Thử lại
          </Button>
        ) : (
          <Button
            size="sm"
            disabled={!selected}
            onClick={() => setChecked(true)}
          >
            Kiểm tra
          </Button>
        )}
      </div>
    </section>
  );
}
