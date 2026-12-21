import type { DesktopAPI } from '@shared/desktop'
import type { AvailableQuestionType, Topic } from '@shared/models'
import type { RequestPayloads } from '@shared/protocol'
import { allPages } from './catalog'
import { LiveQuery } from './liveQuery'
import { unwrap } from './store'

export type TypeFilter = Pick<RequestPayloads['LIST_QUESTION_TYPES'], 'jlpt_level' | 'topic_id'>
export function typeFilterKey(filter: TypeFilter): string { return `${filter.jlpt_level}:${filter.topic_id ?? 'all'}` }

export class ExamCatalog {
  readonly topics: LiveQuery<null, Topic[]>
  readonly types: LiveQuery<TypeFilter, { key: string; items: AvailableQuestionType[] }>
  private topicEpoch = 0
  private typeEpoch = 0
  private typeKey: string | null = null
  constructor(api: DesktopAPI) {
    this.topics = new LiveQuery(null, () => {
      const epoch = this.topicEpoch
      return allPages(offset => unwrap(api.listTopics({ offset, limit: 100 })), () => epoch === this.topicEpoch)
    })
    this.types = new LiveQuery<TypeFilter, { key: string; items: AvailableQuestionType[] }>({ jlpt_level: 'N5', topic_id: null }, async filter => {
      const epoch = this.typeEpoch
      const items = await allPages(offset => unwrap(api.listQuestionTypes({ ...filter, offset, limit: 100 })), () => epoch === this.typeEpoch)
      return { key: typeFilterKey(filter), items }
    })
  }
  start(): () => void {
    ++this.topicEpoch
    this.topics.activate(true)
    return () => { ++this.topicEpoch; this.topics.activate(false); this.setTypeFilter(null) }
  }
  currentTypeKey(): string | null { return this.typeKey }
  setTypeFilter(filter: TypeFilter | null): void {
    const key = filter ? typeFilterKey(filter) : null
    if (key === this.typeKey) return
    ++this.typeEpoch
    this.typeKey = key
    this.types.activate(false)
    if (filter) { this.types.setInput(filter); this.types.activate(true) }
  }
  retry(): void { this.topics.retry(); if (this.typeKey) this.types.retry() }
}
