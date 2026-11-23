"""Эталонные функции правил вывода 0.2.1 (rules.md). Только stdlib.

Это не ядро, а определение правил кодом: C++-ядро и эталон на Python
должны давать то же самое на checks/escape_vectors.json и на examples/.
"""

import json
import re
from collections.abc import Iterator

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
_ESCAPED_BYTE_LAST  = 0xDCFF
_ESCAPED_BYTE_BASE  = 0xDC00

# Правило 3. Разделители строк Unicode: NEL, LINE SEPARATOR, PARAGRAPH SEPARATOR.
# На них рвёт строку str.splitlines() в Python и многие просмотрщики логов,
# а "." в шаблонах ECMA-262 не совпадает с U+2028 и U+2029. Поэтому они
# экранируются, как управляющие символы: всеми байтами своей записи в UTF-8
_LINE_SEPARATORS = frozenset({"\u0085", "\u2028", "\u2029"})


def _hex(data: bytes) -> str:
    """Каждый байт записывается как \\xNN строчными."""
    return "".join(f"\\x{byte:02x}" for byte in data)


def _is_control(char: str) -> bool:
    """Управляющие символы C0 (0x00–0x1F) и DEL (0x7F)."""
    code = ord(char)
    return code <= 0x1F or code == 0x7F


def units(raw: bytes) -> Iterator[str]:
    """Правило 3: разбивает байты на единицы вывода.

    Единица — это символ как есть или целая экранированная запись:
    \\xNN для одного байта, \\xNN\\xNN\\xNN для разделителя строк.
    По единицам режется match (правило 5), поэтому экранированная
    запись никогда не разрывается.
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
    """Правило 3: строка из прошивки в том виде, в каком она попадает в вывод."""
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


def symbol_set_match(names: list[bytes], limit: int = MATCH_LIMIT) -> tuple[str, bool]:
    """Правило 5: match для symbol_set.

    Имена без повторов, каждое экранировано, по возрастанию, через перевод
    строки. Пустые имена пропускаются. Обрезка только по целым именам. Если
    не влезает даже первое имя, оно режется по единицам, как обычный match.
    """
    escaped_names = sorted({escape(name) for name in names if name})
    result = ""

    for index, escaped in enumerate(escaped_names):
        piece = escaped if index == 0 else "\n" + escaped

        if len(result) + len(piece) <= limit:
            result += piece
            continue

        if index == 0:
            first_raw = next(name for name in names if escape(name) == escaped)
            return escape_truncated(first_raw, limit)[0], True

        return result, True

    return result, False


def unescape(text: str) -> bytes:
    """Обратно в байты: \\xNN становится байтом, остальное — UTF-8.

    Однозначно, потому что обратный слэш в исходных данных всегда
    экранирован, и любая последовательность \\ в строке начинает \\xNN.
    """
    result = bytearray()
    position = 0

    while position < len(text):
        if text[position] == "\\":
            result.append(int(text[position + 2 : position + 4], 16))
            position += 4
        else:
            result += text[position].encode("utf-8")
            position += 1

    return bytes(result)


def evidence_key(evidence: dict) -> tuple:
    """Правило 2: ключ порядка доказательств.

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


def dump(document: dict) -> bytes:
    """Правило 1: канонический JSON.

    Одной строкой, ключи по алфавиту, не-ASCII как есть, перевод строки
    в конце. В C++ (nlohmann/json) то же даёт j.dump(-1, ' ', false) + "\\n".
    """
    text = json.dumps(document, sort_keys=True, separators=(",", ":"), ensure_ascii=False)
    return (text + "\n").encode("utf-8")


