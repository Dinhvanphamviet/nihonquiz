import type { BankGroupInput, BankType } from '@shared/models'

export type AuthoringMode = 'single' | 'group'
/** Bố cục soạn câu mặc định được chọn riêng với đơn vị bốc đề trong danh mục. */
export function authoringMode(group: BankGroupInput, type?: BankType, previous: AuthoringMode = 'single'): AuthoringMode {
  if (group.questions.length !== 1) return 'group'
  if (!type) return previous
  return ['text_grammar', 'reading_medium', 'reading_long', 'reading_information', 'listening_integrated'].includes(type.code) ? 'group' : 'single'
}

/** Nhóm một câu có ngữ liệu chung vẫn dùng cấu trúc dữ liệu của nhóm. */
export function prepareIndividualSave(group: BankGroupInput, type?: BankType): BankGroupInput {
  return group.questions.length === 1 && (type?.category === 'reading' || type?.category === 'listening') && group.difficulty === null
    ? { ...group, difficulty: group.questions[0].difficulty }
    : group
}
