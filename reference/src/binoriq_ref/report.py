"""Слой вывода: документ по схеме 0.2.1 и его запись — правила 1, 2, 3, 5, 6,
8, 9 и 10 в docs/output-schema/rules.md.

Функции правил те же, что в docs/output-schema/checks/rules.py: там правила
записаны кодом, здесь их использует ядро. tests/test_report.py сверяет одни
с другими на общих векторах и на случайных байтах.

Порядок массивов наводится здесь, в самом конце, по готовым строкам. Внутренний
порядок обхода (по сырым байтам) с ним не совпадает: сырой 0xFF идёт после "a",
а готовый "\\xff" — раньше, потому что "\\" (0x5C) меньше "a" (0x61).
"""

import json
from collections.abc import Iterable, Iterator

from binoriq_ref import __version__
from binoriq_ref import symbols as l3
from binoriq_ref.opkg import Package
from binoriq_ref.scan import ScanResult
from binoriq_ref.signatures import Hit
from binoriq_ref.walk import WalkError

SCHEMA_VERSION = "0.2.1"
SCANNER_NAME = "binoriq"

# Правило 5: предельная длина match в символах (кодовых точках) готовой строки
MATCH_LIMIT = 512

# Правило 6: message определяется только code
MESSAGES = {
    "read_failed": "cannot read file",
    "permission_denied": "permission denied",
    "parse_failed": "cannot parse file",
    "unsupported_format": "unsupported file format",
    "too_large": "file is too large",
    "timeout": "processing timed out",
}

# Правило 3. Декодер с обработчиком "surrogateescape" превращает каждый байт,
# который не сложился в UTF-8, в символ U+DC80..U+DCFF. Исходный байт —
# это код символа минус 0xDC00
_ESCAPED_BYTE_FIRST = 0xDC80
_ESCAPED_BYTE_LAST = 0xDCFF
_ESCAPED_BYTE_BASE = 0xDC00

# Правило 3. Разделители строк Unicode: NEL, LINE SEPARATOR, PARAGRAPH SEPARATOR.
# Экранируются, как управляющие символы: всеми байтами своей записи в UTF-8
_LINE_SEPARATORS = frozenset({"\u0085", "\u2028", "\u2029"})


def _hex(data: bytes) -> str:
    """Каждый байт записывается как \\xNN строчными."""
    return "".join(f"\\x{byte:02x}" for byte in data)


def _is_control(char: str) -> bool:
    """Управляющие символы C0 (0x00–0x1F) и DEL (0x7F)."""
    code = ord(char)
    return code <= 0x1F or code == 0x7F


def units(raw: bytes) -> Iterator[str]:
    """Правило 3: байты из прошивки по единицам вывода.

    Единица — символ как есть или целая экранированная запись: \\xNN для
    одного байта, \\xNN\\xNN\\xNN для разделителя строк. По единицам режется
    match (правило 5), поэтому запись \\xNN никогда не разрывается.
    """
    for char in raw.decode("utf-8", "surrogateescape"):
        code = ord(char)

        if _ESCAPED_BYTE_FIRST <= code <= _ESCAPED_BYTE_LAST:
            yield _hex(bytes([code - _ESCAPED_BYTE_BASE]))
        elif char == "\\" or _is_control(char) or char in _LINE_SEPARATORS:
            yield _hex(char.encode("utf-8"))
        else:
            yield char


def escape(raw: bytes) -> str:
    """Правило 3: строка из прошивки (path, input.path, match) в том виде, в каком она в выводе."""
    return "".join(units(raw))


def escape_truncated(raw: bytes, limit: int = MATCH_LIMIT) -> tuple[str, bool]:
    """Правило 5: экранирует и режет по целым единицам, не длиннее limit символов.

    Возвращает строку и признак того, что она обрезана.
    """
    kept: list[str] = []
    length = 0

    for unit in units(raw):
        if length + len(unit) > limit:
            return "".join(kept), True
        kept.append(unit)
        length += len(unit)

    return "".join(kept), False


def symbol_set_match(names: Iterable[bytes], limit: int = MATCH_LIMIT) -> tuple[str, bool]:
    """Правило 5: match для symbol_set.

    Имена без повторов, каждое экранировано, по возрастанию, через перевод
    строки. Обрезка только по целым именам: обрезанное png_read_info стало бы
    png_read, а это другая настоящая функция. Если не влезает даже первое
    имя, оно режется по единицам, как обычный match. Пустые имена пропускаются:
    в выводе пустое имя не отличить от лишнего разделителя.
    """
    # escape обратима, поэтому по готовой строке однозначно находятся исходные байты
    escaped = {escape(name): name for name in names if name}
    result = ""

    for index, text in enumerate(sorted(escaped)):
        piece = text if index == 0 else "\n" + text

        if len(result) + len(piece) <= limit:
            result += piece
            continue

        if index == 0:
            return escape_truncated(escaped[text], limit)[0], True

        return result, True

    return result, False


