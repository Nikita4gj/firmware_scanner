"""Обход, ELF по магии и счётчики stats — правило 7 в docs/output-schema/rules.md.

- files_seen — пути обычных файлов из обхода; жёсткие ссылки по каждому пути,
  файл, который не прочитался, тоже считается: обход его видел;
- elf_files — сколько из них начинаются с 7F 45 4C 46; нечитаемый файл не ELF,
  а ошибка на его путь;
- files_with_errors — уникальные пути ошибок, включая каталоги, поэтому
  может быть больше files_seen.

Заодно читаются базы opkg (L1, правило 8) и ELF-файлы ищутся по сигнатурам
(L2, правило 9): у них ошибки те же, что у любого файла, плюс too_large.
Те же прочитанные байты ELF разбирает LIEF для L3 (правило 10): файл
читается один раз, и L2 с L3 видят одно и то же.
"""

import os
from dataclasses import dataclass, field

from binoriq_ref import signatures as l2
from binoriq_ref import symbols as l3
from binoriq_ref.elf import has_elf_magic, read_dynamic
from binoriq_ref.files import TooLargeError, read_limited
from binoriq_ref.opkg import Package, is_status, parse_status, read_status
from binoriq_ref.signatures import Hit, Signature
from binoriq_ref.walk import (
    Errors,
    WalkError,
    add_error,
    error_code,
    error_detail,
    list_files,
    to_walk_errors,
)


@dataclass(frozen=True)
class Stats:
    files_seen: int
    elf_files: int
    files_with_errors: int


@dataclass(frozen=True)
class ScanResult:
    files: list[bytes]  # как у list_files
    elf: list[bytes]  # пути ELF-файлов, по возрастанию байтов
    packages: list[tuple[bytes, Package]]  # (путь базы opkg, пакет), базы по возрастанию байтов
    hits: list[tuple[bytes, Hit]]  # (путь ELF, находка L2), файлы по возрастанию байтов
    errors: list[WalkError]  # ошибки обхода и чтения вместе, по возрастанию (path, code)
    stats: Stats
    l3_hits: list[tuple[bytes, l3.Hit]] = field(default_factory=list)  # (путь ELF, находка L3)


def scan(
    root: bytes,
    signatures: list[Signature] | None = None,
    l3_signatures: l3.Signatures | None = None,
) -> ScanResult:
    """Проблема с корнем, как и у list_files, летит наружу OSError (код 2).

    signatures — сигнатуры L2, l3_signatures — L3; без них берутся из signatures/l2.json
    и signatures/l3.json (signatures.load и symbols.load).
    """
    if signatures is None:
        signatures = l2.load()
    if l3_signatures is None:
        l3_signatures = l3.load()
    walked = list_files(root)
    elf: list[bytes] = []
    packages: list[tuple[bytes, Package]] = []
    hits: list[tuple[bytes, Hit]] = []
    l3_hits: list[tuple[bytes, l3.Hit]] = []
    errors: Errors = {}
    for e in walked.errors:
        add_error(errors, e.path, e.code, e.detail)

    for rel in walked.files:
        is_elf = False
        try:
            is_elf = has_elf_magic(os.path.join(root, rel))
        except OSError as exc:
            add_error(errors, rel, error_code(exc), error_detail(exc))

        if is_elf:
            elf.append(rel)
            try:
                data = read_limited(os.path.join(root, rel), l2.SIZE_LIMIT)
            except OSError as exc:
                add_error(errors, rel, error_code(exc), error_detail(exc))
            except TooLargeError as exc:
                add_error(errors, rel, "too_large", str(exc))
            else:
                hits.extend((rel, hit) for hit in l2.find(data, signatures))
                # Правило 10.2: не разобрался — нет находок L3, но и не ошибка
                dynamic = read_dynamic(data)
                if dynamic is not None:
                    l3_hits.extend((rel, hit) for hit in l3.find(dynamic, l3_signatures))

        if is_status(rel):
            try:
                found = parse_status(read_status(os.path.join(root, rel)))
            except OSError as exc:
                add_error(errors, rel, error_code(exc), error_detail(exc))
            except TooLargeError as exc:
                add_error(errors, rel, "too_large", str(exc))
            else:
                packages.extend((rel, package) for package in found)

    stats = Stats(
        files_seen=len(walked.files),
        elf_files=len(elf),
        files_with_errors=len({path for path, _ in errors}),
    )
    return ScanResult(
        files=walked.files,
        elf=elf,  # files уже отсортированы, порядок сохраняется
        packages=packages,
        hits=hits,
        errors=to_walk_errors(errors),
        stats=stats,
        l3_hits=l3_hits,
    )
