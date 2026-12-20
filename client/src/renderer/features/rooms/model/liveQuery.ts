export interface QueryState<T> { data: T | null; loading: boolean; error: string | null; stale: boolean }

export class LiveQuery<I, T> {
  private state: QueryState<T> = { data: null, loading: false, error: null, stale: true }
  private readonly listeners = new Set<() => void>()
  private active = false
  private pending = false
  private dirty = true
  private revision = 0
  private deadline: number | null = null
  private timer: ReturnType<typeof setTimeout> | undefined
  constructor(private input: I, private readonly fetch: (input: I) => Promise<T>,
    private readonly now = () => performance.now()) {}
  snapshot = (): QueryState<T> => this.state
  subscribe = (listener: () => void): (() => void) => { this.listeners.add(listener); return () => { this.listeners.delete(listener) } }
  private publish(patch: Partial<QueryState<T>>): void {
    this.state = { ...this.state, ...patch }; this.listeners.forEach(listener => listener())
  }
  activate(active: boolean): void {
    if (this.active === active) return
    this.active = active
    ++this.revision
    this.dirty = true
    this.deadline = null
    clearTimeout(this.timer)
    this.publish({ data: null, loading: false, error: null, stale: true })
    if (active) this.schedule()
  }
  setInput(input: I): void {
    this.input = input
    ++this.revision
    this.dirty = true
    this.deadline = null
    clearTimeout(this.timer)
    this.publish({ data: null, error: null, stale: true })
    this.schedule()
  }
  invalidate(delay = 300, input?: I): void {
    if (input !== undefined) this.input = input
    ++this.revision
    this.dirty = true
    if (this.deadline === null) this.deadline = this.now() + delay
    this.publish({ stale: true })
    this.schedule()
  }
  retry(): void { this.invalidate(0) }
  private schedule(): void {
    clearTimeout(this.timer)
    if (!this.active || this.pending || !this.dirty) return
    const remaining = (this.deadline ?? this.now()) - this.now()
    if (remaining > 0) { this.timer = setTimeout(() => this.schedule(), remaining); return }
    void this.load()
  }
  private async load(): Promise<void> {
    const revision = this.revision, input = this.input
    this.pending = true; this.dirty = false; this.deadline = null
    this.publish({ loading: true, error: null })
    try {
      const data = await this.fetch(input)
      if (this.active && revision === this.revision) this.publish({ data, stale: false })
    } catch (error) {
      if (this.active && revision === this.revision) this.publish({ error: error instanceof Error ? error.message : 'Không thể tải dữ liệu. Vui lòng thử lại.', stale: true })
    } finally {
      this.pending = false
      if (this.active) this.publish({ loading: false })
      this.schedule()
    }
  }
  dispose(): void { this.activate(false); clearTimeout(this.timer); this.listeners.clear() }
}
