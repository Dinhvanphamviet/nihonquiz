import type { BankEntryInput, BankQuestionInput, BankType, JlptLevel } from '@shared/models'
import type { AuthoringIssue } from '../model/authoring'
import { authoringPolicy, type AuthoringFamily } from '../model/authoringPolicy'
import type { PickMedia } from './contentEditor'
import { TextChoiceEditor } from './authoring/textChoiceEditor'
import { SentenceCompositionEditor } from './authoring/sentenceCompositionEditor'
import { ClozePassageEditor } from './authoring/clozePassageEditor'
import { ReadingQuestionEditor } from './authoring/readingQuestionEditor'
import { ListeningChoiceEditor } from './authoring/listeningChoiceEditor'
import { ListeningNumberedEditor } from './authoring/listeningNumberedEditor'
import type { QuestionEditorProps } from './authoring/types'

const editors: Record<AuthoringFamily, (props: QuestionEditorProps) => React.JSX.Element> = {
  text: TextChoiceEditor, composition: SentenceCompositionEditor, cloze: ClozePassageEditor,
  reading: ReadingQuestionEditor, 'listening-choice': ListeningChoiceEditor, 'listening-numbered': ListeningNumberedEditor,
}
export function QuestionAuthor({ entry, index, types, issues, onChange, onPick, level, beforeContent }: {
  entry: BankEntryInput; index: number; types: readonly BankType[]
  level: JlptLevel | null
  issues: AuthoringIssue[]; onChange: (question: BankQuestionInput) => void; onPick: PickMedia
  beforeContent?: React.ReactNode
}) {
  const q = entry.question, type = types.find(type => type.code === q.question_type), policy = authoringPolicy(type)
  const Editor = editors[policy.family]
  return <div className="min-w-0 space-y-6" data-slot="question-author" data-editor-family={policy.family} data-editor-variant={policy.variant}>
    {beforeContent}
    {level && !type ? <p className="text-sm text-muted-foreground">Chọn chủ đề và dạng câu để tiếp tục soạn nội dung.</p> : <Editor entry={entry} index={index} type={type} policy={policy} issues={issues} onChange={onChange} onPick={onPick} />}
  </div>
}
