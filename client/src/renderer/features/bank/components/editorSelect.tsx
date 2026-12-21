import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from '@/components/ui/select'

export function EditorSelect({ id, label, displayLabel, value, options, onChange, disabled = false, invalid = false }: {
  id: string; label: string; value: string; options: readonly { value: string; label: string; disabled?: boolean }[]
  onChange: (value: string) => void; disabled?: boolean; invalid?: boolean; displayLabel?: string
}) {
  return <div className="flex min-w-0 flex-col gap-2 text-sm">
    <label htmlFor={id}>{displayLabel ?? label}</label>
    <Select value={value} onValueChange={onChange} disabled={disabled}>
      <SelectTrigger id={id} aria-label={label} aria-invalid={invalid || undefined} aria-describedby={invalid ? `${id}-error` : undefined} className="h-10 w-full bg-white"><SelectValue /></SelectTrigger>
      <SelectContent position="popper" className="data-[state=open]:animate-none data-[state=closed]:animate-none">{options.map(option => <SelectItem key={option.value} value={option.value} disabled={option.disabled}>{option.label}</SelectItem>)}</SelectContent>
    </Select>
  </div>
}
