import { CircleAlert, LoaderCircle } from "lucide-react";

import { AuthField } from "@/features/auth/components/authField";
import { Button } from "@/components/ui/button";
import { useSignUp } from "../hooks/useSignUp";
import { REGISTRATION_PASSWORD_HINT } from '@shared/passwordPolicy';

export interface SignUpFormProps {
  onSuccess: () => void;
}

export function SignUpForm({ onSuccess }: SignUpFormProps) {
  const {
    values,
    errors,
    formError,
    submitting,
    connectionState,
    setField,
    openConnectionSettings,
    handleSubmit,
  } = useSignUp({ onSuccess });

  return (
    <>
      {formError && (
        <div
          role="alert"
          className="mb-5 flex items-start gap-2 rounded-lg border border-[#e1c6c3] bg-[#fbf1ef] p-3 text-sm text-[#8d4242]"
        >
          <CircleAlert className="mt-0.5 size-4 shrink-0" />
          <div className="flex-1">
            <p className="font-semibold">{formError}</p>
            {connectionState !== "connected" && (
              <Button variant="link"
                type="button"
                onClick={openConnectionSettings}
                className="mt-1 h-auto p-0 font-bold underline underline-offset-2"
              >
                Kiểm tra kết nối
              </Button>
            )}
          </div>
        </div>
      )}

      <form onSubmit={handleSubmit} className="grid gap-5">
        <AuthField
          id="register-name"
          label="Tên hiển thị"
          value={values.displayName}
          onChange={(event) => setField("displayName", event.target.value)}
          error={errors.displayName}
          disabled={submitting}
          autoComplete="name"
          placeholder="Nhập tên hiển thị"
          autoFocus
        />
        <AuthField
          id="register-username"
          label="Tên đăng nhập"
          value={values.username}
          onChange={(event) => setField("username", event.target.value)}
          error={errors.username}
          disabled={submitting}
          autoComplete="username"
          placeholder="Chọn tên đăng nhập"
        />
        <AuthField
          id="register-password"
          label="Mật khẩu"
          type="password"
          value={values.password}
          onChange={(event) => setField("password", event.target.value)}
          error={errors.password}
          disabled={submitting}
          autoComplete="new-password"
          placeholder="Tạo mật khẩu"
          hint={REGISTRATION_PASSWORD_HINT}
        />
        <AuthField
          id="register-confirm-password"
          label="Xác nhận mật khẩu"
          type="password"
          value={values.confirmPassword}
          onChange={(event) => setField("confirmPassword", event.target.value)}
          error={errors.confirmPassword}
          disabled={submitting}
          autoComplete="new-password"
          placeholder="Nhập lại mật khẩu"
        />
        <div>
          <Button type="submit" className="h-12 w-full font-semibold" disabled={submitting}>
            {submitting && <LoaderCircle className="size-4 animate-spin" />}
            {submitting ? "Đang tạo tài khoản..." : "Tạo tài khoản"}
          </Button>
        </div>
      </form>
    </>
  );
}
