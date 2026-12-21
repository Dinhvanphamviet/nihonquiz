import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from '@/components/ui/select'

export function BankFilterSelect({ id, label, value, options, onChange }: {
  id: string
  label: string
  value: string
  options: readonly { value: string; label: string }[]
  onChange: (value: string) => void
}) {
  return <div className="min-w-0 text-xs">
    <label htmlFor={id}>{label}</label>
    <Select value={value} onValueChange={onChange}>
      <SelectTrigger id={id} aria-label={`Lọc ${label.toLocaleLowerCase('vi')}`} className="mt-1 h-10 w-full rounded-lg border-[#d9d5ce] bg-white shadow-none"><SelectValue /></SelectTrigger>
      <SelectContent position="popper" className="data-[state=open]:animate-none data-[state=closed]:animate-none">{options.map(option => <SelectItem key={option.value} value={option.value}>{option.label}</SelectItem>)}</SelectContent>
    </Select>
  </div>
}
