import { Label } from "@/components/ui/label";
import { Select, SelectTrigger, SelectValue, SelectContent, SelectItem } from "@/components/ui/select";

export function ConfigSelect({id,label,ariaLabel=label,value,options,placeholder,disabled,onChange,compact=false,className=""}:{
  id:string;label:string;ariaLabel?:string;value:string;options:{value:string;label:string}[];
  className?:string;placeholder?:string;disabled?:boolean;onChange:(value:string)=>void;compact?:boolean;
}){
  return <div className={`min-w-0 ${className}`}>
    <Label htmlFor={id} className={`${compact?"text-xs":"text-sm"} font-semibold leading-5`}>{label}</Label>
    <Select value={value} disabled={disabled} onValueChange={onChange}>
      <SelectTrigger id={id} aria-label={ariaLabel} className="mt-2 h-10 w-full min-w-0 rounded-lg border-[#d9d5ce] bg-white px-3 text-sm font-normal text-[#35322f] shadow-none data-[size=default]:h-10 [&_[data-slot=select-value]]:min-w-0 [&_[data-slot=select-value]]:truncate"><SelectValue placeholder={placeholder} /></SelectTrigger>
      <SelectContent position="popper" align="start" className="max-h-[min(18rem,var(--radix-select-content-available-height))] max-w-[calc(100vw-2rem)] rounded-xl border-[#dfdbd4] bg-[#fcfbf8] text-[#45413e]">
        {options.map(option=><SelectItem key={option.value} value={option.value} data-value={option.value} className="rounded-md focus:bg-[#f0e4e2] focus:text-[#96383b]">{option.label}</SelectItem>)}
      </SelectContent>
    </Select>
  </div>;
}
