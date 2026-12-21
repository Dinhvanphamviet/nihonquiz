import type { BankGroupInput, BankQuestionInput, BankType, JlptLevel } from '@shared/models'
import type { AuthoringIssue } from '../model/authoring'
import { authoringPolicy, type AuthoringFamily } from '../model/authoringPolicy'
import type { PickMedia } from './contentEditor'
import { QuestionMetadataFields } from './authoring/questionMetadataFields'
import { TextChoiceEditor } from './authoring/textChoiceEditor'
import { SentenceCompositionEditor } from './authoring/sentenceCompositionEditor'
import { ClozePassageEditor } from './authoring/clozePassageEditor'
import { ReadingGroupEditor } from './authoring/readingGroupEditor'
import { ListeningChoiceEditor } from './authoring/listeningChoiceEditor'
import { ListeningNumberedEditor } from './authoring/listeningNumberedEditor'
import { EditorSelect } from './editorSelect'
import type { Difficulty } from '@shared/models'
import type { QuestionEditorProps } from './authoring/types'

const editors: Record<AuthoringFamily, (props: QuestionEditorProps) => React.JSX.Element> = {
  text: TextChoiceEditor, composition: SentenceCompositionEditor, cloze: ClozePassageEditor,
  reading: ReadingGroupEditor, 'listening-choice': ListeningChoiceEditor, 'listening-numbered': ListeningNumberedEditor,
}
export function QuestionAuthor({ group, index, types, topics, issues, onChange, onTypeChange, onPick, level, onLevelChange, metadataMode = 'full', beforeContent }: {
  group: BankGroupInput; index: number; types: readonly BankType[]; topics: { id: number; name: string }[]
  level: JlptLevel | null; onLevelChange: (level: JlptLevel | null) => void
  issues: AuthoringIssue[]; onChange: (question: BankQuestionInput) => void; onPick: PickMedia
  onTypeChange?: (question: BankQuestionInput) => void; metadataMode?: 'full' | 'difficulty' | 'none'; beforeContent?: React.ReactNode
}) {
  const q = group.questions[index], type = types.find(type => type.code === q.question_type), policy = authoringPolicy(type)
  const Editor = editors[policy.family]
  return <div className="min-w-0 space-y-6" data-slot="question-author" data-editor-family={policy.family} data-editor-variant={policy.variant}>
    {metadataMode !== 'none' && (metadataMode === 'difficulty' ? <div className="mb-3 max-w-xs"><EditorSelect id={`q-${index}-difficulty`} label={`Độ khó câu ${index + 1}`} value={String(q.difficulty)} options={[1,2,3,4,5].map(n => ({ value: String(n), label: `Mức ${n}` }))} onChange={value => onChange({ ...q, difficulty: Number(value) as Difficulty })}/></div> : <QuestionMetadataFields question={q} index={index} types={types} topics={topics} issues={issues} onChange={onChange} onTypeChange={onTypeChange} level={level} onLevelChange={onLevelChange} />)}
    {beforeContent}
    {level && !type ? <p className="text-sm text-muted-foreground">Chọn chủ đề và dạng câu để tiếp tục soạn nội dung.</p> : <Editor group={group} index={index} type={type} policy={policy} issues={issues} onChange={onChange} onPick={onPick} />}
  </div>
}
