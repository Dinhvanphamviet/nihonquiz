import { ArrowLeft, LoaderCircle } from "lucide-react";
import { useRef, useState } from "react";
import { Button } from "@/components/ui/button";
import { Dialog, DialogContent, DialogTitle, DialogDescription } from "@/components/ui/dialog";

export function ExitExamButton({disabled,onSubmit}:{disabled:boolean;onSubmit:()=>Promise<void>}){
  const [open,setOpen]=useState(false);
  const [busy,setBusy]=useState(false);
  const [error,setError]=useState("");
  const inFlight=useRef(false);
  async function confirm(){
    if(inFlight.current || disabled)return;
    inFlight.current=true;setBusy(true);setError("");
    try {await onSubmit();setOpen(false);}
    catch(e){setError(e instanceof Error?e.message:"Chưa xác nhận được việc nộp bài. Vui lòng thử lại.");}
    finally{inFlight.current=false;setBusy(false);}
  }
  return <>
    <Button variant="outline" disabled={disabled || busy} onClick={()=>{setError("");setOpen(true);}}><ArrowLeft className="size-4" />Rời màn làm bài</Button>
    <Dialog open={open} onOpenChange={value=>{if(!busy)setOpen(value);}}>
      <DialogContent showCloseButton={!busy}>
        <DialogTitle>Nộp bài ngay?</DialogTitle>
        <DialogDescription className="mt-3 leading-6">Bạn sẽ nộp bài và xem kết quả. Chỉ những đáp án đã lưu mới được chấm. Sau khi nộp, bạn không thể sửa đáp án.</DialogDescription>
        <div className="mt-6 flex flex-wrap justify-end gap-3">
          <Button variant="outline" disabled={busy} onClick={()=>setOpen(false)}>Tiếp tục làm bài</Button>
          <Button disabled={disabled || busy} onClick={()=>void confirm()}>{busy&&<LoaderCircle className="size-4 animate-spin" />}{busy?"Đang nộp bài…":"Nộp bài"}</Button>
        </div>
        {error&&<p role="alert" className="mt-4 text-sm text-[#a53a3d]">{error}</p>}
      </DialogContent>
    </Dialog>
  </>;
}
