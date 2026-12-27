import { LoaderCircle } from "lucide-react";

import { AuthField } from "@/features/auth/components/authField";
import { Button } from "@/components/ui/button";
import { useSignIn } from "../hooks/useSignIn";

export interface SignInFormProps {
  registered?: boolean;
  onSuccess: () => void;
}

export function SignInForm({ registered = false, onSuccess }: SignInFormProps) {
  const {
    username,
    password,
    errors,
    submitting,
    setUsername,
    setPassword,
    handleSubmit,
  } = useSignIn({ onSuccess });

  return (
    <>
      {registered && (
        <div className="mb-5 rounded-lg border border-[#cdddc7] bg-[#f1f7ee] px-3 py-2.5 text-sm font-medium text-[#54704b]">
          Đăng ký thành công. Hãy đăng nhập bằng tài khoản vừa tạo.
        </div>
      )}

      <form onSubmit={handleSubmit} className="grid gap-5">
        <AuthField
          id="login-username"
          label="Tên đăng nhập"
          value={username}
          onChange={(event) => setUsername(event.target.value)}
          error={errors.username}
          disabled={submitting}
          autoComplete="username"
          placeholder="Nhập tên đăng nhập"
          autoFocus
        />
        <AuthField
          id="login-password"
          label="Mật khẩu"
          type="password"
          value={password}
          onChange={(event) => setPassword(event.target.value)}
          error={errors.password}
          disabled={submitting}
          autoComplete="current-password"
          placeholder="Nhập mật khẩu"
        />
        <Button type="submit" className="h-12 w-full font-semibold" disabled={submitting}>
          {submitting && <LoaderCircle className="size-4 animate-spin" />}
          {submitting ? "Đang đăng nhập..." : "Đăng nhập"}
        </Button>
      </form>
    </>
  );
}
