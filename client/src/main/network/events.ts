import type { EventMessage, EventName, EventPayloads } from '../../shared/protocol'
import type { Unsubscribe } from '../../shared/ipc'

export type EventListener<E extends EventName> = (payload: EventPayloads[E]) => void | Promise<void>

export class ProtocolEvents {
  private readonly listeners = new Map<EventName, Set<(message: EventMessage) => void | Promise<void>>>()

  subscribeEvent<E extends EventName>(name: E, listener: EventListener<E>): Unsubscribe {
    const wrapped = (message: EventMessage): void | Promise<void> => listener(message.payload as EventPayloads[E])
    let group = this.listeners.get(name)
    if (!group) { group = new Set(); this.listeners.set(name, group) }
    group.add(wrapped)
    return () => {
      group.delete(wrapped)
      if (group.size === 0 && this.listeners.get(name) === group) this.listeners.delete(name)
    }
  }

  handleEvent(message: EventMessage): void {
    for (const listener of [...(this.listeners.get(message.event) ?? [])]) {
      try { void Promise.resolve(listener(message)).catch(() => {}) } catch {}
    }
  }

  clear(): void { this.listeners.clear() }
}
