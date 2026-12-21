import type { BankGroupInput, BankType } from '@shared/models'

export type AuthoringMode = 'single' | 'group'
/** Default authoring layout, separate from the catalog's exam selection unit. */
export function authoringMode(group: BankGroupInput, type?: BankType, previous: AuthoringMode = 'single'): AuthoringMode {
  if (group.questions.length !== 1) return 'group'
  if (!type) return previous
  return ['text_grammar', 'reading_medium', 'reading_long', 'reading_information', 'listening_integrated'].includes(type.code) ? 'group' : 'single'
}

/** A singleton with shared reading material still uses the existing aggregate contract. */
export function prepareIndividualSave(group: BankGroupInput, type?: BankType): BankGroupInput {
  return group.questions.length === 1 && (type?.category === 'reading' || type?.category === 'listening') && group.difficulty === null
    ? { ...group, difficulty: group.questions[0].difficulty }
    : group
}
