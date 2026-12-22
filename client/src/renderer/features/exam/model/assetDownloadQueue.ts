type Job = { start: () => void; cancel: () => void };

/** Giữ tối đa hai lượt IPC tải tệp; bỏ lượt chờ khi người dùng đã chuyển câu. */
export class AssetDownloadQueue {
  private active = 0;
  private closed = false;
  private readonly waiting: Job[] = [];
  private readonly running = new Set<Job>();

  run<T>(download: () => Promise<T>, signal?: AbortSignal): Promise<T> {
    return new Promise((resolve, reject) => {
      let settled = false;
      const finish = (success: boolean, value: unknown) => {
        if (settled) return;
        settled = true;
        signal?.removeEventListener('abort', job.cancel);
        if (success) resolve(value as T); else reject(value);
      };
      const job: Job = {
        cancel: () => {
          const index = this.waiting.indexOf(job);
          if (index !== -1) this.waiting.splice(index, 1);
          finish(false, new DOMException('Đã hủy tải tệp.', 'AbortError'));
        },
        start: () => {
          this.active++;
          this.running.add(job);
          void Promise.resolve().then(download).then(value => finish(true, value), error => finish(false, error))
            .finally(() => {
              this.active--;
              this.running.delete(job);
              this.pump();
            });
        },
      };
      if (this.closed || signal?.aborted) { job.cancel(); return; }
      signal?.addEventListener('abort', job.cancel, { once: true });
      this.waiting.push(job);
      this.pump();
    });
  }

  private pump() {
    while (!this.closed && this.active < 2 && this.waiting.length) this.waiting.shift()!.start();
  }

  dispose() {
    this.closed = true;
    for (const job of [...this.waiting, ...this.running]) job.cancel();
  }
}