def evidence_key(evidence: dict) -> tuple:
    """Правило 2: ключ порядка доказательств, по готовым значениям.

    offset: null раньше любого числа. Нет signature_id — раньше любого.
    Нет match_truncated — то же, что false, раньше true.
    """
    offset = evidence["offset"]

    return (
        evidence["layer"],
        evidence["path"],
        (offset is not None, offset or 0),
        evidence["kind"],
        evidence["match"],
        evidence.get("signature_id", ""),
        evidence.get("match_truncated", False),
    )


def file_error_key(error: dict) -> tuple:
    """Правило 2: ключ порядка file_errors."""
    return (error["path"], error["code"], error["message"])


def file_errors(errors: Iterable[WalkError]) -> list[dict]:
    """file_errors по правилам 2, 3 и 6: путь экранирован, message по code,
    порядок по готовым значениям, одинаковых записей нет."""
    # message определяется code, поэтому одинаковые записи — это одинаковые (path, code)
    unique = {(escape(e.path), e.code) for e in errors}
    result = [{"path": path, "code": code, "message": MESSAGES[code]} for path, code in unique]
    return sorted(result, key=file_error_key)


def error_details(errors: Iterable[WalkError]) -> list[str]:
    """Правило 6: подробности для stderr, по строке на каждую запись file_errors.

    Те же записи и тот же порядок, что в file_errors: «путь: code: текст ОС».
    Путь и текст экранированы по правилу 3, поэтому строка всегда одна (имя
    с переводом строки не подделает чужую строку лога) и всегда в UTF-8.
    stderr не сравнивается с C++, формат — для людей.
    """
    details: dict[tuple[str, str], set[str]] = {}
    for e in errors:
        texts = details.setdefault((escape(e.path), e.code), set())
        if e.detail:
            texts.add(escape(e.detail.encode("utf-8", "surrogateescape")))

    # message определяется code, поэтому порядок по (path, code) — это порядок file_errors
    lines = []
    for path, code in sorted(details):
        texts = details[path, code]
        lines.append(f"{path}: {code}: {'; '.join(sorted(texts))}" if texts else f"{path}: {code}")
    return lines


def opkg_evidence(path: bytes, package: Package) -> dict:
    """Правило 8.6: доказательство L1 — запись базы от её начала, по правилам 3 и 5."""
    match, truncated = escape_truncated(package.record)
    evidence = {
        "layer": "L1",
        "kind": "opkg_record",
        "path": escape(path),
        "offset": package.offset,
        "match": match,
    }
    if truncated:
        evidence["match_truncated"] = True
    return evidence


def signature_evidence(path: bytes, hit: Hit) -> dict:
    """Правило 9.6: доказательство L2 — совпадение целиком, по правилам 3 и 5."""
    match, truncated = escape_truncated(hit.match)
    evidence = {
        "layer": "L2",
        "kind": "version_string",
        "path": escape(path),
        "offset": hit.offset,
        "match": match,
        "signature_id": hit.signature.id,
    }
    if truncated:
        evidence["match_truncated"] = True
    return evidence


def soname_evidence(path: bytes, hit: l3.Hit) -> dict:
    """Правило 10.5: доказательство SONAME — строка SONAME с её места в файле."""
    match, truncated = escape_truncated(hit.match)
    evidence = {
        "layer": "L3",
        "kind": "soname",
        "path": escape(path),
        "offset": hit.offset,
        "match": match,
        "signature_id": hit.signature_id,
    }
    if truncated:
        evidence["match_truncated"] = True
    return evidence


def symbol_set_evidence(path: bytes, hit: l3.Hit) -> dict:
    """Правило 10.5: доказательство набора имён — найденные имена, offset null (правило 5)."""
    match, truncated = symbol_set_match(hit.symbols)
    evidence = {
        "layer": "L3",
        "kind": "symbol_set",
        "path": escape(path),
        "offset": None,
        "match": match,
        "signature_id": hit.signature_id,
    }
    if truncated:
        evidence["match_truncated"] = True
    return evidence


def l3_evidence(path: bytes, hit: l3.Hit) -> dict:
    """Правило 10.5: доказательство L3 — SONAME или набор найденных имён."""
    return soname_evidence(path, hit) if hit.kind == "soname" else symbol_set_evidence(path, hit)


# Правило 9.6: уверенность компонента — наибольшая из уверенностей его находок
_CONFIDENCE_RANK = {"low": 0, "medium": 1, "high": 2}

# (имя, точная версия или None, диапазон или None) — из него id по схеме
_Target = tuple[str, str | None, tuple[str, str] | None]