# Правило 9: шаблоны сигнатур L2. Подмножество регулярных выражений, которое
# одинаково понимают Python re, RE2 и PCRE2: только ASCII, только жадные квантификаторы,
# без точки, \d, \w, \s, якорей, просмотров вперёд и назад, обратных ссылок
# и флагов. Ровно одна захватывающая группа — версия — на верхнем уровне.
_PATTERN_SPECIALS = set("\\.[](){}?*+|^$")
_PATTERN_ESCAPABLE = set("\\.[](){}?*+|^$-/ ")
_SIGNATURE_NAME = re.compile(r"[a-z0-9+._-]+")
_SIGNATURE_ID = re.compile(r"[a-z0-9+._-]+")
CONFIDENCES = ("high", "medium", "low")


class PatternError(ValueError):
    pass


def check_pattern(pattern: str) -> None:
    """Правило 9.2: шаблон из разрешённого подмножества, иначе PatternError."""
    if not pattern or not all(" " <= c <= "~" for c in pattern):
        raise PatternError("шаблон пустой или не из печатаемых ASCII")

    position = 0
    captures = 0

    def peek() -> str:
        return pattern[position] if position < len(pattern) else ""

    def take() -> str:
        nonlocal position
        if position >= len(pattern):
            raise PatternError("шаблон оборван")
        position += 1
        return pattern[position - 1]

    def escape_seq(in_class: bool) -> None:
        take()  # обратный слэш
        c = take()
        if c == "x":
            digits = pattern[position : position + 2]
            if len(digits) != 2 or not all(d in "0123456789abcdef" for d in digits):
                raise PatternError("\\x — только две строчные шестнадцатеричные цифры")
            # RE2 по умолчанию читает \xff как символ U+00FF (C3 BF в UTF-8), а не байт FF
            if int(digits, 16) > 0x7F:
                raise PatternError("\\x — только ASCII, от 00 до 7f")
            take(), take()
        elif c not in _PATTERN_ESCAPABLE:
            raise PatternError(f"запрещённое экранирование \\{c}")

    def char_class() -> None:
        take()  # [
        if peek() == "^":
            raise PatternError("отрицание класса [^...] запрещено")
        count = 0
        while peek() and peek() != "]":
            if peek() == "\\":
                escape_seq(True)
            elif peek() in "[":
                raise PatternError("[ внутри класса — только через \\[")
            else:
                take()
            count += 1
        if take() != "]" or count == 0:
            raise PatternError("класс не закрыт или пуст")

    def quantifier() -> str:
        """Квантификатор после атома или "", если его нет."""
        c = peek()
        if c in ("?", "*", "+"):
            take()
        elif c == "{":
            match = re.match(r"\{([0-9]+)(?:,([0-9]+))?\}", pattern[position:])
            if not match:
                raise PatternError("квантификатор только {n} или {n,m}")
            low, high = match.group(1), match.group(2)
            if high is not None and int(low) > int(high):
                raise PatternError("в {n,m} n больше m")
            for _ in match.group(0):
                take()
            c = match.group(0)
        else:
            return ""
        if peek() in ("?", "+"):
            raise PatternError("ленивые и захватывающие квантификаторы запрещены")
        return c

    def sequence(depth: int, top: bool) -> None:
        nonlocal captures
        while peek() and peek() not in "|)":
            c = peek()
            capture_here = False
            group = c == "("
            if c == "\\":
                escape_seq(False)
            elif c == "[":
                char_class()
            elif c == "(":
                take()
                if pattern.startswith("?:", position):
                    take(), take()
                else:
                    if not top or depth:
                        raise PatternError("захватывающая группа только на верхнем уровне")
                    captures += 1
                    capture_here = True
                alternation(depth + 1, False, capture_here)
                if take() != ")":
                    raise PatternError("группа не закрыта")
            elif c in _PATTERN_SPECIALS:
                raise PatternError(f"запрещённый символ {c!r}")
            else:
                take()
            quant = quantifier()
            if quant and capture_here:
                raise PatternError("квантификатор на группе версии запрещён")
            # Повтор группы стоит движку кадр отката на каждую итерацию: PCRE2 на
            # " inflate 1" и миллионах ".1" съедал гигабайты и упирался в предел.
            # Повтор одного символа или класса идёт циклом без кадров
            if group and quant in ("*", "+"):
                raise PatternError("на группе только ?, {n} или {n,m}: * и + запрещены")

    def alternation(depth: int, top: bool, in_capture: bool) -> None:
        start = position
        sequence(depth, top)
        if position == start:
            raise PatternError("пустая ветка или группа")
        while peek() == "|":
            if top:
                raise PatternError("| на верхнем уровне запрещено, только внутри (?:...)")
            take()
            start = position
            sequence(depth, top)
            if position == start:
                raise PatternError("пустая ветка")

    alternation(0, True, False)
    if position != len(pattern):
        raise PatternError(f"лишний символ {pattern[position]!r}")
    if captures != 1:
        raise PatternError("нужна ровно одна захватывающая группа — версия")


