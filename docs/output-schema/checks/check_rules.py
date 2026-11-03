"""Проверка правил вывода 0.2.1.

Запуск из корня репозитория: python3 docs/output-schema/checks/check_rules.py
Нужен jsonschema (pip install jsonschema). Проверяет схему, примеры, векторы
экранирования, обрезку match, шаблон пути и таблицу message.
Код выхода 0 — всё прошло, 1 — есть провалы.
"""

import copy
import json
import re
import sys
from pathlib import Path

import jsonschema

CHECKS_DIR = Path(__file__).resolve().parent
SCHEMA_DIR = CHECKS_DIR.parent

# rules.py лежит рядом. Без кеша байткода: иначе рядом появляется __pycache__
sys.dont_write_bytecode = True
sys.path.insert(0, str(CHECKS_DIR))

from rules import (  # noqa: E402
    MESSAGES,
    escape,
    escape_truncated,
    evidence_key,
    file_error_key,
    symbol_set_match,
    unescape,
)


def load_json(path: Path):
    return json.loads(path.read_text(encoding="utf-8"))


SCHEMA = load_json(SCHEMA_DIR / "schema.json")
VALIDATOR = jsonschema.Draft202012Validator(SCHEMA)
PATH_PATTERN = re.compile(SCHEMA["$defs"]["relative_path"]["pattern"])


class Report:
    """Печатает итог каждой проверки и считает провалы."""

    def __init__(self) -> None:
        self.failed = 0

    def check(self, title: str, ok: bool) -> None:
        if not ok:
            self.failed += 1
        print(("ok    " if ok else "FAIL  ") + title)


def is_sorted(items, key) -> bool:
    keys = [key(item) for item in items]
    return keys == sorted(keys)


def check_examples(report: Report) -> None:
    """Примеры проходят схему и соблюдают порядок из правила 2."""
    for name in ("ok", "partial"):
        document = load_json(SCHEMA_DIR / "examples" / f"{name}.json")
        title = f"examples/{name}.json"

        report.check(f"{title} проходит схему", VALIDATOR.is_valid(document))
        report.check(f"{title}: components по id", is_sorted(document["components"], lambda c: c["id"]))
        report.check(
            f"{title}: evidence по порядку",
            all(is_sorted(c["evidence"], evidence_key) for c in document["components"]),
        )
        report.check(f"{title}: file_errors по порядку", is_sorted(document["file_errors"], file_error_key))


def check_escaping(report: Report) -> None:
    """Правило 3: общие векторы, обратимость и отсутствие разрывов строк."""
    vectors = load_json(CHECKS_DIR / "escape_vectors.json")

    for vector in vectors:
        raw = bytes.fromhex(vector["input_hex"])
        expected = vector["expected"]
        report.check(
            f"экранирование: {vector['name']}",
            escape(raw) == expected and unescape(expected) == raw,
        )

    # Экранированная строка не должна рваться ни на одном разделителе строк:
    # splitlines в Python знает их все, включая U+0085, U+2028 и U+2029
    report.check(
        "после экранирования ни одна строка не рвётся на части",
        all(len(vector["expected"].splitlines()) <= 1 for vector in vectors),
    )


def check_truncation(report: Report) -> None:
    """Правило 5: длина, целые единицы, флаг обрезки."""
    cases = [
        (b"a" * 512, 512, False),
        (b"a" * 513, 512, True),
        (b"a" * 511 + b"\xff", 511, True),
        (b"a" * 508 + b"\xff", 512, False),
        ("ж".encode() * 600, 512, True),
        (b"a" * 505 + "\u2028".encode(), 505, True),
    ]

    for raw, expected_length, expected_cut in cases:
        text, cut = escape_truncated(raw)
        report.check(
            f"обрезка: {len(raw)} байт → {expected_length} символов, обрезано={expected_cut}",
            (len(text), cut) == (expected_length, expected_cut),
        )


def check_symbol_set(report: Report) -> None:
    """Правило 5: match для symbol_set."""
    names = [b"png_set_IHDR", b"png_read_info", b"png_create_read_struct", b"png_read_info"]
    report.check(
        "symbol_set: уникальные, по возрастанию, через \\n",
        symbol_set_match(names) == ("png_create_read_struct\npng_read_info\npng_set_IHDR", False),
    )
    report.check(
        "symbol_set: только целые имена",
        symbol_set_match([b"a" * 300, b"b" * 300]) == ("a" * 300, True),
    )


def check_path_pattern(report: Report) -> None:
    """Правило 4: шаблон пути из схемы."""
    good = [
        "usr/lib/libssl.so", "a", ".profile", "etc/.config/x", "a..b", "...",
        "bin/\\xff\\xfe-bad", escape("a\u2028b".encode()),
    ]
    bad = [".", "./x", "a/./b", "a/.", "..", "a/../b", "/etc/passwd", "a//b", "a/"]

    report.check("шаблон пути пропускает нормальные", all(PATH_PATTERN.match(p) for p in good))
    report.check("шаблон пути отклоняет . .. // / в начале и в конце", not any(PATH_PATTERN.match(p) for p in bad))


def check_messages(report: Report) -> None:
    """Правило 6: message определяется code, схема это требует."""
    base = load_json(SCHEMA_DIR / "examples" / "partial.json")

    for code, message in MESSAGES.items():
        document = copy.deepcopy(base)
        document["file_errors"] = [{"code": code, "message": message, "path": "bin/x"}]
        document["stats"]["files_with_errors"] = 1
        report.check(f"message для {code} принимается", VALIDATOR.is_valid(document))

        document["file_errors"][0]["message"] = "Input/output error"
        report.check(f"чужой текст для {code} отклоняется", not VALIDATOR.is_valid(document))


def check_single_spelling(report: Report) -> None:
    """Правило 5: у необязательных полей ровно один способ записи."""
    base = load_json(SCHEMA_DIR / "examples" / "partial.json")

    document = copy.deepcopy(base)
    document["components"][0]["evidence"][0]["match_truncated"] = False
    report.check("match_truncated: false отклоняется (только true или нет поля)", not VALIDATOR.is_valid(document))

    document = copy.deepcopy(base)
    document["components"][0]["linkage"] = "unknown"
    report.check('linkage: "unknown" отклоняется (нет поля = неизвестно)', not VALIDATOR.is_valid(document))

    document = copy.deepcopy(base)
    document["components"][0]["evidence"][0]["match"] = ""
    report.check("пустой match отклоняется", not VALIDATOR.is_valid(document))


def main() -> int:
    report = Report()

    check_examples(report)
    check_escaping(report)
    check_truncation(report)
    check_symbol_set(report)
    check_path_pattern(report)
    check_messages(report)
    check_single_spelling(report)

    print("\nвсё прошло" if not report.failed else f"\nпровалов: {report.failed}")
    return 1 if report.failed else 0


if __name__ == "__main__":
    sys.exit(main())