def component_id(target: _Target) -> str:
    """id по схеме: «имя@версия», «имя@мин..макс» или «имя@?», если версия неизвестна."""
    name, version, version_range = target
    if version is not None:
        return f"{name}@{version}"
    if version_range is not None:
        return f"{name}@{version_range[0]}..{version_range[1]}"
    return f"{name}@?"


def l3_targets(
    path: bytes, name: str, group: list[l3.Hit], hits: list[tuple[bytes, Hit]]
) -> list[_Target]:
    """Правило 10.6: к какому компоненту идут находки L3 одного файла и одной библиотеки.

    Если L2 нашёл в том же файле версию той же библиотеки — к компонентам L2:
    L3 их подтверждает. Иначе — к диапазону из SONAME, а если его нет, к «имя@?».
    """
    versions = sorted(
        {hit.version for p, hit in hits if p == path and hit.signature.component == name}
    )
    if versions:
        return [(name, version, None) for version in versions]
    ranges = sorted({hit.version_range for hit in group if hit.version_range is not None})
    if ranges:
        return [(name, None, version_range) for version_range in ranges]
    return [(name, None, None)]


def components(
    packages: Iterable[tuple[bytes, Package]],
    hits: Iterable[tuple[bytes, Hit]] = (),
    l3_hits: Iterable[tuple[bytes, l3.Hit]] = (),
) -> list[dict]:
    """Компоненты по правилам 2, 8, 9 и 10: один id — один компонент со всеми доказательствами.

    Слой компонента — слой первого доказательства (L1 раньше L2, L2 раньше L3),
    уверенность — наибольшая: у L1 всегда high, у L2 — из сигнатуры, у L3 —
    из сигнатуры SONAME или из порога набора имён.
    """
    hits = list(hits)
    found: list[tuple[_Target, str, dict]] = [
        ((package.name, package.version, None), "high", opkg_evidence(path, package))
        for path, package in packages
    ]
    found += [
        (
            (hit.signature.component, hit.version, None),
            hit.signature.confidence,
            signature_evidence(path, hit),
        )
        for path, hit in hits
    ]

    # Находки L3 по (путь, библиотека), группы по возрастанию: порядок не зависит от обхода
    groups: dict[tuple[bytes, str], list[l3.Hit]] = {}
    for path, hit in l3_hits:
        groups.setdefault((path, hit.name), []).append(hit)
    for (path, name), group in sorted(groups.items(), key=lambda item: item[0]):
        for target in l3_targets(path, name, group, hits):
            found += [(target, hit.confidence, l3_evidence(path, hit)) for hit in group]

    # id → (цель, уверенность, ключ порядка → доказательство); одинаковые доказательства склеиваются
    merged: dict[str, tuple[_Target, str, dict[tuple, dict]]] = {}
    for target, confidence, evidence in found:
        key = component_id(target)
        first, best, evidence_by_key = merged.get(key, (target, "low", {}))
        if _CONFIDENCE_RANK[confidence] > _CONFIDENCE_RANK[best]:
            best = confidence
        evidence_by_key[evidence_key(evidence)] = evidence
        merged[key] = (first, best, evidence_by_key)

    result = []
    for key, ((name, version, version_range), confidence, evidence_by_key) in sorted(
        merged.items()
    ):
        evidence = [evidence_by_key[k] for k in sorted(evidence_by_key)]
        result.append(
            {
                "id": key,
                "name": name,
                "version": version,
                "version_range": (
                    {"min": version_range[0], "max": version_range[1]} if version_range else None
                ),
                "layer": evidence[0]["layer"],
                "confidence": confidence,
                "evidence": evidence,
            }
        )
    return result


def build(root: bytes, result: ScanResult) -> dict:
    """Документ по схеме 0.2.1.

    input.path — корень как его передали, без нормализации, только экранирован.
    Компоненты находят L1 (база opkg), L2 (строки версий) и L3 (SONAME и имена), L4 впереди.
    """
    errors = file_errors(result.errors)

    return {
        "schema_version": SCHEMA_VERSION,
        "scanner": {"name": SCANNER_NAME, "version": __version__},
        "input": {"path": escape(root)},
        "status": "partial" if errors else "ok",
        "stats": {
            "files_seen": result.stats.files_seen,
            "elf_files": result.stats.elf_files,
            "files_with_errors": result.stats.files_with_errors,
        },
        "components": components(result.packages, result.hits, result.l3_hits),
        "file_errors": errors,
    }


def dump(document: dict) -> bytes:
    """Правило 1: канонический JSON.

    Одной строкой, ключи по алфавиту, не-ASCII как есть, перевод строки
    в конце. В C++ (nlohmann/json) то же даёт j.dump(-1, ' ', false) + "\\n".
    """
    text = json.dumps(document, sort_keys=True, separators=(",", ":"), ensure_ascii=False)
    return (text + "\n").encode("utf-8")
