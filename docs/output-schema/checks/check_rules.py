"""Проверка правил вывода 0.2.1.

Запуск из корня репозитория: python3 docs/output-schema/checks/check_rules.py
Нужен jsonschema (pip install jsonschema). Проверяет схему, примеры, векторы
экранирования, обрезку match, шаблон пути, таблицу message, векторы L1,
сигнатуры L2 в signatures/l2.json и векторы L2, сигнатуры L3 в signatures/l3.json
и векторы L3.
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
SIGNATURES_DIR = SCHEMA_DIR.parent.parent / "signatures"

# rules.py лежит рядом. Без кеша байткода: иначе рядом появляется __pycache__
sys.dont_write_bytecode = True
sys.path.insert(0, str(CHECKS_DIR))

from rules import (  # noqa: E402
    MESSAGES,
    SIGNATURE_VERSION,
    PatternError,
    check_l3_file,
    check_pattern,
    check_anchor,
    check_l2_file,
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
    report.check(
        "symbol_set: пустые имена пропускаются",
        symbol_set_match([b"lib2.so", b"", b"lib1.so"]) == ("lib1.so\nlib2.so", False),
    )
    report.check(
        "symbol_set: только пустые имена дают пустую строку",
        symbol_set_match([b"", b""]) == ("", False),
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


def check_opkg_vectors(report: Report) -> None:
    """Правило 8: векторы разбора opkg сами согласны с правилами.

    Разбор здесь не повторяется: векторы проверяют реализации. Здесь проверяется,
    что ожидания в векторах — честное доказательство: match по правилам 3 и 5
    и ведёт ровно в исходные байты с offset, имя и версия по правилу 8.5.
    """
    vectors = load_json(CHECKS_DIR / "opkg_vectors.json")
    names = [vector["name"] for vector in vectors]
    report.check("opkg: имена векторов уникальны", len(names) == len(set(names)))

    name_re = re.compile(r"[a-z0-9+._-]+")
    version_re = re.compile(r"[A-Za-z0-9+._~-]+")
    for vector in vectors:
        raw = bytes.fromhex(vector["input_hex"])
        ok = True
        for package in vector["packages"]:
            fragment = unescape(package["match"])
            truncated = package.get("match_truncated", False)
            evidence = {
                "layer": "L1",
                "kind": "opkg_record",
                "path": "usr/lib/opkg/status",
                "offset": package["offset"],
                "match": package["match"],
            }
            if truncated:
                evidence["match_truncated"] = True
            document = load_json(SCHEMA_DIR / "examples" / "ok.json")
            document["components"][0]["evidence"] = [evidence]
            ok = ok and (
                raw[package["offset"] :].startswith(fragment)
                and (package["offset"] == 0 or raw[package["offset"] - 1 : package["offset"]] == b"\n")
                and escape_truncated(raw[package["offset"] : package["offset"] + len(fragment)])
                == (package["match"], False)
                and name_re.fullmatch(package["name"]) is not None
                and version_re.fullmatch(package["version"]) is not None
                and VALIDATOR.is_valid(document)
            )
        report.check(f"opkg: {vector['name']}", ok)


def check_signatures(report: Report) -> None:
    """Правило 9.1 и 9.2: файл signatures/l2.json, шаблоны и якоря."""
    path = SIGNATURES_DIR / "l2.json"
    ids: list[str] = []
    anchors: dict[str, bytes] = {}

    try:
        ids, anchors = check_l2_file(load_json(path))
        ok = True
    except (OSError, PatternError, KeyError, TypeError, ValueError) as exc:
        print(f"      l2.json: {exc}")
        ok = False

    report.check("signatures/l2.json: формат 2, шаблоны и якоря", ok)
    report.check("signatures/l2.json: id не повторяются", len(ids) == len(set(ids)))

    vectors = load_json(CHECKS_DIR / "l2_vectors.json")
    examples = [
        (hit, anchors[hit["signature_id"]])
        for vector in vectors
        for hit in vector["hits"]
        if hit["signature_id"] in anchors
    ]
    report.check(
        "L2: якорь входит в каждое совпадение примеров",
        all(anchor in unescape(hit["match"]) for hit, anchor in examples),
    )

    rule = {
        "id": "a",
        "component": "x",
        "confidence": "high",
        "anchor": "a ",
        "pattern": "a ([0-9]+)",
    }
    broken = [
        {"format_version": 1, "signatures": [rule]},
        {"format_version": 2, "signatures": []},
        {"signatures": [rule]},
        {"format_version": 2, "signatures": [{key: value for key, value in rule.items() if key != "anchor"}]},
        {"format_version": 2, "signatures": [{**rule, "anchor": ""}]},
        {"format_version": 2, "signatures": [{**rule, "anchor": "\\x80"}]},
        {"format_version": 2, "signatures": [{**rule, "anchor": "\\d"}]},
        {"format_version": 2, "signatures": [{**rule, "pattern": "a [0-9]+"}]},
        {"format_version": 2, "signatures": [{**rule, "component": "X"}]},
        {"format_version": 2, "signatures": [rule, rule]},
    ]
    for index, data in enumerate(broken):
        try:
            check_l2_file(data)
            ok = False
        except PatternError:
            ok = True
        report.check(f"плохой файл L2 №{index + 1} отклоняется", ok)

    rejected = ["a.b", "(a)(b)", "(?:(a))", "a(b)*", "(a)|b", "[^a](b)", "\\d(x)", "(a+?)",
                "x(?=a)(b)", "(a)\\1", "^(a)", "(a)$", "(a{2,})", "()", "(a||b)", "(ж)", "(a)\\xff",
                "(?:a)*(b)", "(a)(?:b)+"]
    for pattern in rejected:
        try:
            check_pattern(pattern)
            ok = False
        except PatternError:
            ok = True
        report.check(f"шаблон {pattern!r} отклоняется", ok)


def check_l2_vectors(report: Report) -> None:
    """Правило 9: векторы поиска L2 сами согласны с правилами.

    Как и у L1, поиск здесь не повторяется: векторы проверяют реализации.
    Здесь — что шаблоны из разрешённого подмножества, якорь входит в каждое
    совпадение, а каждая ожидаемая находка ведёт ровно в исходные байты
    с offset и даёт свою версию.
    """
    vectors = load_json(CHECKS_DIR / "l2_vectors.json")
    names = [vector["name"] for vector in vectors]
    report.check("L2: имена векторов уникальны", len(names) == len(set(names)))

    for vector in vectors:
        raw = bytes.fromhex(vector["input_hex"])
        ok = True
        patterns = {}
        anchors = {}
        for signature in vector["signatures"]:
            try:
                check_pattern(signature["pattern"])
                anchor = check_anchor(signature["anchor"])
            except (PatternError, KeyError):
                ok = False
                anchor = b""
            patterns[signature["id"]] = re.compile(signature["pattern"].encode("ascii"))
            anchors[signature["id"]] = anchor
        for hit in vector["hits"]:
            fragment = unescape(hit["match"])
            pattern = patterns.get(hit["signature_id"])
            found = pattern.match(raw, hit["offset"]) if pattern is not None else None
            truncated = hit.get("match_truncated", False)
            ok = ok and (
                found is not None
                and anchors[hit["signature_id"]] in found.group()
                and found.group(1).decode("ascii") == hit["version"]
                and SIGNATURE_VERSION.fullmatch(found.group(1)) is not None
                and found.group().startswith(fragment)
                and (found.group() == fragment) != truncated
                and escape_truncated(found.group()) == (hit["match"], truncated)
            )
        report.check(f"L2: {vector['name']}", ok)


def check_l3_signatures(report: Report) -> None:
    """Правило 10.1: файл signatures/l3.json, шаблоны и пороги; id уникальны
    во всех правилах L2 и L3."""
    l2_ids: list[str] = []

    try:
        l2_ids, _ = check_l2_file(load_json(SIGNATURES_DIR / "l2.json"))
    except (OSError, PatternError, KeyError, TypeError, ValueError):
        pass  # файл L2 проверяет check_signatures

    path = SIGNATURES_DIR / "l3.json"
    ids: list[str] = []

    try:
        ids = check_l3_file(load_json(path))
        ok = True
    except (OSError, PatternError, KeyError, TypeError, ValueError) as exc:
        print(f"      l3.json: {exc}")
        ok = False

    report.check("signatures/l3.json: формат 2, библиотеки, шаблоны и пороги", ok)

    all_ids = l2_ids + ids
    report.check("сигнатуры L2 и L3: id не повторяются", len(all_ids) == len(set(all_ids)))

    lib = {
        "component": "x",
        "sonames": [],
        "symbol_sets": [
            {"id": "a", "symbols": ["a"], "confidence_thresholds": {"low": 1}}
        ],
    }
    soname = {"id": "s", "pattern": "liba\\.so\\.([0-9]+)", "confidence": "low", "versions": {}}
    broken = [
        {"format_version": 1, "libraries": [lib]},
        {"format_version": 2, "libraries": []},
        {"libraries": [lib]},
        {"format_version": 2, "libraries": [{"component": "x", "sonames": [], "symbol_sets": []}]},
        {"format_version": 2, "libraries": [{"component": "X", "sonames": [soname], "symbol_sets": []}]},
        {"format_version": 2, "libraries": [{"component": "x", "sonames": [{**soname, "pattern": "liba\\.so"}], "symbol_sets": []}]},
        {"format_version": 2, "libraries": [{"component": "x", "sonames": [{**soname, "versions": {"1": {"min": "1..0", "max": "2"}}}], "symbol_sets": []}]},
        {"format_version": 2, "libraries": [{"component": "x", "sonames": [], "symbol_sets": [{"id": "a", "symbols": ["b", "a"], "confidence_thresholds": {"low": 1}}]}]},
        {"format_version": 2, "libraries": [{"component": "x", "sonames": [], "symbol_sets": [{"id": "a", "symbols": ["a"], "confidence_thresholds": {"low": 2}}]}]},
        {"format_version": 2, "libraries": [{"component": "x", "sonames": [], "symbol_sets": [{"id": "a", "symbols": ["a", "b"], "confidence_thresholds": {"medium": 1, "low": 1}}]}]},
        {"format_version": 2, "libraries": [{"component": "x", "sonames": [], "symbol_sets": [{"id": "a", "symbols": ["a.b"], "confidence_thresholds": {"low": 1}}]}]},
        {"format_version": 2, "libraries": [{"component": "x", "sonames": [], "symbol_sets": [{"id": "a", "symbols": ["a"], "min_match": {"low": 1}}]}]},
        {"format_version": 2, "libraries": [lib, {"component": "y", "sonames": [{**soname, "id": "a"}], "symbol_sets": []}]},
    ]
    for index, data in enumerate(broken):
        try:
            check_l3_file(data)
            ok = False
        except PatternError:
            ok = True
        report.check(f"плохой файл L3 №{index + 1} отклоняется", ok)


def check_l3_vectors(report: Report) -> None:
    """Правило 10: векторы L3 сами согласны с правилами.

    Сопоставление здесь не повторяется. Проверяется, что каждая находка
    SONAME совпадает шаблоном со всем SONAME и пишет его по правилам 3 и 5,
    а каждая находка набора имён — это имена из экспортов и из набора,
    с порогом, который даёт её уверенность.
    """
    vectors = load_json(CHECKS_DIR / "l3_vectors.json")
    names = [vector["name"] for vector in vectors]
    report.check("L3: имена векторов уникальны", len(names) == len(set(names)))

    for vector in vectors:
        exports = {unescape(name) for name in vector["exports"]}
        by_id = {s["id"]: s for s in vector["sonames"] + vector["symbol_sets"]}
        ok = True
        for hit in vector["hits"]:
            signature = by_id.get(hit["signature_id"])
            truncated = hit.get("match_truncated", False)
            if signature is None:
                ok = False
            elif hit["kind"] == "soname":
                raw = unescape(vector["soname"])
                found = re.compile(signature["pattern"].encode("ascii")).fullmatch(raw)
                bounds = signature["versions"].get(found.group(1).decode("ascii")) if found else None
                ok = ok and (
                    found is not None
                    and hit["offset"] == vector["soname_offset"]
                    and escape_truncated(raw) == (hit["match"], truncated)
                    and hit["version_range"] == bounds
                    and hit["confidence"] == signature["confidence"]
                )
            else:
                wanted = {s.encode("ascii") for s in signature["symbols"]} & exports
                levels = signature["confidence_thresholds"]
                ok = ok and (
                    hit["offset"] is None
                    and symbol_set_match(sorted(wanted)) == (hit["match"], truncated)
                    and len(wanted) >= levels[hit["confidence"]]
                    and hit["version_range"] is None
                )
        report.check(f"L3: {vector['name']}", ok)


def main() -> int:
    report = Report()

    check_examples(report)
    check_escaping(report)
    check_truncation(report)
    check_symbol_set(report)
    check_path_pattern(report)
    check_messages(report)
    check_single_spelling(report)
    check_opkg_vectors(report)
    check_signatures(report)
    check_l2_vectors(report)
    check_l3_signatures(report)
    check_l3_vectors(report)

    print("\nвсё прошло" if not report.failed else f"\nпровалов: {report.failed}")
    return 1 if report.failed else 0


if __name__ == "__main__":
    sys.exit(main())
