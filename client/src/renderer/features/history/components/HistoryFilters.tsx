import { Label } from "@/components/ui/label";
import { ToggleGroup, ToggleGroupItem } from "@/components/ui/toggle-group";
import { Select, SelectTrigger, SelectValue, SelectContent, SelectItem } from "@/components/ui/select";
import type { HistoryMode, HistoryPeriod } from "../model/history-statistics";

export function HistoryFilters({mode,period,onModeChange,onPeriodChange}:{
  mode:HistoryMode; period:HistoryPeriod;
  onModeChange:(mode:HistoryMode)=>void; onPeriodChange:(period:HistoryPeriod)=>void;
}) {
  return <div className="mt-6 flex flex-wrap items-center justify-between gap-4 rounded-xl border border-[#dfdbd4] bg-white px-4 py-3">
    <ToggleGroup type="single" value={mode} onValueChange={value=>{if(value) onModeChange(value as HistoryMode);}} aria-label="Chế độ làm bài" spacing={1} className="flex-wrap">
      {([['all','Tất cả'],['room','Thi phòng'],['practice','Luyện tập']] as const).map(([value,label])=>
        <ToggleGroupItem key={value} value={value} aria-label={label} className="h-9 rounded-lg px-3 text-xs font-semibold text-[#77716c] hover:bg-[#f7f4ef] data-[state=on]:bg-[#f0e4e2] data-[state=on]:text-[#96383b]">{label}</ToggleGroupItem>)}
    </ToggleGroup>
    <div className="flex items-center gap-3">
      <Label htmlFor="history-period" className="text-xs font-normal text-[#746f69]">Thời gian</Label>
      <Select value={period} onValueChange={value=>onPeriodChange(value as HistoryPeriod)}>
        <SelectTrigger id="history-period" aria-label="Khoảng thời gian" className="min-w-[160px] rounded-lg border-[#d9d5ce] bg-white text-[#45413e] shadow-none"><SelectValue /></SelectTrigger>
        <SelectContent position="popper" align="end" className="rounded-xl border-[#dfdbd4] bg-[#fcfbf8] text-[#45413e]">
          {([['all','Toàn bộ thời gian'],['7','7 ngày qua'],['30','30 ngày qua'],['90','90 ngày qua']] as const).map(([value,label])=>
            <SelectItem key={value} value={value} className="rounded-md focus:bg-[#f0e4e2] focus:text-[#96383b]">{label}</SelectItem>)}
        </SelectContent>
      </Select>
    </div>
  </div>;
}
