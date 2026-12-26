import type { BankEntryInput } from '@shared/models'
import { ContentView } from './contentEditor'

export function QuestionPreview({ entry, index }: { entry: BankEntryInput; index: number }) {
  const question = entry.question
  return <div className="space-y-5" data-slot="bank-preview">
    {entry.instructions.blocks.length > 0 && <ContentView document={entry.instructions} />}
    {entry.stimuli.map(s => <section key={s.position} className="space-y-2 border-b pb-4">{s.label && <h4 className="text-sm font-medium">{s.label}</h4>}<ContentView document={s.content} /></section>)}
    {<section className="space-y-4"><h4 className="text-sm font-semibold">Câu {index + 1}</h4><div data-slot="question-preview-prompt"><ContentView document={question.prompt} composition={question.question_type === 'sentence_composition'} /></div><div className="space-y-2">{question.options.map(option => <div key={option.position} className="flex gap-3 rounded-lg border p-3"><span className="flex size-6 shrink-0 items-center justify-center rounded-full border text-xs">{option.position}</span>{option.presentation === 'content' && <ContentView document={option.content} />}</div>)}</div></section>}
  </div>
}
