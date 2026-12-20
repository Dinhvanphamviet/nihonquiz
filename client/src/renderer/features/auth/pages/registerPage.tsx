import { useNavigate } from "react-router";

import { SignUpForm } from "@/features/auth/components/signUpForm";
import { AuthPageShell } from "@/features/auth/components/authPageShell";

export function RegisterPage() {
  const navigate = useNavigate();

  return (
    <AuthPageShell
      title="Tạo tài khoản NihonQuiz"
      description="Bắt đầu luyện tập tiếng Nhật và lưu lại tiến bộ của bạn."
      activeTab="register"
      onBack={() => navigate("/")}
      onSelectTab={(tab) => navigate(tab === "register" ? "/register" : "/login")}
    >
      <SignUpForm
        onSuccess={() => navigate("/login", { replace: true, state: { registered: true } })}
      />
    </AuthPageShell>
  );
}
