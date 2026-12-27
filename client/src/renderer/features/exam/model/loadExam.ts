import type { ExamSession, ExamUiAdapter } from "./types";
import type { ExamQuestion } from "@shared/models";

export interface ExamData {
  session: ExamSession;
  answers: Record<number, number>;
  questions: ExamQuestion[];
  assets: Record<string, string>;
}

export async function loadExam(examId: string, api: ExamUiAdapter, preloadPreviewAssets = true): Promise<ExamData> {
  for (let attempt = 0; attempt < 3; attempt++) {
    try {
      const session = await api.getExamState(examId);
      if (session.exam.attempt.submitted_at !== null || session.exam.status !== "running")
        return { session, answers: {}, questions: [], assets: {} };
      const answers: Record<number, number> = {};
      let cursor: number | null = 0;
      do {
        const previous = cursor;
        const page = await api.getExamAnswers(examId, session.exam.attempt.answers_revision, cursor);
        if (page.exam_id !== session.exam.exam_id || page.answers_revision !== session.exam.attempt.answers_revision)
          throw Object.assign(new Error("Đáp án đã thay đổi. Đang đọc lại bài thi."), { code: "ANSWERS_CHANGED" });
        page.items.forEach(answer => { answers[answer.position] = answer.selected_option_position; });
        cursor = page.next_after_position;
        if (cursor !== null && cursor <= previous) throw new Error("Không thể đọc tiếp đáp án. Vui lòng tải lại.");
      } while (cursor !== null);

      const questions: ExamQuestion[] = [];
      const section = session.exam.current_section_position;
      if (section === null) return { session, answers, questions, assets: {} };
      cursor = 0;
      do {
        const previous = cursor;
        const page = await api.getExamSection(examId, section, cursor);
        if (page.exam_id !== session.exam.exam_id || page.section.position !== section)
          throw Object.assign(new Error("Phần thi đã thay đổi. Đang đọc lại bài thi."), { code: "SECTION_CHANGED" });
        // Chỉ nhận câu đơn có vị trí toàn bài; không ghép response nhóm hoặc trang trùng.
        if (!Array.isArray(page.items)) throw new Error("Đề thi không đúng định dạng câu đơn.");
        for (const question of page.items) {
          const last = questions.at(-1);
          if (question.position <= previous || (last && question.position !== last.position + 1))
            throw new Error("Thứ tự câu hỏi không hợp lệ. Vui lòng tải lại.");
          questions.push(question);
        }
        cursor = page.next_after_position;
        if (cursor !== null && (cursor <= previous || !page.items.length || cursor !== questions.at(-1)?.position))
          throw new Error("Không thể đọc tiếp đề. Vui lòng tải lại.");
      } while (cursor !== null);
      if (!preloadPreviewAssets) {
        const latest = await api.getExamState(examId);
        if (latest.exam.attempt.submitted_at !== null || latest.exam.status !== "running")
          return { session: latest, answers: {}, questions: [], assets: {} };
        if (latest.exam.attempt.answers_revision !== session.exam.attempt.answers_revision ||
          latest.exam.current_section_position !== section) continue;
        return { session: latest, answers, questions, assets: {} };
      }
      const assets: Record<string, string> = {};
      if (preloadPreviewAssets) await Promise.allSettled([...new Set(questions.flatMap(g => g.assets.map(a => a.id)))].map(async id => {
        const resource = await api.getExamAsset(examId, id);
        assets[id] = resource.url;
      }));
      return { session, answers, questions, assets };
    } catch (e) {
      const code = e && typeof e === "object" && "code" in e ? e.code : null;
      if (attempt === 2 || (code !== "ANSWERS_CHANGED" && code !== "SECTION_CHANGED" && code !== "SECTION_NOT_ACTIVE" && code !== "EXAM_CLOSED" && code !== "EXAM_EXPIRED" && code !== "ATTEMPT_SUBMITTED")) throw e;
    }
  }
  throw new Error("Không thể khôi phục bài thi.");
}