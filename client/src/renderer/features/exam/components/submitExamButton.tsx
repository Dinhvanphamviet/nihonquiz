import { Send } from "lucide-react";
import { useRef, useState } from "react";
import { Button } from "@/components/ui/button";
import { Dialog, DialogContent, DialogTitle, DialogDescription } from "@/components/ui/dialog";

export function SubmitExamButton({ answered, total, disabled, onSubmit }: {
  answered: number; total: number; disabled: boolean; onSubmit: () => Promise<void>;
}) {
  const [open, setOpen] = useState(false), [busy, setBusy] = useState(false), [error, setError] = useState("");
  const inFlight = useRef(false);
  async function confirm() {
    if (inFlight.current) return;
    inFlight.current = true; setBusy(true); setError("");
    try { await onSubmit(); setOpen(false); }
    catch (e) { setError(e instanceof Error ? e.message : "Chưa xác nhận được việc nộp bài. Vui lòng thử lại."); }
    finally { inFlight.current = false; setBusy(false); }
  }
  return <>
    <Button className="w-full" disabled={disabled} onClick={() => { setError(""); setOpen(true); }}><Send className="size-4" />Nộp bài</Button>
    <Dialog open={open} onOpenChange={next => { if (!busy) setOpen(next); }}>
      <DialogContent showCloseButton={!busy}>
        <DialogTitle>Nộp bài thi?</DialogTitle>
        <DialogDescription className="mt-3 leading-6">
          Bạn đã trả lời {answered}/{total} câu{answered < total ? `, còn ${total - answered} câu chưa trả lời` : ""}.
          {" "}Chỉ những đáp án đã lưu mới được chấm. Sau khi nộp, bạn không thể sửa đáp án. Nộp bài cá nhân không kết thúc phòng của mọi người.
        </DialogDescription>
        {error && <p role="alert" className="mt-4 text-sm text-[#a53a3d]">{error}</p>}
        <div className="mt-6 flex justify-end gap-3">
          <Button variant="outline" disabled={busy} onClick={() => setOpen(false)}>Tiếp tục làm bài</Button>
          <Button disabled={busy} onClick={() => void confirm()}>{busy ? "Đang nộp…" : "Xác nhận nộp bài"}</Button>
        </div>
      </DialogContent>
    </Dialog>
  </>;
}