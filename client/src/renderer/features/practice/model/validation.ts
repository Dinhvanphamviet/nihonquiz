import type { Difficulty, DifficultyQuotas, JlptLevel, QuestionTypeCode } from "@shared/models";
import type { ExamConfigInput } from "@shared/protocol";

export interface QuotaDraft { id: number; type: QuestionTypeCode | ""; difficulty: string; quantity: string }
export interface ExamConfigDraft {
  mode: "total" | "by_type"; level: JlptLevel;
  topic: string; minutes: string; counts: Record<string,string>; rows: QuotaDraft[];
}
function integer(value: string, minimum: number): number {
  if (!/^\d+$/.test(value.trim())) throw new Error("Số lượng và thời lượng phải là số nguyên.");
  const n=Number(value);
  if (!Number.isSafeInteger(n) || n<minimum) throw new Error(minimum ? "Số lượng và thời lượng phải lớn hơn 0." : "Số câu không được âm hoặc vượt phạm vi cho phép.");
  return n;
}
export function buildExamConfig(draft: ExamConfigDraft): ExamConfigInput {
  if ("format" in draft && draft.format !== "custom") throw new Error("Chỉ hỗ trợ đề tùy chỉnh.");
  const topic_id=draft.topic ? integer(draft.topic,1) : null;
  const jlpt_level=draft.level;
  if (!["N5","N4","N3","N2","N1"].includes(jlpt_level)) throw new Error("Vui lòng chọn trình độ N5–N1.");
  if (draft.mode==="by_type") {
    if (!draft.rows.length) throw new Error("Thêm ít nhất một dạng bài.");
    const used=new Set<string>();
    const type_quotas=draft.rows.map(row=>{
      if (!row.type) throw new Error("Vui lòng chọn dạng bài cho từng dòng.");
      const difficulty=row.difficulty==="any" ? null : integer(row.difficulty,1) as Difficulty;
      if (difficulty !== null && difficulty > 5) throw new Error("Độ khó phải từ 1 đến 5.");
      const key=row.type+":"+difficulty;
      if (used.has(key)) throw new Error("Dạng bài và độ khó bị trùng. Hãy gộp số lượng vào một dòng.");
      used.add(key);
      return {question_type:row.type,difficulty,quantity:integer(row.quantity,1)};
    });
    if (!Number.isSafeInteger(type_quotas.reduce((n,q)=>n+q.quantity,0))) throw new Error("Tổng số lượng vượt phạm vi cho phép.");
    const duration_seconds=integer(draft.minutes,1)*60;
    if(!Number.isSafeInteger(duration_seconds)) throw new Error("Thời lượng vượt phạm vi cho phép.");
    return {exam_format:"custom",selection_mode:"by_type",topic_id,jlpt_level:jlpt_level!,duration_seconds,type_quotas};
  }
  const difficulty_quotas=Object.fromEntries(["1","2","3","4","5"].map(key=>[key,integer(draft.counts[key] || "0",0)])) as unknown as DifficultyQuotas;
  const total=Object.values(difficulty_quotas).reduce((n,count)=>n+count,0);
  if(!Number.isSafeInteger(total) || total<1) throw new Error("Tổng số câu phải lớn hơn 0 và trong phạm vi cho phép.");
  const duration_seconds=integer(draft.minutes,1)*60;
  if(!Number.isSafeInteger(duration_seconds)) throw new Error("Thời lượng vượt phạm vi cho phép.");
  return {exam_format:"custom",selection_mode:"total",jlpt_level,topic_id,duration_seconds,difficulty_quotas};
}