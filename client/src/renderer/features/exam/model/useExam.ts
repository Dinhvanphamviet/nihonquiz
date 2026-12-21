import { useCallback, useEffect, useRef, useState } from "react";
import { useExamGateway } from "./gateway";
import { isPreviewExam } from "./previewAdapter";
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
  const preview = isPreviewExam(examId);
  const ready = useRef(preview);
  const [online, setOnline] = useState(preview);
  const checkedBoundary = useRef("");
  const requiredRevision = useRef(0);
  const [notifiedRevision, setNotifiedRevision] = useState(0);

  const commit = useCallback((value: ExamData) => { current.current = value; setData(value); }, []);
  const reload = useCallback(async () => {
    if (!ready.current) return;
    const request = ++generation.current;
    setLoading(true); setError("");
    try {
      const next = await loadExam(examId, api, preview);
      if (request !== generation.current) return;
      anchor.current = { server: next.session.server_time, local: performance.now() };
      const previous = current.current;
      // A live section is an immutable snapshot. Keep its media mounted on answer refresh.
      const sameSection = !preview && previous?.session.exam.exam_id === next.session.exam.exam_id
        && previous.session.exam.current_section_position === next.session.exam.current_section_position
        && previous.groups.length > 0 && next.groups.length > 0;
      setNow(next.session.server_time);
      commit(sameSection ? { ...next, groups: previous.groups } : next);
    } catch (e) {
      if (request === generation.current) setError(e instanceof Error ? e.message : "Không thể tải bài thi.");
    } finally { if (request === generation.current) setLoading(false); }
  }, [examId, commit, api, preview]);

  useEffect(() => {
    current.current = null; setData(null); checkedBoundary.current = ""; setSaveError(""); setSaveStatus("");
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
        setData(null);
        requiredRevision.current = 0; setNotifiedRevision(0);
        setSaveError("");
        setSaveStatus("");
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
    const recover = () => { if (document.visibilityState === "visible") void reload(); };
    document.addEventListener("visibilitychange", recover);
    return () => { alive = false; ready.current = false; generation.current++; unsubscribe(); offAttempt?.(); offConnection?.(); offAuth?.(); document.removeEventListener("visibilitychange", recover); };
  }, [examId, reload, api, preview]);
  useEffect(() => {
    const timer = setInterval(() => {
      if (anchor.current.server) setNow(anchor.current.server + Math.floor((performance.now() - anchor.current.local) / 1000));
    }, 1000);
    return () => clearInterval(timer);
  }, []);

  const exam = data?.session.exam;
  // Wait for any local write to settle. Its own event can arrive before its IPC reply.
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

  async function choose(position: number, selected: number | null) {
    if (!ready.current || savingRef.current || submittingRef.current || loading || closed || !current.current
      || requiredRevision.current > current.current.session.exam.attempt.answers_revision) return;
    savingRef.current = true; setSaving(true); setSaveError(""); setSaveStatus("Đang lưu…");
    const request = generation.current;
    const previous = current.current.answers[position];
    const baseRevision = current.current.session.exam.attempt.answers_revision;
    const expectedRevision = baseRevision + Number(previous !== (selected ?? undefined));
    const next = { ...current.current, answers: { ...current.current.answers } };
    if (selected === null) delete next.answers[position]; else next.answers[position] = selected;
    commit(next);
    try {
      const response = await api.saveExamAnswer(examId, position, selected);
      if (request !== generation.current || !current.current) return;
      if (response.answers_revision !== expectedRevision || requiredRevision.current > response.answers_revision) {
        await reload();
        return;
      }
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
    if (!ready.current || submittingRef.current || savingRef.current || loading || closed || !current.current
      || requiredRevision.current > current.current.session.exam.attempt.answers_revision)
      throw new Error("Chưa thể nộp bài. Vui lòng kiểm tra trạng thái bài thi.");
    submittingRef.current = true; setSubmitting(true);
    try {
      await api.submitExam(examId);
      await reload();
    } catch (error) {
      // A lost reply can follow a committed submission. Read state instead of repeating the write.
      await reload();
      throw error;
    }
    finally { submittingRef.current = false; setSubmitting(false); }
  }
  return { data, error, saveError, loading, saving, submitting, saveStatus, now, remaining, sectionRemaining, closed, reload, choose, submit };
}