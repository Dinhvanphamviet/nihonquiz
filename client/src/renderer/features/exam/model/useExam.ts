import { useCallback, useEffect, useRef, useState } from "react";
import { useExamGateway } from "./gateway";
import { loadExam, type ExamData } from "./loadExam";

export function useExam(examId: string) {
  const api = useExamGateway();
  const [data, setData] = useState<ExamData | null>(null);
  const current = useRef<ExamData | null>(null);
  const [error, setError] = useState(""), [saveError, setSaveError] = useState("");
  const [loading, setLoading] = useState(true), [saving, setSaving] = useState(false), [submitting, setSubmitting] = useState(false);
  const [saveStatus, setSaveStatus] = useState(""), [now, setNow] = useState(0);
  const generation = useRef(0), savingRef = useRef(false), submittingRef = useRef(false);
  const anchor = useRef({ server: 0, local: 0 });
  const checkedBoundary = useRef("");

  const commit = useCallback((value: ExamData) => { current.current = value; setData(value); }, []);
  const reload = useCallback(async () => {
    const request = ++generation.current;
    setLoading(true); setError("");
    try {
      const next = await loadExam(examId, api);
      if (request !== generation.current) return;
      anchor.current = { server: next.session.server_time, local: performance.now() };
      setNow(next.session.server_time); commit(next);
    } catch (e) {
      if (request === generation.current) setError(e instanceof Error ? e.message : "Không thể tải bài thi.");
    } finally { if (request === generation.current) setLoading(false); }
  }, [examId, commit, api]);

  useEffect(() => {
    current.current = null; setData(null); checkedBoundary.current = ""; setSaveError(""); setSaveStatus("");
    void reload();
    const unsubscribe = api.subscribeRoomChanges(id => { if (id === examId) void reload(); });
    const recover = () => { if (document.visibilityState === "visible") void reload(); };
    document.addEventListener("visibilitychange", recover);
    return () => { generation.current++; unsubscribe(); document.removeEventListener("visibilitychange", recover); };
  }, [examId, reload, api]);
  useEffect(() => {
    const timer = setInterval(() => {
      if (anchor.current.server) setNow(anchor.current.server + Math.floor((performance.now() - anchor.current.local) / 1000));
    }, 1000);
    return () => clearInterval(timer);
  }, []);

  const exam = data?.session.exam;
  const section = exam?.sections.find(s => s.position === exam.current_section_position);
  const sectionDeadline = exam?.started_at && section ? exam.started_at + section.start_offset_seconds + section.duration_seconds : null;
  const remaining = Math.max(0, (exam?.deadline_at ?? now) - now);
  const sectionRemaining = Math.max(0, (sectionDeadline ?? now) - now);
  const closed = !exam || exam.status !== "running" || exam.attempt.submitted_at !== null || remaining === 0 || sectionRemaining === 0;
  useEffect(() => {
    if (!exam || loading || exam.attempt.submitted_at !== null || exam.status !== "running") return;
    const key = `${exam.exam_id}:${exam.current_section_position}:${sectionDeadline}`;
    if (now >= (sectionDeadline ?? Infinity) && checkedBoundary.current !== key) {
      checkedBoundary.current = key; void reload();
    }
  }, [exam, now, sectionDeadline, loading, reload]);

  async function choose(position: number, selected: number | null) {
    if (savingRef.current || submittingRef.current || loading || closed || !current.current) return;
    savingRef.current = true; setSaving(true); setSaveError(""); setSaveStatus("Đang lưu…");
    const request = generation.current;
    const previous = current.current.answers[position];
    const next = { ...current.current, answers: { ...current.current.answers } };
    if (selected === null) delete next.answers[position]; else next.answers[position] = selected;
    commit(next);
    try {
      const response = await api.saveExamAnswer(examId, position, selected);
      if (request !== generation.current || !current.current) return;
      commit({ ...current.current, session: { ...current.current.session, exam: { ...current.current.session.exam,
        attempt: { ...current.current.session.exam.attempt, answers_revision: response.answers_revision,
          answer_count: Object.keys(current.current.answers).length } } } });
      setSaveStatus("Đã lưu đáp án");
    } catch (e) {
      if (request !== generation.current || !current.current) return;
      const rollback = { ...current.current, answers: { ...current.current.answers } };
      if (previous === undefined) delete rollback.answers[position]; else rollback.answers[position] = previous;
      commit(rollback); setSaveStatus("");
      setSaveError(e instanceof Error ? e.message : "Chưa lưu được đáp án. Vui lòng chọn lại.");
      void reload();
    } finally { savingRef.current = false; setSaving(false); }
  }
  async function submit() {
    if (submittingRef.current || savingRef.current) throw new Error("Vui lòng chờ lưu đáp án hoàn tất.");
    submittingRef.current = true; setSubmitting(true);
    try { await api.submitExam(examId); await reload(); }
    finally { submittingRef.current = false; setSubmitting(false); }
  }
  return { data, error, saveError, loading, saving, submitting, saveStatus, now, remaining, sectionRemaining, closed, reload, choose, submit };
}