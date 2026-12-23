import type { Result } from "@shared/models";
export const resultPercent = (result: Result) => result.question_count > 0 ? result.correct_count / result.question_count * 100 : 0;
export const resultName = (result: Result) => result.mode === "room" ? `Phòng ${result.room_code}` : `Luyện tập #${result.exam_id}`;
export const resultReason = (result: Result) => ({manual:"Chủ động nộp",timeout:"Hết giờ",room_closed:"Phòng kết thúc"})[result.submit_reason];
/** Mốc thời gian theo giao thức có thể vượt miền của Date. Xử lý giới hạn này ở bước hiển thị. */
export function resultDate(seconds: number): Date | null {
  const date = new Date(seconds * 1000);
  return Number.isFinite(date.getTime()) ? date : null;
}
export function formatResultDate(seconds: number): string {
  const date = resultDate(seconds);
  return date ? new Intl.DateTimeFormat("vi-VN", {day:"2-digit",month:"2-digit",year:"numeric",hour:"2-digit",minute:"2-digit"}).format(date)
    : "Không hiển thị được thời điểm";
}
export const resultSeconds = (result: Result) => Math.max(0, result.submitted_at - result.started_at);
export function formatDuration(seconds: number) {
  const minutes = Math.floor(seconds / 60);
  return minutes >= 60 ? `${Math.floor(minutes / 60)} giờ ${minutes % 60} phút` : minutes > 0 ? `${minutes} phút` : `${Math.floor(seconds)} giây`;
}
