import { changeQuestionSelection, questionTypeChoices, topicCategory } from '../../model/questionClassification'
import type { BankQuestionInput, BankType, Difficulty, JlptLevel } from '@shared/models'
import { setQuestionType, type AuthoringIssue } from '../../model/authoring'
import { typeLabels } from '../../model/editor'
import { EditorSelect } from '../editorSelect'
import { FieldFeedback } from './feedback'

export function QuestionMetadataFields({ question, index, types, topics, issues, onChange, onTypeChange, level, onLevelChange, hideDifficulty = false, trailingField }: {
  question: BankQuestionInput; index: number; types: readonly BankType[]; topics: { id: number; name: string }[]
  level: JlptLevel | null; onLevelChange: (level: JlptLevel | null) => void
  issues: AuthoringIssue[]; onChange: (question: BankQuestionInput) => void
  onTypeChange?: (question: BankQuestionInput) => void; hideDifficulty?: boolean; trailingField?: React.ReactNode
}) {
  const q = question, prefix = `q-${index}`
  const topic = topics.find(item => item.id === q.topic_id)
  const available = questionTypeChoices(types, level, topic)
  const invalidType = !!q.question_type && !available.some(type => type.code === q.question_type)
  const ready = !!level && !!topicCategory(topic?.name)
  return <section className="space-y-4" aria-label={`Phân loại câu ${index + 1}`}>
    <div className={`grid gap-4 sm:grid-cols-2 ${hideDifficulty && !trailingField ? 'xl:grid-cols-3' : 'xl:grid-cols-4'}`}>
      <EditorSelect id={`${prefix}-level`} label={`Trình độ câu ${index + 1}`} value={level ?? 'custom'} options={[{ value: 'custom', label: 'Tùy chỉnh' }, ...['N5', 'N4', 'N3', 'N2', 'N1'].map(value => ({ value, label: value }))]} onChange={value => {
        const level = value === 'custom' ? null : value as JlptLevel
        onLevelChange(level)
        onChange(changeQuestionSelection(q, { jlpt_level: level }, types, topics))
      }} />
      <EditorSelect id={`${prefix}-topic`} label={`Chủ đề câu ${index + 1}`} value={String(q.topic_id || 'none')} invalid={issues.some(issue => issue.field === `${prefix}-topic`)} options={[{ value: 'none', label: 'Chọn chủ đề' }, ...topics.map(topic => ({ value: String(topic.id), label: topic.name }))]} onChange={value => onChange(changeQuestionSelection(q, { jlpt_level: level, topic_id: value === 'none' ? 0 : Number(value) }, types, topics))} />
      <EditorSelect id={`${prefix}-type`} label={`Dạng câu ${index + 1}`} value={q.question_type ?? 'none'} disabled={!ready} invalid={invalidType || issues.some(issue => issue.field === `${prefix}-type`)} options={[
        { value: 'none', label: !level ? 'Câu tùy chỉnh' : !topic ? 'Chọn chủ đề trước' : 'Chọn dạng câu', disabled: !!level },
        ...(invalidType ? [{ value: q.question_type!, label: 'Dạng cũ không phù hợp — chọn lại', disabled: true }] : []),
        ...available.map(type => ({ value: type.code, label: typeLabels[type.code] ?? type.code })),
      ]} onChange={value => (onTypeChange ?? onChange)(setQuestionType(q, level, available.find(type => type.code === value)))} />
      {!hideDifficulty && <EditorSelect id={`${prefix}-difficulty`} label={`Độ khó câu ${index + 1}`} value={String(q.difficulty)} options={[1, 2, 3, 4, 5].map(value => ({ value: String(value), label: `Mức ${value}` }))} onChange={value => onChange({ ...q, difficulty: Number(value) as Difficulty })} />}
      {trailingField}
    </div>
    {invalidType && <p id={issues.some(issue => issue.field === `${prefix}-type`) ? undefined : `${prefix}-type-error`} className="text-sm text-destructive">Dạng câu hiện tại không phù hợp với trình độ hoặc chủ đề. Hãy chọn lại trước khi lưu.</p>}
    <FieldFeedback issues={issues} field={`${prefix}-topic`} /><FieldFeedback issues={issues} field={`${prefix}-type`} />
  </section>
}
