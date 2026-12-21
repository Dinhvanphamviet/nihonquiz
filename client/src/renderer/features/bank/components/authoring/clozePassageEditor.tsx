import { QuestionPrompt } from './questionPrompt'
import { TextChoicesEditor } from './choicesEditors'
import type { QuestionEditorProps } from './types'

export function ClozePassageEditor(props: QuestionEditorProps) {
  return <>
    <QuestionPrompt {...props} heading="Câu hỏi cho ô trống" tools={[]} />
    <TextChoicesEditor {...props} heading="Lựa chọn cho ô trống" />
  </>
}
