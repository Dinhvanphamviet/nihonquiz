import { useLocation, useNavigate } from "react-router";

import { SignInForm } from "@/features/auth/components/signInForm";
import { AuthPageShell } from "@/features/auth/components/authPageShell";

export function LoginPage() {
  const navigate = useNavigate();
  const location = useLocation();
  const registered = Boolean((location.state as { registered?: boolean } | null)?.registered);

  return (
    <AuthPageShell
      title="Đăng nhập vào NihonQuiz"
      description="Tiếp tục hành trình học tiếng Nhật của bạn."
      activeTab="login"
      onBack={() => navigate("/")}
      onSelectTab={(tab) => navigate(tab === "register" ? "/register" : "/login")}
    >
      <SignInForm registered={registered} onSuccess={() => navigate("/app", { replace: true })} />
    </AuthPageShell>
  );
}
