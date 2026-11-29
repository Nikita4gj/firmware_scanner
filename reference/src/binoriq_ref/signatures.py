"""L2: строки версий по сигнатурам — правило 9 в docs/output-schema/rules.md.

Сигнатуры лежат данными в signatures/l2.json, общие для C++ и эталона.
L3 живёт отдельно, в signatures/l3.json: у слоёв разные схемы файлов и разный поиск.
Шаблон — регулярное выражение из подмножества, которое одинаково понимают
Python re, RE2 и PCRE2 (правило 9.2, проверка — check_pattern в
docs/output-schema/checks/rules.py). Ровно одна захватывающая группа — версия.
Якорь — точная строка, которая входит в любое совпадение шаблона: если её нет
в файле, регулярка этого файла не запускается.

Поиск идёт по всем байтам ELF-файла: строка версии лежит в .rodata, но
разбирать секции ради неё не нужно, а одинаковый результат у двух реализаций
так получить проще.
"""

import json
import os
import re
from dataclasses import dataclass
from pathlib import Path

# Правило 9.3: ELF больше этого не читаем, это too_large. Как MAX_FILE_SIZE в ElfFile.cpp
SIZE_LIMIT = 512 * 1024 * 1024

# По умолчанию — signatures/ в корне репозитория ядра
DEFAULT_DIR = Path(__file__).resolve().parents[3] / "signatures"
DIR_ENV = "BINORIQ_SIGNATURES_DIR"

# Правило 9.1: формат и имя файла сигнатур L2
FORMAT_VERSION = 2
FILE_NAME = "l2.json"

# Правило 9.1: id и component — строчные латинские буквы, цифры, + . _ -
_NAME = re.compile(r"[a-z0-9+._-]+")
# Правило 9.5: версия — те же символы, что у версии из opkg (правило 8.5)
_VERSION = re.compile(rb"[A-Za-z0-9+._~-]+")


class SignatureError(Exception):
    """Сигнатуры не загрузились: это внутренняя ошибка ядра (код 3), а не вход."""


@dataclass(frozen=True)
class Signature:
    id: str
    component: str  # каноническое имя библиотеки, из поля component
    confidence: str  # high | medium | low
    anchor: bytes  # точная строка внутри каждого совпадения pattern
    pattern: re.Pattern[bytes]


@dataclass(frozen=True)
class Hit:
    signature: Signature
    version: str
    offset: int  # первый байт совпадения в файле
    match: bytes  # совпадение целиком, из файла


def signatures_dir() -> Path:
    return Path(os.environ[DIR_ENV]) if os.environ.get(DIR_ENV) else DEFAULT_DIR


def _anchor(text: object) -> bytes:
    r"""Якорь из JSON в байты: \xNN — байт, \\ — обратная косая черта."""
    if not isinstance(text, str) or not text:
        raise SignatureError("anchor — непустая строка")

    result = bytearray()
    position = 0

    while position < len(text):
        char = text[position]
        if char == "\\":
            kind = text[position + 1 : position + 2]
            if kind == "x":
                digits = text[position + 2 : position + 4]
                if len(digits) != 2 or any(digit not in "0123456789abcdef" for digit in digits):
                    raise SignatureError(f"anchor: {text!r}: нужен \\xNN из двух строчных цифр")
                value = int(digits, 16)
                if value > 0x7F:
                    raise SignatureError(f"anchor: {text!r}: \\xNN больше 7f")
                result.append(value)
                position += 4
            elif kind == "\\":
                result.append(0x5C)
                position += 2
            else:
                raise SignatureError(f"anchor: {text!r}: обратная косая только перед x или \\")
        else:
            if not 0x20 <= ord(char) <= 0x7E:
                raise SignatureError(f"anchor: {text!r}: только печатаемый ASCII")
            result += char.encode("ascii")
            position += 1

    return bytes(result)


def load(directory: Path | None = None) -> list[Signature]:
    """Все сигнатуры L2 файла signatures/l2.json, по возрастанию id. directory —
    каталог сигнатур целиком (как у symbols.load). Файлы проверяет check_rules.py,
    здесь — только то, без чего поиск даст неверный ответ."""
    path = (directory or signatures_dir()) / FILE_NAME
    result: list[Signature] = []

    try:
        data = json.loads(path.read_text(encoding="utf-8"))
        if not isinstance(data, dict) or set(data) != {"format_version", "signatures"}:
            raise SignatureError(f"{path}: в файле ровно поля format_version и signatures")
        if data["format_version"] != FORMAT_VERSION:
            raise SignatureError(f"{path}: format_version {data['format_version']!r}, нужен 2")
        signatures = data["signatures"]
        if not isinstance(signatures, list) or not signatures:
            raise SignatureError(f"{path}: signatures — непустой список")
        for item in signatures:
            if not isinstance(item, dict) or set(item) != {
                "id",
                "component",
                "confidence",
                "anchor",
                "pattern",
            }:
                raise SignatureError(
                    "у сигнатуры ровно поля id, component, confidence, anchor, pattern"
                )
            if not isinstance(item["id"], str) or not _NAME.fullmatch(item["id"]):
                raise SignatureError(f"плохой id: {item['id']!r}")
            if not isinstance(item["component"], str) or not _NAME.fullmatch(item["component"]):
                raise SignatureError(f"{item['id']}: component — строчные буквы, цифры, + . _ -")
            if item["confidence"] not in ("high", "medium", "low"):
                raise SignatureError(f"{item['id']}: confidence high, medium или low")
            pattern = re.compile(item["pattern"].encode("ascii"))
            if pattern.groups != 1:
                raise SignatureError(f"{item['id']}: нужна ровно одна группа")
            result.append(
                Signature(
                    item["id"],
                    item["component"],
                    item["confidence"],
                    _anchor(item["anchor"]),
                    pattern,
                )
            )
    except SignatureError:
        raise
    except (OSError, ValueError, KeyError, TypeError, re.error) as exc:
        raise SignatureError(f"{path}: {type(exc).__name__}: {exc}") from exc

    ids = [signature.id for signature in result]
    if len(ids) != len(set(ids)):
        raise SignatureError(f"{path}: id сигнатур повторяются")
    return sorted(result, key=lambda signature: signature.id)


def find(data: bytes, signatures: list[Signature]) -> list[Hit]:
    """Правило 9.4: совпадения в байтах файла.

    Сначала проверяется якорь: регулярка сигнатуры запускается, только если
    якорь в файле есть. Для каждой такой сигнатуры — все непересекающиеся
    совпадения слева направо (re.finditer; так же ищут RE2 и PCRE2). Совпадение
    с версией не по правилу 9.5 пропускается. Из совпадений одной сигнатуры с
    одной версией остаётся первое: строка версии нередко лежит в файле дважды.
    """
    hits: list[Hit] = []
    for signature in signatures:
        if signature.anchor not in data:
            continue
        seen: set[bytes] = set()
        for found in signature.pattern.finditer(data):
            version = found.group(1)
            if version in seen or not _VERSION.fullmatch(version):
                continue
            seen.add(version)
            hits.append(Hit(signature, version.decode("ascii"), found.start(), found.group()))
    return hits
