import type { DesktopAPI } from '@shared/desktop';
import type { MyExamSummary } from '@shared/models';
import type { ExamConfigInput } from '@shared/protocol';
import { allPages } from '@/features/rooms/model/catalog';
import { unwrap } from '@/features/rooms/model/store';

export interface PracticeRecovery { checked: boolean; items: MyExamSummary[] }
const unknownStart = () => Object.assign(new Error(
  'Chưa xác nhận được bài vừa tạo. Hãy kiểm tra bài đã tạo trước khi bắt đầu lại.',
), { code: 'OUTCOME_UNKNOWN' });
const rejectedBeforeCreate = new Set([
  'INVALID_PAYLOAD', 'AUTH_REQUIRED', 'INVALID_SESSION', 'INVALID_OPERATION', 'INVALID_STATE',
  'INSUFFICIENT_QUESTIONS', 'PAYLOAD_TOO_LARGE', 'SERVER_BUSY', 'FORBIDDEN',
]);

/** Đối chiếu lượt tạo chưa rõ kết quả theo tài khoản/máy chủ, không gửi lại START_PRACTICE. */
export class PracticeStartRecovery {
  private readonly pending = new Map<string, number>();
  private readonly busy = new Set<string>();
  constructor(private readonly api: Pick<DesktopAPI, 'getAuthState' | 'getConnectionSettings' | 'listMyExams' | 'startPractice'>) {}

  private async scope() {
    const [auth, settings] = await Promise.all([this.api.getAuthState(), unwrap(this.api.getConnectionSettings())]);
    if (auth.status !== 'authenticated' || !auth.user) throw new Error('Vui lòng chờ khôi phục đăng nhập.');
    return JSON.stringify([settings?.host ?? null, settings?.port ?? null, auth.user.id]);
  }

  private list() {
    return allPages(offset => unwrap(this.api.listMyExams({ offset, limit: 100 })), () => true);
  }

  private async assertScope(scope: string) {
    if (await this.scope() !== scope) throw new Error('Phiên làm việc đã thay đổi. Vui lòng mở lại luyện tập.');
  }

  async start(config: ExamConfigInput) {
    const scope = await this.scope();
    if (this.pending.has(scope)) throw unknownStart();
    if (this.busy.has(scope)) throw new Error('Đang chuẩn bị bài luyện tập.');
    this.busy.add(scope);
    try {
      // LIST_MY_EXAMS is ordered by descending exam ID. One row is enough
      // to mark the boundary; do not download the user's entire history here.
      const before = await unwrap(this.api.listMyExams({ offset: 0, limit: 1 }));
      await this.assertScope(scope);
      this.pending.set(scope, Math.max(0, ...before.items.map(exam => exam.exam_id)));
      try {
        const result = await unwrap(this.api.startPractice({ config }));
        this.pending.delete(scope);
        return result;
      } catch (error) {
        const code = error && typeof error === 'object' && 'code' in error ? error.code : undefined;
        // IPC bị ngắt cũng có thể xảy ra sau COMMIT, nên phải giữ dấu đối chiếu.
        if (typeof code !== 'string' || !rejectedBeforeCreate.has(code)) throw unknownStart();
        this.pending.delete(scope);
        throw error;
      }
    } finally { this.busy.delete(scope); }
  }

  async recover(): Promise<PracticeRecovery> {
    if (!this.pending.size) return { checked: false, items: [] };
    const scope = await this.scope(), before = this.pending.get(scope);
    if (before === undefined) return { checked: false, items: [] };
    if (this.busy.has(scope)) throw new Error('Đang kiểm tra bài luyện tập. Vui lòng chờ.');
    this.busy.add(scope);
    try {
      const items = await this.list();
      await this.assertScope(scope);
      this.pending.delete(scope);
      return { checked: true, items: items.filter(exam => exam.mode === 'practice' && exam.exam_id > before) };
    } finally { this.busy.delete(scope); }
  }
}