# Правило 9.5: версия из сигнатуры — те же символы, что у версии из opkg (правило 8.5)
SIGNATURE_VERSION = re.compile(rb"[A-Za-z0-9+._~-]+")


def check_signature_file(data: object) -> list[str]:
    """Правило 9.1: файл signatures/<name>.json. Возвращает id сигнатур, иначе PatternError.

    Каждый пример — match по правилу 3 — должен находиться шаблоном целиком
    и давать указанную версию.
    """
    if not isinstance(data, dict) or set(data) != {"name", "signatures"}:
        raise PatternError("в файле ровно поля name и signatures")
    if not isinstance(data["name"], str) or not _SIGNATURE_NAME.fullmatch(data["name"]):
        raise PatternError("name — строчные латинские буквы, цифры, + . _ -")
    signatures = data["signatures"]
    if not isinstance(signatures, list) or not signatures:
        raise PatternError("signatures — непустой список")

    ids = []
    for signature in signatures:
        if not isinstance(signature, dict) or set(signature) != {"id", "pattern", "confidence", "examples"}:
            raise PatternError("у сигнатуры ровно поля id, pattern, confidence, examples")
        if not isinstance(signature["id"], str) or not _SIGNATURE_ID.fullmatch(signature["id"]):
            raise PatternError(f"плохой id: {signature['id']!r}")
        if signature["confidence"] not in CONFIDENCES:
            raise PatternError(f"{signature['id']}: confidence из {CONFIDENCES}")
        check_pattern(signature["pattern"])
        compiled = re.compile(signature["pattern"].encode("ascii"))
        # Без якорей и просмотров шаблон, который может совпасть с пустым, совпадает и с b""
        if compiled.match(b"") is not None:
            raise PatternError(f"{signature['id']}: шаблон совпадает с пустой строкой")
        examples = signature["examples"]
        if not isinstance(examples, list) or not examples:
            raise PatternError(f"{signature['id']}: нужен хотя бы один пример")
        for example in examples:
            raw = unescape(example["match"])
            found = compiled.fullmatch(raw)
            if found is None or found.group(1).decode("ascii") != example["version"]:
                raise PatternError(f"{signature['id']}: пример {example['match']!r} не даёт {example['version']}")
            if not SIGNATURE_VERSION.fullmatch(found.group(1)):
                raise PatternError(f"{signature['id']}: версия {example['version']!r} не по правилу 9.5")
        ids.append(signature["id"])
    return ids


# Правило 10.1: экспортируемое имя в наборе L3 — имя функции или переменной C
L3_SYMBOL = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")


def _check_version_text(text: object, where: str) -> None:
    if not isinstance(text, str) or not SIGNATURE_VERSION.fullmatch(text.encode("ascii", "replace")):
        raise PatternError(f"{where}: {text!r} — не версия по правилу 9.5")


