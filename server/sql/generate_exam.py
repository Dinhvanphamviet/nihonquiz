"""Assemble a draft NihonQuiz exam from complete groups and its configured quotas."""

import argparse
from collections import defaultdict
from contextlib import closing
from itertools import groupby, islice
from pathlib import Path
import random
import sqlite3


def fill_singletons(pool_by_level, section_pools, remaining, mask, section_count):
    if any(need > len(pool) for need, pool in zip(remaining, pool_by_level)):
        return None
    missing_sections = [section for section in range(1, section_count + 1)
                        if not mask & (1 << (section - 1))]
    remaining = list(remaining)
    chosen = []

    def reserve_section(index):
        if index == len(missing_sections):
            return True
        section = missing_sections[index]
        for level, need in enumerate(remaining):
            pool = section_pools.get((section, level))
            if need and pool:
                remaining[level] -= 1
                chosen.append(pool[0])
                if reserve_section(index + 1):
                    return True
                chosen.pop()
                remaining[level] += 1
        return False

    if not reserve_section(0):
        return None
    used = {group_id for _, group_id, _ in chosen}
    for need, pool in zip(remaining, pool_by_level):
        chosen.extend(islice((group for group in pool if group[1] not in used), need))
    return chosen


def select_groups(candidates, quotas, section_count):
    """Find an exact fit without enumerating combinations of independent questions."""
    candidates = list(candidates)
    random.shuffle(candidates)
    quotas = tuple(quotas)
    section_pools = defaultdict(list)
    pool_by_level = [[] for _ in quotas]
    whole_groups = defaultdict(list)
    for section, group_id, type_position, *counts in candidates:
        entry = (section, group_id, type_position)
        if sum(counts) == 1:
            level = counts.index(1)
            section_pools[section, level].append(entry)
            pool_by_level[level].append(entry)
        elif all(count <= quota for count, quota in zip(counts, quotas)):
            whole_groups[section, tuple(counts)].append(entry)

    buckets = []
    for (section, counts), pool in whole_groups.items():
        limit = min(quota // count for quota, count in zip(quotas, counts) if count)
        buckets.append((section, counts, pool[:limit]))

    # Upper bounds prune states that the remaining buckets and singletons cannot fill.
    capacity = [tuple(map(len, pool_by_level))]
    section_mask = [sum(1 << (section - 1) for section in {section for section, _ in section_pools})]
    for section, counts, pool in reversed(buckets):
        capacity.append(tuple(cap + len(pool) * count for cap, count in zip(capacity[-1], counts)))
        section_mask.append(section_mask[-1] | (1 << (section - 1)))
    capacity.reverse()
    section_mask.reverse()
    all_sections = (1 << section_count) - 1
    seen = set()
    stack = [(0, quotas, 0, None)]
    while stack:
        index, remaining, mask, picks = stack.pop()
        key = (index, remaining, mask)
        if key in seen or (mask | section_mask[index]) != all_sections:
            continue
        if any(need > cap for need, cap in zip(remaining, capacity[index])):
            continue
        seen.add(key)
        if index == len(buckets):
            chosen = fill_singletons(pool_by_level, section_pools, remaining, mask, section_count)
            if chosen is not None:
                while picks is not None:
                    picks, bucket, take = picks
                    chosen.extend(buckets[bucket][2][:take])
                return chosen
            continue

        section, counts, pool = buckets[index]
        minimum = max([0] + [
            (need - cap + count - 1) // count
            for need, cap, count in zip(remaining, capacity[index + 1], counts) if count
        ])
        maximum = min([len(pool)] + [need // count for need, count in zip(remaining, counts) if count])
        choices = list(range(minimum, maximum + 1))
        random.shuffle(choices)
        for take in choices:
            rest = tuple(need - take * count for need, count in zip(remaining, counts))
            if take:
                stack.append((index + 1, rest, mask | (1 << (section - 1)), (picks, index, take)))
            else:
                stack.append((index + 1, rest, mask, picks))
    raise ValueError("No combination of complete groups fits the section and difficulty quotas.")


def select_groups_by_type(candidates, quotas):
    """Fill explicit difficulty quotas first. Any-difficulty quotas use the remaining groups."""
    by_type = defaultdict(list)
    for section, group_id, type_position, question_type, difficulty in candidates:
        by_type[question_type].append((section, group_id, type_position, difficulty))
    for pool in by_type.values():
        random.shuffle(pool)

    if not quotas:
        raise ValueError("The exam has no per-type quotas.")
    chosen = []
    used = set()
    for question_type, difficulty, quantity in quotas:
        matches = [
            (section, group_id, type_position)
            for section, group_id, type_position, level in by_type[question_type]
            if group_id not in used and (difficulty is None or difficulty == level)
        ][:quantity]
        if len(matches) < quantity:
            level = "any difficulty" if difficulty is None else f"difficulty {difficulty}"
            raise ValueError(
                f"Insufficient groups for {question_type} ({level}): "
                f"need {quantity}, found {len(matches)}."
            )
        chosen.extend(matches)
        used.update(group_id for _, group_id, _ in matches)
    return chosen


def quota_shortage(question_type, difficulty, unit, required, available):
    level = "any difficulty" if difficulty is None else f"difficulty {difficulty}"
    return ValueError(
        f"Insufficient inventory for {question_type} ({level}, {unit}): "
        f"need {required}, available {available}."
    )


def replace_type_quotas(db, exam_id, quotas):
    """Replace a waiting room's entire plan, with detailed validation and no partial writes."""
    quotas = list(quotas)
    if not quotas:
        raise ValueError("The exam must have at least one per-type quota.")
    keys = set()
    for question_type, difficulty, quantity in quotas:
        key = question_type, difficulty
        if key in keys:
            raise ValueError(f"Duplicate quota for {question_type} at difficulty {difficulty}.")
        if difficulty is not None and (type(difficulty) is not int or not 1 <= difficulty <= 5):
            raise ValueError("Quota difficulty must be between 1 and 5, or any.")
        if type(quantity) is not int or quantity <= 0:
            raise ValueError("Quota quantity must be a positive integer.")
        keys.add(key)

    db.execute("PRAGMA foreign_keys = ON")
    with db:
        db.execute("BEGIN IMMEDIATE")
        level, = db.execute(
            """SELECT jlpt_level FROM exams WHERE id = ? AND started_at IS NULL
               AND selection_mode = 'by_type'""", (exam_id,),
        ).fetchone() or (None,)
        if level is None:
            raise ValueError("Expected a waiting exam configured by question type.")
        catalog = dict(db.execute(
            """SELECT t.code, t.selection_unit FROM jlpt_question_types AS t
               JOIN jlpt_level_question_types AS l ON l.question_type = t.code
               WHERE l.jlpt_level = ?""", (level,),
        ))
        inventory = {
            question_type: counts for question_type, *counts in db.execute(
                """SELECT question_type, available_count, level_1_count, level_2_count,
                          level_3_count, level_4_count, level_5_count
                   FROM exam_available_types WHERE exam_id = ?""", (exam_id,),
            )
        }
        reserved = defaultdict(int)
        for question_type, difficulty, quantity in sorted(quotas, key=lambda row: row[1] is None):
            if question_type not in catalog:
                raise ValueError(f"Question type {question_type} is unavailable at {level}.")
            counts = inventory.get(question_type, (0, 0, 0, 0, 0, 0))
            if difficulty is None:
                available = counts[0] - reserved[question_type]
            else:
                available = counts[difficulty]
                reserved[question_type] += quantity
            if quantity > available:
                raise quota_shortage(question_type, difficulty, catalog[question_type], quantity, available)

        db.execute("DELETE FROM exam_type_quotas WHERE exam_id = ?", (exam_id,))
        db.executemany(
            "INSERT INTO exam_type_quotas VALUES (?, ?, ?, ?)",
            ((exam_id, *quota) for quota in quotas),
        )
    return len(quotas)


def prepare_exam(db, exam_id, start=False):
    db.execute("PRAGMA foreign_keys = ON")
    with db:
        db.execute("BEGIN IMMEDIATE")
        exam = db.execute(
            """SELECT exam_format, jlpt_level, duration_seconds, selection_mode,
                      easy_count, level_2_count, medium_count, level_4_count, hard_count
               FROM exams WHERE id = ? AND started_at IS NULL""",
            (exam_id,),
        ).fetchone()
        if exam is None:
            raise ValueError("Exam does not exist or has already started.")
        exam_format, level, duration, selection_mode, *difficulty_quotas = exam
        if exam_format == "jlpt":
            sections = db.execute(
                """SELECT position, section_code, duration_seconds FROM jlpt_test_sections
                   WHERE jlpt_level = ? ORDER BY position""",
                (level,),
            ).fetchall()
            if not sections or sum(section[2] for section in sections) != duration:
                raise ValueError("Exam duration does not match the selected JLPT level.")
        else:
            sections = [(1, "custom", duration)]

        if selection_mode == "by_type":
            shortage = db.execute(
                """SELECT question_type, difficulty, selection_unit, required_count, available_count
                   FROM exam_type_quota_shortages WHERE exam_id = ?
                   ORDER BY difficulty IS NULL, question_type, difficulty LIMIT 1""", (exam_id,),
            ).fetchone()
            if shortage is not None:
                raise quota_shortage(*shortage)

        db.execute("DELETE FROM exam_groups WHERE exam_id = ?", (exam_id,))
        db.execute("DELETE FROM exam_sections WHERE exam_id = ?", (exam_id,))
        db.executemany(
            "INSERT INTO exam_sections VALUES (?, ?, ?, ?)",
            ((exam_id, *section) for section in sections),
        )
        if selection_mode == "by_type":
            # The explicit difficulty buckets must be picked before the NULL bucket for each type.
            quotas = db.execute(
                """SELECT question_type, difficulty, quantity FROM exam_type_quotas
                   WHERE exam_id = ? ORDER BY question_type, difficulty IS NULL, difficulty""",
                (exam_id,),
            ).fetchall()
            candidates = db.execute(
                """SELECT section_position, group_id, type_position, question_type, selection_difficulty
                   FROM exam_group_candidates WHERE exam_id = ?""",
                (exam_id,),
            )
            chosen = select_groups_by_type(candidates, quotas)
        else:
            candidates = db.execute(
                """SELECT section_position, group_id, type_position,
                          easy_count, level_2_count, medium_count, level_4_count, hard_count
                   FROM exam_group_candidates WHERE exam_id = ?""",
                (exam_id,),
            )
            chosen = list(select_groups(candidates, difficulty_quotas, len(sections)))
        random.shuffle(chosen)
        ordered_types = exam_format == "jlpt" or selection_mode == "by_type"
        chosen.sort(key=lambda item: (item[0], item[2] if ordered_types else 0))
        for section, groups in groupby(chosen, key=lambda item: item[0]):
            db.executemany(
                """INSERT INTO exam_groups(exam_id, section_position, position, group_id, payload_json)
                   SELECT ?, ?, ?, group_id, payload_json FROM bank_group_payloads WHERE group_id = ?""",
                ((exam_id, section, position, group_id)
                 for position, (_, group_id, _) in enumerate(groups, 1)),
            )
        if start:
            db.execute("UPDATE exams SET started_at = unixepoch() WHERE id = ?", (exam_id,))
    return len(chosen)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", type=Path)
    parser.add_argument("exam_id", type=int)
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--start", action="store_true", help="start immediately in the same transaction")
    action.add_argument(
        "--quota", action="append", nargs=3, metavar=("TYPE", "DIFFICULTY", "QUANTITY"),
        help="replace the room's quotas; repeat for each row and use 'any' for any difficulty",
    )
    args = parser.parse_args()
    try:
        uri = args.database.resolve().as_uri() + "?mode=rw"
        with closing(sqlite3.connect(uri, uri=True)) as db:
            if args.quota:
                quotas = [(kind, None if level == "any" else int(level), int(quantity))
                          for kind, level, quantity in args.quota]
                count = replace_type_quotas(db, args.exam_id, quotas)
                print(f"Exam {args.exam_id}: saved {count} quotas.")
            else:
                count = prepare_exam(db, args.exam_id, args.start)
                print(f"Exam {args.exam_id}: {count} complete groups.")
    except (sqlite3.Error, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
