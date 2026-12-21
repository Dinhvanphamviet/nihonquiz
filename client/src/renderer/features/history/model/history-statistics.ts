import type { Result } from "@shared/models";
import { resultDate } from "../lib/format-result";
export type HistoryMode = "all" | "room" | "practice";
export type HistoryPeriod = "all" | "7" | "30" | "90";
export function filterHistory(results: Result[], mode: HistoryMode, period: HistoryPeriod, now = Date.now()) {
  const since = period === "all" ? 0 : now / 1000 - Number(period) * 86400;
  return results.filter(result => (mode === "all" || result.mode === mode) && result.submitted_at >= since);
}
export function summarizeHistory(results: Result[]) {
  const correct = results.reduce((n,r) => n + r.correct_count, 0);
  const questions = results.reduce((n,r) => n + r.question_count, 0);
  return { count:results.length, correct, questions, percent:questions ? correct / questions * 100 : 0,
    best:results.reduce((best,r) => Math.max(best, r.question_count ? r.correct_count / r.question_count * 100 : 0),0),
    seconds:results.reduce((n,r) => n + Math.max(0,r.submitted_at-r.started_at),0) };
}
export function buildHistorySeries(results: Result[]) {
  const days = new Map<string, {date:Date; room:{correct:number;total:number}; practice:{correct:number;total:number}}>();
  for (const result of [...results].sort((a,b) => a.submitted_at-b.submitted_at)) {
    const date = resultDate(result.submitted_at);
    if (!date) continue;
    const key = `${date.getFullYear()}-${date.getMonth()}-${date.getDate()}`;
    if (!days.has(key)) days.set(key,{date,room:{correct:0,total:0},practice:{correct:0,total:0}});
    const bucket = days.get(key)![result.mode];
    bucket.correct += result.correct_count; bucket.total += result.question_count;
  }
  return [...days.values()].map(day => ({date:day.date,
    room:day.room.total ? day.room.correct/day.room.total*100 : null,
    practice:day.practice.total ? day.practice.correct/day.practice.total*100 : null}));
}
