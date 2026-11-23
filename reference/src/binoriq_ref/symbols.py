"""L3: SONAME и экспортируемые имена — правило 10 в docs/output-schema/rules.md.

Сигнатуры лежат данными в signatures/l3/<имя>.json; их будет использовать и C++,
когда L3 туда перенесут. Сигнатура SONAME — шаблон из подмножества правила 9.2,
который должен совпасть со всем SONAME; группа — номер ABI из SONAME, по таблице
versions он даёт диапазон версий. Набор имён — характерные экспорты библиотеки и
пороги: сколько из них должно найтись для каждой уверенности.

Что именно берётся из ELF (SONAME, его смещение, экспорты), решает
elf.read_dynamic: здесь только сопоставление с сигнатурами.
"""

import json
import re
from dataclasses import dataclass
from pathlib import Path

from binoriq_ref.elf import Dynamic
from binoriq_ref.signatures import SignatureError, signatures_dir

# Правило 10.1: каталог сигнатур L3 внутри каталога сигнатур
SUBDIR = "l3"

CONFIDENCES = ("high", "medium", "low")  # по убыванию: у находки наибольшая из выполненных


@dataclass(frozen=True)
class SonameSignature:
    id: str
    name: str
    confidence: str
    pattern: re.Pattern[bytes]
    versions: dict[str, tuple[str, str]]  # номер из SONAME → (min, max)


@dataclass(frozen=True)
class SymbolSet:
    id: str
    name: str
    symbols: frozenset[bytes]
    levels: tuple[tuple[str, int], ...]  # (уверенность, порог), от high к low


@dataclass(frozen=True)
class Signatures:
    sonames: list[SonameSignature]  # по возрастанию id
    symbol_sets: list[SymbolSet]  # по возрастанию id


@dataclass(frozen=True)
class Hit:
    signature_id: str
    name: str
    kind: str  # soname | symbol_set
    confidence: str
    version_range: tuple[str, str] | None  # только у soname, если номер есть в versions
    offset: int | None  # у soname — первый байт строки SONAME, у symbol_set — None
    match: bytes  # у soname — SONAME, у symbol_set — пусто
    symbols: tuple[bytes, ...]  # у symbol_set — найденные имена по возрастанию, у soname — пусто


def _load_file(path: Path, sonames: list[SonameSignature], symbol_sets: list[SymbolSet]) -> None:
    data = json.loads(path.read_text(encoding="utf-8"))
    name = data["name"]
    if path.stem != name:
        raise SignatureError(f"{path.name}: name {name!r} не как у файла")

    for item in data["sonames"]:
        if item["confidence"] not in CONFIDENCES:
            raise SignatureError(f"{item['id']}: confidence {item['confidence']!r}")
        pattern = re.compile(item["pattern"].encode("ascii"))
        if pattern.groups != 1:
            raise SignatureError(f"{item['id']}: нужна ровно одна группа")
        versions = {abi: (r["min"], r["max"]) for abi, r in item["versions"].items()}
        sonames.append(SonameSignature(item["id"], name, item["confidence"], pattern, versions))

    for item in data["symbol_sets"]:
        symbols = frozenset(symbol.encode("ascii") for symbol in item["symbols"])
        levels = []
        previous = len(symbols) + 1
        for confidence in CONFIDENCES:
            if confidence in item["min_match"]:
                threshold = item["min_match"][confidence]
                if type(threshold) is not int or not 1 <= threshold <= len(symbols):
                    raise SignatureError(
                        f"{item['id']}: порог {confidence} — целое от 1 до {len(symbols)}"
                    )
                # Правило 10.1: чем выше уверенность, тем выше порог. Иначе high
                # сработал бы на меньшем числе имён, чем medium, и уверенность соврала бы.
                if threshold >= previous:
                    raise SignatureError(f"{item['id']}: порог {confidence} не выше предыдущего")
                previous = threshold
                levels.append((confidence, threshold))
        if not levels or set(item["min_match"]) - set(CONFIDENCES):
            raise SignatureError(f"{item['id']}: min_match — high, medium или low")
        symbol_sets.append(SymbolSet(item["id"], name, symbols, tuple(levels)))


def load(directory: Path | None = None) -> Signatures:
    """Все сигнатуры L3 каталога, по возрастанию id. directory — каталог сигнатур
    целиком (как у signatures.load), L3 берётся из его подкаталога l3/.
    Файлы проверяет check_rules.py, здесь — только то, без чего поиск даст неверный ответ."""
    directory = (directory or signatures_dir()) / SUBDIR
    sonames: list[SonameSignature] = []
    symbol_sets: list[SymbolSet] = []
    try:
        files = sorted(directory.glob("*.json"))
        for path in files:
            _load_file(path, sonames, symbol_sets)
    except SignatureError:
        raise
    except (OSError, ValueError, KeyError, TypeError, AttributeError, re.error) as exc:
        raise SignatureError(f"{directory}: {type(exc).__name__}: {exc}") from exc

    if not files:
        raise SignatureError(f"{directory}: нет ни одной сигнатуры")
    ids = [s.id for s in sonames] + [s.id for s in symbol_sets]
    if len(ids) != len(set(ids)):
        raise SignatureError(f"{directory}: id сигнатур повторяются")
    return Signatures(
        sorted(sonames, key=lambda s: s.id),
        sorted(symbol_sets, key=lambda s: s.id),
    )


def find(dynamic: Dynamic, signatures: Signatures) -> list[Hit]:
    """Правило 10.4: находки в одном ELF. Сначала SONAME, потом наборы имён, каждые по id."""
    hits: list[Hit] = []

    if dynamic.soname is not None:
        for signature in signatures.sonames:
            found = signature.pattern.fullmatch(dynamic.soname)
            if found is None:
                continue
            abi = found.group(1).decode("ascii")
            hits.append(
                Hit(
                    signature_id=signature.id,
                    name=signature.name,
                    kind="soname",
                    confidence=signature.confidence,
                    version_range=signature.versions.get(abi),
                    offset=dynamic.soname_offset,
                    match=dynamic.soname,
                    symbols=(),
                )
            )

    for symbol_set in signatures.symbol_sets:
        found_names = tuple(sorted(symbol_set.symbols & dynamic.exports))
        confidence = next(
            (level for level, threshold in symbol_set.levels if len(found_names) >= threshold),
            None,
        )
        if confidence is None:
            continue
        hits.append(
            Hit(
                signature_id=symbol_set.id,
                name=symbol_set.name,
                kind="symbol_set",
                confidence=confidence,
                version_range=None,
                offset=None,
                match=b"",
                symbols=found_names,
            )
        )
    return hits
