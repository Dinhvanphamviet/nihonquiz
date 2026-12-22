import type { AnswerPage, AssetMetadata, AvailableQuestionType, DifficultyQuotas, ExamState, JlptLevel, Page, Result, RoomResult, RoomSummary, SectionCode, SectionPage, Topic } from '@shared/models'
import type { ExamConfigInput } from '@shared/protocol'
import type { PracticeRecovery } from '@/features/practice/model/practiceStartRecovery'
export interface ExamSession { exam: ExamState; server_time: number; room_code: string | null }
export interface JlptRoomTemplate {
  jlpt_level: JlptLevel; question_count: number; duration_seconds: number; difficulty_quotas: DifficultyQuotas
  sections: { jlpt_level: JlptLevel; position: number; section_code: SectionCode; duration_seconds: number; question_count: number }[]
}
export interface UiCatalog { topics: Topic[] }
export interface RoomDetails { room: RoomSummary }
/** Renderer-only integration seam. Implement with existing DesktopAPI; never expose credentials here. */
export interface ExamUiAdapter {
  getRoomCreationCatalog(): Promise<UiCatalog>
  getAvailableRoomTypes(level: JlptLevel, topicId: number | null): Promise<AvailableQuestionType[]>
  startPractice(config: ExamConfigInput): Promise<{ id: string; session: ExamSession }>
  recoverPracticeStart?(): Promise<PracticeRecovery>
  getExamState(examId: string): Promise<ExamSession>
  getExamAnswers(examId: string, revision: number, after?: number): Promise<AnswerPage>
  getExamSection(examId: string, section: number, after?: number): Promise<SectionPage>
  getExamAsset(examId: string, assetId: string, metadata?: AssetMetadata, review?: boolean, signal?: AbortSignal): Promise<{ metadata: AssetMetadata; url: string }>
  saveExamAnswer(examId: string, position: number, selected: number | null): Promise<{ answers_revision: number }>
  submitExam(examId: string): Promise<Result>
  getRoomDetails(examId: string): Promise<RoomDetails>
  getRoomResults(examId: string, offset: number): Promise<Page<RoomResult>>
  subscribeRoomChanges(listener: (examId: string) => void): () => void
  dispose(): void
}
