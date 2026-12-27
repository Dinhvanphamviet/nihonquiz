import type { DesktopAPI } from "@shared/desktop";
import type { AnswerPage, HistoryQuestion, HistorySectionPage, Result } from "@shared/models";
import { unwrap } from "@/features/rooms/model/store";

export type ReviewedQuestion = HistoryQuestion & { selected: number | undefined };

/** @par Luồng Client → Server — getExamSection({review:true}) → GET_EXAM_SECTION → service_exam_get_section() → repo_exam_questions_page_tx() → items câu đơn */
export async function loadPracticeReview(
  api: Pick<DesktopAPI, "getExam" | "getExamAnswers" | "getExamSection">,
  examId: string,
): Promise<{ result: Result; items: ReviewedQuestion[] }> {
  const exam_id = Number(examId);
  if (!/^[1-9][0-9]*$/.test(examId) || !Number.isSafeInteger(exam_id)) {
    throw new Error("Mã bài luyện tập không hợp lệ.");
  }
  // Bước 1: chỉ mở xem lại khi bài đã kết thúc và người làm đã nộp.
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
  const items: ReviewedQuestion[] = [];
  // Bước 2: nhận trực tiếp câu đơn và ngữ liệu, không chuyển đổi từ nhóm cũ.
  for (const section of exam.sections) {
    let cursor: number | null = 0;
    while (cursor !== null) {
      const page: HistorySectionPage = await unwrap(api.getExamSection({ exam_id,
        section_position: section.position, review: true, after_position: cursor }));
      // Không ghép response thiếu items vì có thể làm sai thứ tự và tổng số câu khi xem lại.
      if (!Array.isArray(page.items)) throw new Error("Dữ liệu xem lại không đúng định dạng câu đơn.");
      if (page.exam_id !== exam_id || page.section.position !== section.position ||
          (page.next_after_position !== null && page.next_after_position <= cursor)) {
        throw new Error("Không thể đọc tiếp câu hỏi đã lưu.");
      }
      for (const question of page.items) {
        if (question.position !== items.length + 1 || !question.options.some(option => option.position === question.correct_option_position)) {
          throw new Error("Không tải được đầy đủ câu hỏi và đáp án đúng.");
        }
        items.push({ ...question, selected: selected.get(question.position) });
      }
      if (page.next_after_position !== null && page.next_after_position !== items.at(-1)?.position) {
        throw new Error("Không thể đọc tiếp câu hỏi đã lưu.");
      }
      cursor = page.next_after_position;
    }
  }
  // Bước 3: đối chiếu tổng số câu trước khi bàn giao cho màn hình xem lại.
  if (items.length !== exam.result.question_count) throw new Error("Đề luyện tập tải về chưa đầy đủ.");
  return { result: exam.result, items };
}
