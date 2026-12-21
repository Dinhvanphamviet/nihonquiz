// Catalog snapshot from NihonQuiz-FE-Prototype; preview inventory only.
import type { BankType, Topic, JlptLevel, SectionCode } from '@shared/models'
export const MOCK_TOPICS: Topic[] = [
  {
    "id": 1,
    "name": "Từ vựng"
  },
  {
    "id": 2,
    "name": "Ngữ pháp"
  },
  {
    "id": 3,
    "name": "Đọc hiểu"
  },
  {
    "id": 4,
    "name": "Nghe hiểu"
  }
]

export const MOCK_TYPE_CATALOG: BankType[] = [
  {
    "code": "kanji_reading",
    "category": "vocabulary",
    "position": 1,
    "option_count": 4,
    "selection_unit": "question",
    "levels": [
      "N1",
      "N2",
      "N3",
      "N4",
      "N5"
    ]
  },
  {
    "code": "orthography",
    "category": "vocabulary",
    "position": 2,
    "option_count": 4,
    "selection_unit": "question",
    "levels": [
      "N2",
      "N3",
      "N4",
      "N5"
    ]
  },
  {
    "code": "word_formation",
    "category": "vocabulary",
    "position": 3,
    "option_count": 4,
    "selection_unit": "question",
    "levels": [
      "N2"
    ]
  },
  {
    "code": "contextual_expression",
    "category": "vocabulary",
    "position": 4,
    "option_count": 4,
    "selection_unit": "question",
    "levels": [
      "N1",
      "N2",
      "N3",
      "N4",
      "N5"
    ]
  },
  {
    "code": "paraphrase",
    "category": "vocabulary",
    "position": 5,
    "option_count": 4,
    "selection_unit": "question",
    "levels": [
      "N1",
      "N2",
      "N3",
      "N4",
      "N5"
    ]
  },
  {
    "code": "usage",
    "category": "vocabulary",
    "position": 6,
    "option_count": 4,
    "selection_unit": "question",
    "levels": [
      "N1",
      "N2",
      "N3",
      "N4"
    ]
  },
  {
    "code": "grammar_form",
    "category": "grammar",
    "position": 7,
    "option_count": 4,
    "selection_unit": "question",
    "levels": [
      "N1",
      "N2",
      "N3",
      "N4",
      "N5"
    ]
  },
  {
    "code": "sentence_composition",
    "category": "grammar",
    "position": 8,
    "option_count": 4,
    "selection_unit": "question",
    "levels": [
      "N1",
      "N2",
      "N3",
      "N4",
      "N5"
    ]
  },
  {
    "code": "text_grammar",
    "category": "grammar",
    "position": 9,
    "option_count": 4,
    "selection_unit": "group",
    "levels": [
      "N1",
      "N2",
      "N3",
      "N4",
      "N5"
    ]
  },
  {
    "code": "reading_short",
    "category": "reading",
    "position": 10,
    "option_count": 4,
    "selection_unit": "group",
    "levels": [
      "N1",
      "N2",
      "N3",
      "N4",
      "N5"
    ]
  },
  {
    "code": "reading_medium",
    "category": "reading",
    "position": 11,
    "option_count": 4,
    "selection_unit": "group",
    "levels": [
      "N1",
      "N2",
      "N3",
      "N4",
      "N5"
    ]
  },
  {
    "code": "reading_long",
    "category": "reading",
    "position": 12,
    "option_count": 4,
    "selection_unit": "group",
    "levels": [
      "N1",
      "N3"
    ]
  },
  {
    "code": "reading_integrated",
    "category": "reading",
    "position": 13,
    "option_count": 4,
    "selection_unit": "group",
    "levels": [
      "N1",
      "N2"
    ]
  },
  {
    "code": "reading_thematic",
    "category": "reading",
    "position": 14,
    "option_count": 4,
    "selection_unit": "group",
    "levels": [
      "N1",
      "N2"
    ]
  },
  {
    "code": "reading_information",
    "category": "reading",
    "position": 15,
    "option_count": 4,
    "selection_unit": "group",
    "levels": [
      "N1",
      "N2",
      "N3",
      "N4",
      "N5"
    ]
  },
  {
    "code": "listening_task",
    "category": "listening",
    "position": 16,
    "option_count": 4,
    "selection_unit": "group",
    "levels": [
      "N1",
      "N2",
      "N3",
      "N4",
      "N5"
    ]
  },
  {
    "code": "listening_points",
    "category": "listening",
    "position": 17,
    "option_count": 4,
    "selection_unit": "group",
    "levels": [
      "N1",
      "N2",
      "N3",
      "N4",
      "N5"
    ]
  },
  {
    "code": "listening_outline",
    "category": "listening",
    "position": 18,
    "option_count": 4,
    "selection_unit": "group",
    "levels": [
      "N1",
      "N2",
      "N3"
    ]
  },
  {
    "code": "listening_utterance",
    "category": "listening",
    "position": 19,
    "option_count": 3,
    "selection_unit": "group",
    "levels": [
      "N3",
      "N4",
      "N5"
    ]
  },
  {
    "code": "listening_quick",
    "category": "listening",
    "position": 20,
    "option_count": 3,
    "selection_unit": "group",
    "levels": [
      "N1",
      "N2",
      "N3",
      "N4",
      "N5"
    ]
  },
  {
    "code": "listening_integrated",
    "category": "listening",
    "position": 21,
    "option_count": 4,
    "selection_unit": "group",
    "levels": [
      "N1",
      "N2"
    ]
  }
]

export const MOCK_JLPT_SECTIONS: {jlpt_level:JlptLevel;position:number;section_code:SectionCode;duration_seconds:number}[] = [
  {
    "jlpt_level": "N1",
    "position": 1,
    "section_code": "knowledge_reading",
    "duration_seconds": 6600
  },
  {
    "jlpt_level": "N1",
    "position": 2,
    "section_code": "listening",
    "duration_seconds": 3300
  },
  {
    "jlpt_level": "N2",
    "position": 1,
    "section_code": "knowledge_reading",
    "duration_seconds": 6300
  },
  {
    "jlpt_level": "N2",
    "position": 2,
    "section_code": "listening",
    "duration_seconds": 3000
  },
  {
    "jlpt_level": "N3",
    "position": 1,
    "section_code": "vocabulary",
    "duration_seconds": 1800
  },
  {
    "jlpt_level": "N3",
    "position": 2,
    "section_code": "grammar_reading",
    "duration_seconds": 4200
  },
  {
    "jlpt_level": "N3",
    "position": 3,
    "section_code": "listening",
    "duration_seconds": 2400
  },
  {
    "jlpt_level": "N4",
    "position": 1,
    "section_code": "vocabulary",
    "duration_seconds": 1500
  },
  {
    "jlpt_level": "N4",
    "position": 2,
    "section_code": "grammar_reading",
    "duration_seconds": 3300
  },
  {
    "jlpt_level": "N4",
    "position": 3,
    "section_code": "listening",
    "duration_seconds": 2100
  },
  {
    "jlpt_level": "N5",
    "position": 1,
    "section_code": "vocabulary",
    "duration_seconds": 1200
  },
  {
    "jlpt_level": "N5",
    "position": 2,
    "section_code": "grammar_reading",
    "duration_seconds": 2400
  },
  {
    "jlpt_level": "N5",
    "position": 3,
    "section_code": "listening",
    "duration_seconds": 1800
  }
]
