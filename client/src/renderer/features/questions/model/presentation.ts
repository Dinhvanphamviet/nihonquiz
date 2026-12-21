import type { QuestionTypeCode } from "@shared/models";
type Layout = "choice" | "cloze" | "composition" | "passage" | "listening";
interface Presentation { title: string; category: string; layout: Layout; hint: string }
export const QUESTION_PRESENTATIONS: Record<QuestionTypeCode, Presentation> = {
  kanji_reading:{title:"Cách đọc Kanji",category:"Từ vựng",layout:"choice",hint:"Chọn cách đọc của phần được gạch chân."},
  orthography:{title:"Cách viết từ",category:"Từ vựng",layout:"choice",hint:"Chọn cách viết Kanji tương ứng với phần được đánh dấu."},
  word_formation:{title:"Cấu tạo từ",category:"Từ vựng",layout:"cloze",hint:"Chọn thành tố phù hợp để hoàn chỉnh từ."},
  contextual_expression:{title:"Từ trong ngữ cảnh",category:"Từ vựng",layout:"cloze",hint:"Chọn từ phù hợp với nghĩa của câu."},
  paraphrase:{title:"Diễn đạt tương đương",category:"Từ vựng",layout:"choice",hint:"Chọn cách diễn đạt gần nghĩa nhất với phần được gạch chân."},
  usage:{title:"Cách dùng từ",category:"Từ vựng",layout:"choice",hint:"Chọn câu dùng đúng từ được cho."},
  grammar_form:{title:"Ngữ pháp câu",category:"Ngữ pháp",layout:"cloze",hint:"Chọn biểu thức phù hợp với cấu trúc câu."},
  sentence_composition:{title:"Sắp xếp câu",category:"Ngữ pháp",layout:"composition",hint:"Sắp xếp các mảnh trong đầu, rồi chọn mảnh ở vị trí ★."},
  text_grammar:{title:"Ngữ pháp đoạn văn",category:"Ngữ pháp",layout:"passage",hint:"Chọn đáp án cho ô đang được đánh dấu trong đoạn văn."},
  reading_short:{title:"Đọc đoạn ngắn",category:"Đọc hiểu",layout:"passage",hint:"Đọc thông tin ngắn và trả lời câu hỏi."},
  reading_medium:{title:"Đọc đoạn vừa",category:"Đọc hiểu",layout:"passage",hint:"Tìm chi tiết và quan hệ ý trong bài đọc."},
  reading_long:{title:"Đọc đoạn dài",category:"Đọc hiểu",layout:"passage",hint:"Theo dõi diễn biến và ý chính của toàn bài."},
  reading_integrated:{title:"Đọc tổng hợp",category:"Đọc hiểu",layout:"passage",hint:"Đối chiếu thông tin ở cả hai tài liệu A và B."},
  reading_thematic:{title:"Đọc chủ đề",category:"Đọc hiểu",layout:"passage",hint:"Xác định ý kiến và thông điệp của tác giả."},
  reading_information:{title:"Tìm thông tin",category:"Đọc hiểu",layout:"passage",hint:"Tra thông tin cần thiết trong thông báo và bảng."},
  listening_task:{title:"Nghe nhiệm vụ",category:"Nghe hiểu",layout:"listening",hint:"Nghe để xác định việc cần làm."},
  listening_points:{title:"Nghe điểm chính",category:"Nghe hiểu",layout:"listening",hint:"Chú ý thông tin quan trọng như thời gian, địa điểm."},
  listening_outline:{title:"Nghe khái quát",category:"Nghe hiểu",layout:"listening",hint:"Nghe toàn đoạn để chọn nội dung khái quát."},
  listening_utterance:{title:"Chọn lời nói",category:"Nghe hiểu",layout:"listening",hint:"Xem tình huống và chọn lời nói phù hợp trong audio."},
  listening_quick:{title:"Phản hồi nhanh",category:"Nghe hiểu",layout:"listening",hint:"Nghe câu nói và chọn số của phản hồi tự nhiên."},
  listening_integrated:{title:"Nghe tổng hợp",category:"Nghe hiểu",layout:"listening",hint:"Kết hợp các điều kiện và thông tin trong hội thoại."},
};
export function getQuestionPresentation(type: QuestionTypeCode | null): Presentation {
  return type ? QUESTION_PRESENTATIONS[type] : {title:"Câu hỏi trắc nghiệm",category:"Tổng hợp",layout:"choice",hint:"Chọn phương án phù hợp nhất."};
}