import { UserRound } from "lucide-react";
import { useEffect, useRef, useState, type FormEvent } from 'react';

import { Button } from "@/components/ui/button";
import { Dialog, DialogContent, DialogDescription, DialogTitle } from "@/components/ui/dialog";
import type { User } from '@shared/models';
import { useAuth } from '@/features/auth/hooks/useAuth';
import { useConnection } from '@/app/providers';
import { AuthField } from '@/features/auth/components/authField';
import { displayNameError } from '@/features/auth/lib/validation';

export interface AccountInfoDialogProps {
  user: User;
  open: boolean;
  onOpenChange: (open: boolean) => void;
}

export function AccountInfoDialog({ user, open, onOpenChange }: AccountInfoDialogProps) {
  const auth = useAuth(), connection = useConnection();
  const [editing, setEditing] = useState(false), [name, setName] = useState(user.display_name);
  const [error, setError] = useState<string | undefined>();
  const [reading, setReading] = useState(false);
  const read = useRef(0);
  useEffect(() => {
    const current = ++read.current;
    setEditing(false); setError(undefined); setName(user.display_name);
    if (!open) return;
    setReading(true);
    void auth.getProfile().then(result => {
      if (current !== read.current) return;
      setReading(false);
      if (result?.ok) setName(result.data.user.display_name);
      else if (result) setError(result.error.message);
    });
    return () => { ++read.current; };
  }, [open, user.id]);
  const save = async (event: FormEvent) => {
    event.preventDefault();
    if (auth.pending || reading) return;
    const invalid = displayNameError(name);
    setError(invalid);
    if (invalid) return;
    const current = read.current;
    const result = await auth.updateProfile({ display_name: name.trim() });
    if (read.current !== current) return;
    if (result?.ok) setEditing(false);
    else if (result) setError(result.error.message);
  };
  return (
    <Dialog open={open} onOpenChange={onOpenChange}>
      <DialogContent>
        <span className="mb-4 grid size-10 place-items-center rounded-lg bg-[#f0e4e2] text-[#96383b]">
          <UserRound className="size-5" />
        </span>
        <DialogTitle>Thông tin tài khoản</DialogTitle>
        <DialogDescription className="mt-2">
          Thông tin hồ sơ đang sử dụng trong phiên đăng nhập này.
        </DialogDescription>

        <dl className="my-6 divide-y divide-[#e8e4de] rounded-xl border border-[#e1ddd6] bg-white px-4">
          <div className="flex items-center justify-between py-3.5 text-sm">
            <dt className="text-[#77716c]">Tên hiển thị</dt>
            <dd className="max-w-[65%] break-words text-right font-bold">{user.display_name}</dd>
          </div>
          <div className="flex items-center justify-between py-3.5 text-sm">
            <dt className="text-[#77716c]">Tên đăng nhập</dt>
            <dd className="font-mono font-bold">{user.username}</dd>
          </div>
        </dl>

        {reading && <p role="status" className="mb-4 text-sm text-muted-foreground">Đang tải thông tin tài khoản…</p>}
        {error && <p role="alert" className="mb-4 text-sm text-[#963f3f]">{error}</p>}
        {editing ? <form onSubmit={save} className="grid gap-4">
          <AuthField id="profile-name" label="Tên hiển thị" value={name} onChange={event => setName(event.target.value)} disabled={auth.pending} autoComplete="name" />
          <div className="flex justify-end gap-2">
            <Button variant="outline" disabled={auth.pending} onClick={() => setEditing(false)}>Hủy</Button>
            <Button type="submit" disabled={auth.pending || reading || connection.status.state !== 'connected'}>{auth.pending ? 'Đang lưu…' : 'Lưu thay đổi'}</Button>
          </div>
        </form> : <div className="flex justify-end gap-2">
          <Button variant="outline" disabled={auth.pending || reading || connection.status.state !== 'connected'} onClick={() => { setName(user.display_name); setError(undefined); setEditing(true); }}>Sửa tên hiển thị</Button>
          <Button onClick={() => onOpenChange(false)}>Đóng</Button>
        </div>}
      </DialogContent>
    </Dialog>
  );
}
