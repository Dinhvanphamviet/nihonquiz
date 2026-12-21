import { QuestionPrompt } from './questionPrompt'
import { NumberedChoicesEditor } from './choicesEditors'
import type { QuestionEditorProps } from './types'

export function ListeningNumberedEditor(props: QuestionEditorProps) {
  return <>
    <QuestionPrompt {...props} heading={props.policy.variant === 'picture' ? 'Tranh tình huống và âm thanh' : 'Âm thanh và câu dẫn (nếu có)'} tools={[]} />
    <NumberedChoicesEditor {...props} />
  </>
}
