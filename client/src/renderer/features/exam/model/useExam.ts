import { useCallback, useEffect, useRef, useState } from "react";
import { toast } from "sonner";
import { useExamGateway } from "./gateway";
import { isPreviewExam } from "./previewAdapter";
import { loadExam, type ExamData } from "./loadExam";

function applyAnswer(answers: ExamData["answers"], position: number, selected: number | null) {
  if (selected === null) delete answers[position];
  else answers[position] = selected;
}

export function useExam(examId: string) {
  const api = useExamGateway();
  const [data, setData] = useState<ExamData | null>(null);
  const current = useRef<ExamData | null>(null);
  const draftAnswers = useRef(new Map<number, number | null>());
  const [error, setError] = useState(""), [saveError, setSaveError] = useState("");
  const [loading, setLoading] = useState(true), [saving, setSaving] = useState(false), [submitting, setSubmitting] = useState(false);
  const [now, setNow] = useState(0);
  const generation = useRef(0), savingRef = useRef(false), submittingRef = useRef(false);
  const anchor = useRef({ server: 0, local: 0 });
  const preview = isPreviewExam(examId);
  const ready = useRef(preview);
  const [online, setOnline] = useState(preview);
  const [statusRetry, setStatusRetry] = useState(0);
  const checkedBoundary = useRef("");
  const requiredRevision = useRef(0);
  const [notifiedRevision, setNotifiedRevision] = useState(0);

  const commit = useCallback((value: ExamData) => {
    current.current = value;
    setData(value);
  }, []);
  const reload = useCallback(async () => {
    if (!ready.current) { setStatusRetry(value => value + 1); return; }
    const request = ++generation.current;
    setLoading(true); setError("");
    try {
      const next = await loadExam(examId, api, preview);
      if (request !== generation.current) return;
      anchor.current = { server: next.session.server_time, local: performance.now() };
      const previous = current.current;
      if (previous?.session.exam.current_section_position !== next.session.exam.current_section_position ||
        next.session.exam.attempt.submitted_at !== null) {
        draftAnswers.current.clear();
      } else {
        for (const [position, selected] of draftAnswers.current) {
          if (selected === (next.answers[position] ?? null)) draftAnswers.current.delete(position);
        }
      }
      // Phần đang thi dùng bản chụp cố định. Giữ media trên giao diện khi tải lại đáp án.
      const sameSection = !preview && previous?.session.exam.exam_id === next.session.exam.exam_id
        && previous.session.exam.current_section_position === next.session.exam.current_section_position
        && previous.questions.length > 0 && next.questions.length > 0;
      setNow(next.session.server_time);
      commit(sameSection ? { ...next, questions: previous.questions } : next);
    } catch (e) {
      if (request === generation.current) setError(e instanceof Error ? e.message : "Không thể tải bài thi.");
    } finally { if (request === generation.current) setLoading(false); }
  }, [examId, commit, api, preview]);

  useEffect(() => {
    current.current = null; draftAnswers.current.clear(); setData(null); checkedBoundary.current = ""; setSaveError("");
    requiredRevision.current = 0; setNotifiedRevision(0);
    let alive = true, connectionRevision = 0, authRevision = 0;
    let connected = preview, authenticated = preview;
    function syncReady() {
      if (!alive) return;
      const next = connected && authenticated;
      const wasReady = ready.current;
      ready.current = next;
      setOnline(next);
      if (!next) {
        generation.current++;
        current.current = null;
        draftAnswers.current.clear();
        setData(null);
        requiredRevision.current = 0; setNotifiedRevision(0);
        setSaveError("");
        setLoading(false);
        setError("Đang kết nối lại. Đáp án và trạng thái nộp sẽ được đọc từ máy chủ.");
      } else if (!wasReady) {
        void reload();
      }
    }
    ready.current = preview;
    if (preview) void reload();
    const unsubscribe = api.subscribeRoomChanges(id => { if (id === examId) void reload(); });
    const offAttempt = preview ? undefined : window.desktop.onAttemptUpdated(event => {
      if (!alive || !ready.current || String(event.exam_id) !== examId ||
        event.answers_revision <= requiredRevision.current ||
        event.answers_revision <= (current.current?.session.exam.attempt.answers_revision ?? 0)) return;
      requiredRevision.current = event.answers_revision;
      setNotifiedRevision(event.answers_revision);
    });
    const offConnection = preview ? undefined : window.desktop.onConnectionStatus(status => {
      ++connectionRevision;
      connected = status.state === "connected";
      syncReady();
    });
    const offAuth = preview ? undefined : window.desktop.onAuthState(state => {
      ++authRevision;
      authenticated = state.status === "authenticated";
      syncReady();
    });
    if (!preview) {
      void Promise.all([window.desktop.getConnectionStatus(), window.desktop.getAuthState()]).then(([status, auth]) => {
        if (!alive) return;
        if (connectionRevision === 0) connected = status.state === "connected";
        if (authRevision === 0) authenticated = auth.status === "authenticated";
        syncReady();
      }).catch(() => { if (alive && !ready.current) syncReady(); });
    }
    const recover = () => { if (document.visibilityState === "visible" && !savingRef.current) void reload(); };
    document.addEventListener("visibilitychange", recover);
    return () => { alive = false; ready.current = false; generation.current++; unsubscribe(); offAttempt?.(); offConnection?.(); offAuth?.(); document.removeEventListener("visibilitychange", recover); };
  }, [examId, reload, api, preview, statusRetry]);
  useEffect(() => {
    const timer = setInterval(() => {
      if (anchor.current.server) setNow(anchor.current.server + Math.floor((performance.now() - anchor.current.local) / 1000));
    }, 1000);
    return () => clearInterval(timer);
  }, []);

  const exam = data?.session.exam;
  // Chờ thao tác ghi trên máy hoàn tất. Sự kiện của thao tác đó có thể đến trước phản hồi IPC.
  useEffect(() => {
    if (online && !loading && !saving && !submitting && !error && exam?.status === "running"
      && exam.attempt.submitted_at === null && notifiedRevision > exam.attempt.answers_revision) void reload();
  }, [online, loading, saving, submitting, error, exam, notifiedRevision, reload]);

  const section = exam?.sections.find(s => s.position === exam.current_section_position);
  const sectionDeadline = exam?.started_at && section ? exam.started_at + section.start_offset_seconds + section.duration_seconds : null;
  const remaining = Math.max(0, (exam?.deadline_at ?? now) - now);
  const sectionRemaining = Math.max(0, (sectionDeadline ?? now) - now);
  const closed = !online || !!error || !exam || exam.status !== "running" || exam.attempt.submitted_at !== null || remaining === 0 || sectionRemaining === 0;
  useEffect(() => {
    if (!exam || loading || exam.attempt.submitted_at !== null || exam.status !== "running") return;
    const key = `${exam.exam_id}:${exam.current_section_position}:${sectionDeadline}`;
    if (now >= (sectionDeadline ?? Infinity) && checkedBoundary.current !== key) {
      checkedBoundary.current = key; void reload();
    }
  }, [exam, now, sectionDeadline, loading, reload]);

  function getDraft(position: number): number | null {
    const choice = draftAnswers.current.get(position);
    return choice === undefined ? (current.current?.answers[position] ?? null) : choice;
  }

  function setDraft(position: number, selected: number | null) {
    if (selected === (current.current?.answers[position] ?? null)) draftAnswers.current.delete(position);
    else draftAnswers.current.set(position, selected);
  }

  async function saveAnswer(position: number) {
    const confirmed = current.current;
    const selected = draftAnswers.current.get(position);
    if (!ready.current || submittingRef.current || savingRef.current || loading || closed || !confirmed || selected === undefined) return;
    const revision = confirmed.session.exam.attempt.answers_revision;
    if (requiredRevision.current > revision) return;
    if (selected === (confirmed.answers[position] ?? null)) {
      draftAnswers.current.delete(position);
      return;
    }

    savingRef.current = true;
    setSaving(true);
    setSaveError("");
    const request = generation.current;
    try {
      const response = await api.saveExamAnswer(examId, position, selected);
      if (request !== generation.current) return;
      if (response.answers_revision !== revision + 1 || requiredRevision.current > response.answers_revision) {
        await reload();
        return;
      }
      if (draftAnswers.current.get(position) === selected) draftAnswers.current.delete(position);
      const answers = { ...confirmed.answers };
      applyAnswer(answers, position, selected);
      commit({ ...confirmed, answers, session: { ...confirmed.session, exam: { ...confirmed.session.exam,
        attempt: { ...confirmed.session.exam.attempt, answers_revision: response.answers_revision,
          answer_count: Object.keys(answers).length } } } });
    } catch (e) {
      if (request !== generation.current) return;
      const message = e instanceof Error ? e.message : "Chưa lưu được đáp án. Vui lòng bấm Lưu đáp án để thử lại.";
      setSaveError(message);
      toast.error(message);
      await reload();
    } finally { savingRef.current = false; setSaving(false); }
  }
  async function submit() {
    if (!ready.current || submittingRef.current || savingRef.current || loading || closed || !current.current
      || requiredRevision.current > current.current.session.exam.attempt.answers_revision)
      throw new Error("Chưa thể nộp bài. Vui lòng kiểm tra trạng thái bài thi.");
    submittingRef.current = true; setSubmitting(true);
    try {
      await api.submitExam(examId);
      await reload();
    } catch (error) {
      // Có thể bài đã nộp dù phản hồi bị mất. Đọc lại trạng thái để tránh gửi yêu cầu nộp lần nữa.
      await reload();
      throw error;
    }
    finally { submittingRef.current = false; setSubmitting(false); }
  }
  return { data, error, saveError, loading, saving, submitting, now, remaining, sectionRemaining, closed, reload, getDraft, setDraft, saveAnswer, submit };
}
