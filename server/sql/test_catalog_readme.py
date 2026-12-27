"""Keep the admin labels and supported JLPT types aligned with the documented catalog."""
from contextlib import closing
from pathlib import Path
import re
import sqlite3
import unittest

SQL_DIR = Path(__file__).resolve().parent


class DocumentedCatalogTest(unittest.TestCase):
    def test_readme_all_21_labels_categories_and_83_level_pairs_match(self):
        text = (SQL_DIR / 'README.md').read_text(encoding='utf-8')
        rows = re.findall(r'^\| ([^|]+) \| ([^|]+) \| `(\w+)` \| ([^|]+) \|$', text, re.M)
        self.assertEqual(len(rows), 21)
        categories = {'Từ vựng': 'vocabulary', 'Ngữ pháp': 'grammar', 'Đọc hiểu': 'reading', 'Nghe hiểu': 'listening'}
        expected = {}
        labels = {}
        for topic, label, code, levels in rows:
            category = categories[topic.split('(')[0].strip()]
            numbers = [int(number) for number in re.findall(r'N(\d)', levels)]
            if '–' in levels:
                numbers = range(min(numbers), max(numbers) + 1)
            expected[code] = (category, {f'N{number}' for number in numbers})
            labels[code] = label.strip()
        with closing(sqlite3.connect(':memory:')) as db:
            db.executescript((SQL_DIR / 'schema.sql').read_text(encoding='utf-8').replace("-- @bank.sql", (SQL_DIR / 'bank.sql').read_text(encoding='utf-8')))
            for code, category in db.execute('SELECT code,category FROM jlpt_question_types'):
                actual = {row[0] for row in db.execute('SELECT jlpt_level FROM jlpt_level_question_types WHERE question_type=?', (code,))}
                self.assertEqual((category, actual), expected[code], code)
            self.assertEqual(db.execute('SELECT count(*) FROM jlpt_level_question_types').fetchone()[0], 83)
        editor = (SQL_DIR.parents[1] / 'client/src/renderer/features/bank/model/editor.ts').read_text(encoding='utf-8')
        block = editor.split('export const typeLabels:', 1)[1].split('\n}', 1)[0]
        actual_labels = dict(re.findall(r"(\w+):\s*'([^']*)'", block))
        self.assertEqual(actual_labels, labels)


if __name__ == '__main__':
    unittest.main()
