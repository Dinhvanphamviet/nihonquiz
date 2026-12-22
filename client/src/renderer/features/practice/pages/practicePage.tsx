import { useCallback, useEffect, useRef, useState } from "react";
import { Link, useNavigate } from "react-router";

import { ExamConfigurationForm } from "@/features/practice/components/examConfigurationForm";
import { useExamGateway } from "@/features/exam/model/gateway";
import { PreviewNotice } from "@/features/exam/components/previewNotice";
import { PageHeader } from "@/components/layout/pageHeader";
import { Button } from "@/components/ui/button";
import type { PracticeRecovery } from "../model/practiceStartRecovery";

export function PracticePage() {
  const navigate = useNavigate(), api = useExamGateway();
  const [checking, setChecking] = useState(true), [uncertain, setUncertain] = useState(false);
  const [starting, setStarting] = useState(false);
  const [recovery, setRecovery] = useState<PracticeRecovery>({ checked: false, items: [] });
  const [error, setError] = useState("");
  const generation = useRef(0), mounted = useRef(false), recovering = useRef(false);
  const checkRecovery = useCallback(async () => {
    if (recovering.current) return;
    const request = generation.current;
    recovering.current = true; setChecking(true); setError("");
    setRecovery({ checked: false, items: [] });
    try {
      const result = await api.recoverPracticeStart?.() ?? { checked: false, items: [] };
      if (!mounted.current || request !== generation.current) return;
      setRecovery(result); setUncertain(false);
    } catch (cause) {
      if (!mounted.current || request !== generation.current) return;
      setUncertain(true);
      setError(cause instanceof Error ? cause.message : "Chưa kiểm tra được bài đã tạo.");
    } finally {
      if (request === generation.current) {
        recovering.current = false;
        if (mounted.current) setChecking(false);
      }
    }
  }, [api]);
  useEffect(() => {
    mounted.current = true;
    void checkRecovery();
    return () => { mounted.current = false; generation.current++; recovering.current = false; };
  }, [checkRecovery]);
  return (
    <div data-slot="practice-page" className="min-w-0">
      <PageHeader title="Luyện tập" compact description="Chọn trình độ và nội dung bạn muốn ôn luyện." />
      <PreviewNotice />
      {checking && <p role="status" className="mt-5 text-sm text-muted-foreground">Đang kiểm tra bài luyện tập…</p>}
      {starting && <p role="status" className="mt-5 text-sm text-muted-foreground">Đang chuẩn bị bài luyện tập. Vui lòng chờ…</p>}
      {!starting && !checking && (uncertain || recovery.checked) && <section aria-label="Kiểm tra bài vừa tạo" className="mt-5 rounded-xl border bg-card p-5">
        {uncertain ? <>
          <p className="text-sm">Chưa xác nhận được bài vừa tạo. Kiểm tra trước khi bắt đầu lại để tránh tạo trùng.</p>
          {error && <p role="alert" className="mt-2 text-sm text-primary">{error}</p>}
          <Button variant="outline" className="mt-3" disabled={checking} onClick={() => void checkRecovery()}>Kiểm tra bài đã tạo</Button>
        </> : <>
          <p className="text-sm">{recovery.items.length ? "Đã tìm thấy bài mới. Bạn có thể mở lại bên dưới hoặc tạo bài khác." : "Chưa tìm thấy bài mới trong lần kiểm tra này."}</p>
          {recovery.items.length > 0 && <ul className="mt-3 divide-y">{recovery.items.map(exam => <li key={exam.exam_id} className="flex flex-wrap items-center justify-between gap-3 py-2 text-sm">
            <span>Bài luyện tập #{exam.exam_id}</span>
            <Button variant="outline" size="sm" asChild><Link to={`/app/practice/${exam.exam_id}/${exam.submitted_at !== null || exam.status === "finished" ? "result" : "exam"}`}>
              {exam.submitted_at !== null || exam.status === "finished" ? "Xem kết quả" : "Tiếp tục làm bài"}
            </Link></Button>
          </li>)}</ul>}
        </>}
      </section>}
      <ExamConfigurationForm purpose="practice" blocked={checking || uncertain} onSubmit={async config => {
        const request = generation.current;
        setStarting(true); setRecovery({ checked: false, items: [] }); setError("");
        try {
          const created = await api.startPractice(config);
          if (mounted.current && request === generation.current)
            navigate(`/app/practice/${created.id}/exam`, { replace: true });
        } catch (cause) {
          if (mounted.current && request === generation.current && cause && typeof cause === "object" &&
            "code" in cause && cause.code === "OUTCOME_UNKNOWN") {
            setUncertain(true);
            return;
          }
          throw cause;
        } finally {
          if (mounted.current && request === generation.current) setStarting(false);
        }
      }} />
    </div>
  );
}
