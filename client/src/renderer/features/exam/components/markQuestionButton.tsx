import { Flag } from "lucide-react";
import { Button } from "@/components/ui/button";
export function MarkQuestionButton({marked,disabled,onToggle}:{marked:boolean;disabled:boolean;onToggle:()=>void}){
  return <Button size="sm" variant="outline" aria-pressed={marked} disabled={disabled} onClick={onToggle}
    className={marked?"border-[#c8a17a] bg-[#f8efdf] text-[#805c32] hover:bg-[#f3e5cd]":""}>
    <Flag className={`size-3.5 ${marked?"fill-current":""}`} />{marked?"Đã đánh dấu":"Đánh dấu"}
  </Button>;
}
