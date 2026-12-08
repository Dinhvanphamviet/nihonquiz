export class ReconnectScheduler {
  private timer?: ReturnType<typeof setTimeout>
  private attempt = 0

  constructor(private readonly random: () => number = Math.random) {}

  scheduleReconnect(task: () => Promise<void>): void {
    if (this.timer !== undefined) return
    const delay = Math.min(1000 * 2 ** Math.min(this.attempt++, 4), 15000)
      + Math.floor(Math.max(0, Math.min(this.random(), 1)) * 500)
    this.timer = setTimeout(() => {
      this.timer = undefined
      void task().catch(() => {})
    }, delay)
  }

  cancelReconnect(reset = false): void {
    clearTimeout(this.timer)
    this.timer = undefined
    if (reset) this.attempt = 0
  }
}
