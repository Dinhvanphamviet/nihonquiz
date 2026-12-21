import type { BankGroupInput, BankQuestionInput, BankType } from '@shared/models'
import type { AuthoringIssue } from '../../model/authoring'
import type { AuthoringPolicy } from '../../model/authoringPolicy'
import type { PickMedia } from '../contentEditor'

export type QuestionEditorProps = {
  group: BankGroupInput; index: number; type?: BankType; policy: AuthoringPolicy
  issues: AuthoringIssue[]; onChange: (question: BankQuestionInput) => void; onPick: PickMedia
}
