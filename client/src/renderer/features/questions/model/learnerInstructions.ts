import type { ContentDocument } from '@shared/models';

// Nhãn định danh của bộ seed không phải hướng dẫn làm bài. Giữ nguyên dữ liệu gốc.
const seedLabel = /^NihonQuiz mock v\d+\s*·\s*[^·]+\s*·\s*N[1-5]\s*·\s*[^·]+\s*·\s*Mức [1-5]\s*·\s*Mẫu \d+$/u;

export function learnerInstructions(document: ContentDocument): ContentDocument {
  return { ...document, blocks: document.blocks.filter(block =>
    block.type !== 'text' || !seedLabel.test(block.text.trim())) };
}
