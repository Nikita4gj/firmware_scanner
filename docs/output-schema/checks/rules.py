"""Эталонные функции правил вывода 0.2.0 (rules.md). Только stdlib.

Это не ядро, а определение правил кодом: C++-ядро и эталон на Python
должны давать то же самое на checks/escape_vectors.json и на examples/.
"""

import json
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
    строки. Обрезка только по целым именам. Если не влезает даже первое
    имя, оно режется по единицам, как обычный match.
    """
    escaped_names = sorted({escape(name) for name in names})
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
