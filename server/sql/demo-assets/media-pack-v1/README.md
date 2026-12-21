# Japanese mock media pack v1

11 pairs of original synthetic PNG/WAV fixtures for NihonQuiz testing. Images are programmatically drawn charts, clocks and signs with Japanese text. WAV files are generated locally with the installed Microsoft Haruka Desktop Japanese speech voice, 16 kHz, 16-bit mono; they contain distinct short Japanese listening prompts. These are synthetic fixtures, not official JLPT questions.

manifest.json records each image label and each audio transcript. Seed through server/sql/seed_mock_media.py; do not edit immutable asset metadata or replace files already referenced by exams. No real personal information or downloaded media is included.
