"""L2: строки версий по сигнатурам — правило 9 в docs/output-schema/rules.md.

Сигнатуры лежат данными в signatures/<имя>.json, общие для C++ и эталона.
Шаблон — регулярное выражение из подмножества, которое одинаково понимают
Python re, RE2 и PCRE2 (правило 9.2, проверка — check_pattern в
docs/output-schema/checks/rules.py). Ровно одна захватывающая группа — версия.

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

# Правило 9.5: версия — те же символы, что у версии из opkg (правило 8.5)
_VERSION = re.compile(rb"[A-Za-z0-9+._~-]+")


class SignatureError(Exception):
    """Сигнатуры не загрузились: это внутренняя ошибка ядра (код 3), а не вход."""


@dataclass(frozen=True)
class Signature:
    id: str
    name: str  # каноническое имя библиотеки, из поля name файла
    confidence: str  # high | medium | low
    pattern: re.Pattern[bytes]


@dataclass(frozen=True)
class Hit:
    signature: Signature
    version: str
    offset: int  # первый байт совпадения в файле
    match: bytes  # совпадение целиком, из файла


def signatures_dir() -> Path:
    return Path(os.environ[DIR_ENV]) if os.environ.get(DIR_ENV) else DEFAULT_DIR


def load(directory: Path | None = None) -> list[Signature]:
    """Все сигнатуры каталога, по возрастанию id. Файлы проверяет check_rules.py,
    здесь — только то, без чего поиск даст неверный ответ."""
    directory = directory or signatures_dir()
    result: list[Signature] = []
    try:
        files = sorted(directory.glob("*.json"))
        for path in files:
            data = json.loads(path.read_text(encoding="utf-8"))
            if path.stem != data["name"]:
                raise SignatureError(f"{path.name}: name {data['name']!r} не как у файла")
            for item in data["signatures"]:
                pattern = re.compile(item["pattern"].encode("ascii"))
                if pattern.groups != 1:
                    raise SignatureError(f"{item['id']}: нужна ровно одна группа")
                result.append(Signature(item["id"], data["name"], item["confidence"], pattern))
    except SignatureError:
        raise
    except (OSError, ValueError, KeyError, TypeError, re.error) as exc:
        raise SignatureError(f"{directory}: {type(exc).__name__}: {exc}") from exc

    if not files:
        raise SignatureError(f"{directory}: нет ни одной сигнатуры")
    ids = [signature.id for signature in result]
    if len(ids) != len(set(ids)):
        raise SignatureError(f"{directory}: id сигнатур повторяются")
    return sorted(result, key=lambda signature: signature.id)


def find(data: bytes, signatures: list[Signature]) -> list[Hit]:
    """Правило 9.4: совпадения в байтах файла.

    Для каждой сигнатуры — все непересекающиеся совпадения слева направо
    (re.finditer; так же ищут RE2 и PCRE2). Совпадение с версией не по
    правилу 9.5 пропускается. Из совпадений одной сигнатуры с одной версией
    остаётся первое: строка версии нередко лежит в файле дважды.
    """
    hits: list[Hit] = []
    for signature in signatures:
        seen: set[bytes] = set()
        for found in signature.pattern.finditer(data):
            version = found.group(1)
            if version in seen or not _VERSION.fullmatch(version):
                continue
            seen.add(version)
            hits.append(Hit(signature, version.decode("ascii"), found.start(), found.group()))
    return hits
