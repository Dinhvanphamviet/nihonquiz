import type { DesktopAPI } from "@shared/desktop";
import type { AnswerPage, ExamGroup, ExamQuestion, Result, SectionPage } from "@shared/models";
import { unwrap } from "@/features/rooms/model/store";

export type ReviewedQuestion = {
  group: ExamGroup;
  question: ExamQuestion & { correct_option_position: number };
  selected: number | undefined;
};

export async function loadPracticeReview(
  api: Pick<DesktopAPI, "getExam" | "getExamAnswers" | "getExamSection">,
  examId: string,
): Promise<{ result: Result; questions: ReviewedQuestion[] }> {
  const exam_id = Number(examId);
  if (!/^[1-9][0-9]*$/.test(examId) || !Number.isSafeInteger(exam_id)) {
    throw new Error("Mã bài luyện tập không hợp lệ.");
  }

  const { exam } = await unwrap(api.getExam({ exam_id }));
  if (exam.exam_id !== exam_id || exam.status !== "finished" || !exam.result || exam.attempt.submitted_at === null) {
    throw new Error("Chỉ có thể xem lại bài đã nộp. Với thi phòng, cần chờ phòng thi kết thúc.");
  }

  const answers_revision = exam.attempt.answers_revision;
  const selected = new Map<number, number>();
  let answerCursor: number | null = 0;
  while (answerCursor !== null) {
    const page: AnswerPage = await unwrap(api.getExamAnswers({ exam_id, answers_revision, after_position: answerCursor }));
    if (page.exam_id !== exam_id || page.answers_revision !== answers_revision ||
        (page.next_after_position !== null && page.next_after_position <= answerCursor)) {
      throw new Error("Không thể đọc tiếp đáp án đã lưu.");
    }
    for (const answer of page.items) selected.set(answer.position, answer.selected_option_position);
    answerCursor = page.next_after_position;
  }

  const questions: ReviewedQuestion[] = [];
  for (const section of exam.sections) {
    let groupCursor: number | null = 0;
    while (groupCursor !== null) {
      const page: SectionPage = await unwrap(api.getExamSection({
        exam_id, section_position: section.position, review: true, after_group_position: groupCursor,
      }));
      if (page.exam_id !== exam_id || page.section.position !== section.position ||
          (page.next_after_group_position !== null && page.next_after_group_position <= groupCursor)) {
        throw new Error("Không thể đọc tiếp câu hỏi.");
      }
      for (const group of page.groups) {
        for (const question of group.questions) {
          const correct = question.correct_option_position;
          if (correct === undefined || !question.options.some(option => option.position === correct)) {
            throw new Error("Không tải được đáp án đúng của bài luyện tập.");
          }
          questions.push({ group, question: { ...question, correct_option_position: correct }, selected: selected.get(question.position) });
        }
      }
      groupCursor = page.next_after_group_position;
    }
  }
  if (questions.length !== exam.result.question_count) throw new Error("Đề luyện tập tải về chưa đầy đủ.");
  return { result: exam.result, questions };
}
