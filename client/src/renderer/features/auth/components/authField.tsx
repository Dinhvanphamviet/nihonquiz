import { Eye, EyeOff } from "lucide-react";
import { useState, type InputHTMLAttributes } from "react";
import { Button } from "@/components/ui/button";
import { Input } from "@/components/ui/input";
import { Label } from "@/components/ui/label";

export interface AuthFieldProps extends InputHTMLAttributes<HTMLInputElement> {
  label: string;
  error?: string;
  hint?: string;
}

export function AuthField({ label, error, hint, type, id, ...props }: AuthFieldProps) {
  const [visible, setVisible] = useState(false);
  const isPassword = type === "password";
  const inputType = isPassword && visible ? "text" : type;

  return (
    <div data-slot="auth-field">
      <Label htmlFor={id} className="block text-sm font-semibold leading-5 text-[#45413e]">{label}</Label>
      <span data-slot="auth-input-wrap" className="relative mt-2 block">
        <Input
          data-auth-input="true"
          id={id}
          type={inputType}
          aria-invalid={Boolean(error)}
          aria-describedby={[hint ? `${id}-hint` : '', error ? `${id}-error` : ''].filter(Boolean).join(' ') || undefined}
          className={`h-[46px] w-full rounded-lg border bg-white px-3 text-sm font-normal shadow-none outline-none transition-colors placeholder:text-[#aaa59f] focus:ring-2 disabled:bg-[#f1efeb] ${
            isPassword ? "pr-11" : ""
          } ${
            error
              ? "border-[#b94a4a] focus:border-[#b94a4a] focus:ring-[#b94a4a]/15"
              : "border-[#d9d5ce] focus:border-[#a53a3d] focus:ring-[#a53a3d]/15"
          }`}
          {...props}
        />
        {isPassword && (
          <Button
            variant="ghost"
            size="icon"
            type="button"
            aria-label={visible ? "Ẩn mật khẩu" : "Hiện mật khẩu"}
            onClick={() => setVisible((current) => !current)}
            className="absolute right-1.5 top-1/2 grid size-8 -translate-y-1/2 place-items-center rounded-md text-[#77716c] hover:bg-[#f2f0eb] focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-[#a53a3d]/35"
          >
            {visible ? <EyeOff className="size-4" /> : <Eye className="size-4" />}
          </Button>
        )}
      </span>
      {hint && <span id={`${id}-hint`} className="mt-1.5 block text-xs leading-5 text-[#77716c]">{hint}</span>}
      {error && (
        <span id={`${id}-error`} className="mt-1.5 block text-xs font-medium text-[#a23d3d]">
          {error}
        </span>
      )}
    </div>
  );
}
