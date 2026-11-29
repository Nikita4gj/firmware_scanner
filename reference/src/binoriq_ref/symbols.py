"""L3: SONAME и экспортируемые имена — правило 10 в docs/output-schema/rules.md.

Сигнатуры лежат данными в signatures/l3.json; их будет использовать и C++,
когда L3 туда перенесут. Сигнатура SONAME — шаблон из подмножества правила 9.2,
который должен совпасть со всем SONAME; группа — номер ABI из SONAME, по таблице
versions он даёт диапазон версий. Набор имён — характерные экспорты библиотеки и
confidence_thresholds: сколько из них должно найтись для каждой уверенности.

Что именно берётся из ELF (SONAME, его смещение, экспорты), решает
elf.read_dynamic: здесь только сопоставление с сигнатурами.
"""

import json
import re
from dataclasses import dataclass
from pathlib import Path

from binoriq_ref.elf import Dynamic
from binoriq_ref.signatures import FORMAT_VERSION, SignatureError, signatures_dir

# Правило 10.1: имя файла сигнатур L3 в каталоге сигнатур
FILE_NAME = "l3.json"
_NAME = re.compile(r"[a-z0-9+._-]+")

CONFIDENCES = ("high", "medium", "low")  # по убыванию: у находки наибольшая из выполненных


@dataclass(frozen=True)
class SonameSignature:
    id: str
    component: str
    confidence: str
    pattern: re.Pattern[bytes]
    versions: dict[str, tuple[str, str]]  # номер из SONAME → (min, max)


@dataclass(frozen=True)
class SymbolSet:
    id: str
    component: str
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


def _load_library(
    library: object,
    sonames: list[SonameSignature],
    symbol_sets: list[SymbolSet],
) -> None:
    if not isinstance(library, dict) or set(library) != {"component", "sonames", "symbol_sets"}:
        raise SignatureError("у библиотеки ровно поля component, sonames, symbol_sets")
    component = library["component"]
    if not isinstance(component, str) or not _NAME.fullmatch(component):
        raise SignatureError(f"component {component!r}: строчные латинские буквы, цифры, + . _ -")
    soname_items, symbol_set_items = library["sonames"], library["symbol_sets"]
    if (
        not isinstance(soname_items, list)
        or not isinstance(symbol_set_items, list)
        or not soname_items + symbol_set_items
    ):
        raise SignatureError(f"{component}: sonames и symbol_sets — списки, хотя бы один не пуст")

    for item in soname_items:
        if not isinstance(item, dict) or set(item) != {"id", "pattern", "confidence", "versions"}:
            raise SignatureError("у сигнатуры SONAME ровно поля id, pattern, confidence, versions")
        if not isinstance(item["id"], str) or not _NAME.fullmatch(item["id"]):
            raise SignatureError(f"плохой id: {item['id']!r}")
        if item["confidence"] not in CONFIDENCES:
            raise SignatureError(f"{item['id']}: confidence {item['confidence']!r}")
        pattern = re.compile(item["pattern"].encode("ascii"))
        if pattern.groups != 1:
            raise SignatureError(f"{item['id']}: нужна ровно одна группа")
        versions = {abi: (r["min"], r["max"]) for abi, r in item["versions"].items()}
        sonames.append(
            SonameSignature(item["id"], component, item["confidence"], pattern, versions)
        )

    for item in symbol_set_items:
        if not isinstance(item, dict) or set(item) != {"id", "symbols", "confidence_thresholds"}:
            raise SignatureError("у набора имён ровно поля id, symbols, confidence_thresholds")
        if not isinstance(item["id"], str) or not _NAME.fullmatch(item["id"]):
            raise SignatureError(f"плохой id: {item['id']!r}")
        symbols = frozenset(symbol.encode("ascii") for symbol in item["symbols"])
        thresholds = item["confidence_thresholds"]
        if not isinstance(thresholds, dict) or not thresholds or set(thresholds) - set(CONFIDENCES):
            raise SignatureError(f"{item['id']}: confidence_thresholds — high, medium или low")
        levels = []
        previous = len(symbols) + 1
        for confidence in CONFIDENCES:
            if confidence not in thresholds:
                continue
            threshold = thresholds[confidence]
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
        symbol_sets.append(SymbolSet(item["id"], component, symbols, tuple(levels)))


def load(directory: Path | None = None) -> Signatures:
    """Все сигнатуры L3 файла signatures/l3.json, по возрастанию id. directory —
    каталог сигнатур целиком (как у signatures.load). Файлы проверяет
    check_rules.py, здесь — только то, без чего поиск даст неверный ответ."""
    path = (directory or signatures_dir()) / FILE_NAME
    sonames: list[SonameSignature] = []
    symbol_sets: list[SymbolSet] = []

    try:
        data = json.loads(path.read_text(encoding="utf-8"))
        if not isinstance(data, dict) or set(data) != {"format_version", "libraries"}:
            raise SignatureError(f"{path}: в файле ровно поля format_version и libraries")
        if data["format_version"] != FORMAT_VERSION:
            raise SignatureError(f"{path}: format_version {data['format_version']!r}, нужен 2")
        libraries = data["libraries"]
        if not isinstance(libraries, list) or not libraries:
            raise SignatureError(f"{path}: libraries — непустой список")
        for library in libraries:
            _load_library(library, sonames, symbol_sets)
    except SignatureError:
        raise
    except (OSError, ValueError, KeyError, TypeError, AttributeError, re.error) as exc:
        raise SignatureError(f"{path}: {type(exc).__name__}: {exc}") from exc

    ids = [s.id for s in sonames] + [s.id for s in symbol_sets]
    if len(ids) != len(set(ids)):
        raise SignatureError(f"{path}: id сигнатур повторяются")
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
                    name=signature.component,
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
                name=symbol_set.component,
                kind="symbol_set",
                confidence=confidence,
                version_range=None,
                offset=None,
                match=b"",
                symbols=found_names,
            )
        )
    return hits