def check_l3_signature_file(data: object) -> list[str]:
    """Правило 10.1: файл signatures/l3/<name>.json. Возвращает id сигнатур, иначе PatternError."""
    if not isinstance(data, dict) or set(data) != {"name", "sonames", "symbol_sets"}:
        raise PatternError("в файле ровно поля name, sonames и symbol_sets")
    if not isinstance(data["name"], str) or not _SIGNATURE_NAME.fullmatch(data["name"]):
        raise PatternError("name — строчные латинские буквы, цифры, + . _ -")
    sonames, symbol_sets = data["sonames"], data["symbol_sets"]
    if not isinstance(sonames, list) or not isinstance(symbol_sets, list) or not sonames + symbol_sets:
        raise PatternError("sonames и symbol_sets — списки, хотя бы один не пуст")

    ids = []
    for signature in sonames:
        if not isinstance(signature, dict) or set(signature) != {"id", "pattern", "confidence", "versions", "examples"}:
            raise PatternError("у сигнатуры SONAME ровно поля id, pattern, confidence, versions, examples")
        sid = signature["id"]
        if not isinstance(sid, str) or not _SIGNATURE_ID.fullmatch(sid):
            raise PatternError(f"плохой id: {sid!r}")
        if signature["confidence"] not in CONFIDENCES:
            raise PatternError(f"{sid}: confidence из {CONFIDENCES}")
        check_pattern(signature["pattern"])
        compiled = re.compile(signature["pattern"].encode("ascii"))
        if compiled.match(b"") is not None:
            raise PatternError(f"{sid}: шаблон совпадает с пустой строкой")
        versions = signature["versions"]
        if not isinstance(versions, dict):
            raise PatternError(f"{sid}: versions — объект")
        for abi, bounds in versions.items():
            _check_version_text(abi, f"{sid}: номер")
            if not isinstance(bounds, dict) or set(bounds) != {"min", "max"}:
                raise PatternError(f"{sid}: у диапазона ровно поля min и max")
            _check_version_text(bounds["min"], f"{sid}: min")
            _check_version_text(bounds["max"], f"{sid}: max")
            # id диапазона — «имя@мин..макс»: «..» внутри границы сделал бы его неоднозначным
            if ".." in bounds["min"] + "|" + bounds["max"] or bounds["min"] == bounds["max"]:
                raise PatternError(f"{sid}: границы без «..» и не равны друг другу")
        examples = signature["examples"]
        if not isinstance(examples, list) or not examples:
            raise PatternError(f"{sid}: нужен хотя бы один пример")
        for example in examples:
            found = compiled.fullmatch(unescape(example["soname"]))
            if found is None or found.group(1).decode("ascii") != example["abi"]:
                raise PatternError(f"{sid}: пример {example['soname']!r} не даёт {example['abi']}")
        ids.append(sid)

    for signature in symbol_sets:
        if not isinstance(signature, dict) or set(signature) != {"id", "symbols", "min_match"}:
            raise PatternError("у набора имён ровно поля id, symbols, min_match")
        sid = signature["id"]
        if not isinstance(sid, str) or not _SIGNATURE_ID.fullmatch(sid):
            raise PatternError(f"плохой id: {sid!r}")
        symbols = signature["symbols"]
        if not isinstance(symbols, list) or not symbols or not all(
            isinstance(s, str) and L3_SYMBOL.fullmatch(s) for s in symbols
        ):
            raise PatternError(f"{sid}: symbols — непустой список имён C")
        # Одна запись: по возрастанию побайтово и без повторов
        if symbols != sorted(set(symbols)):
            raise PatternError(f"{sid}: symbols по возрастанию и без повторов")
        levels = signature["min_match"]
        if not isinstance(levels, dict) or not levels or set(levels) - set(CONFIDENCES):
            raise PatternError(f"{sid}: min_match — пороги для high, medium, low")
        previous = len(symbols) + 1
        for confidence in CONFIDENCES:
            if confidence not in levels:
                continue
            threshold = levels[confidence]
            if type(threshold) is not int or not 1 <= threshold <= len(symbols) or threshold >= previous:
                raise PatternError(f"{sid}: порог {confidence} от 1 до числа имён, выше уверенность — выше порог")
            previous = threshold
        ids.append(sid)
    return ids
