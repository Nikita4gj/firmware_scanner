"""Обход, ELF по магии и счётчики stats — правило 7 в docs/output-schema/rules.md.

- files_seen — пути обычных файлов из обхода; жёсткие ссылки по каждому пути,
  файл, который не прочитался, тоже считается: обход его видел;
- elf_files — сколько из них начинаются с 7F 45 4C 46; нечитаемый файл не ELF,
  а ошибка на его путь;
- files_with_errors — уникальные пути ошибок, включая каталоги, поэтому
  может быть больше files_seen.
"""

import os
from dataclasses import dataclass

from binoriq_ref.elf import has_elf_magic
from binoriq_ref.walk import WalkError, error_code, list_files


@dataclass(frozen=True)
class Stats:
    files_seen: int
    elf_files: int
    files_with_errors: int


@dataclass(frozen=True)
class ScanResult:
    files: list[bytes]  # как у list_files
    elf: list[bytes]  # пути ELF-файлов, по возрастанию байтов
    errors: list[WalkError]  # ошибки обхода и чтения вместе, по возрастанию (path, code)
    stats: Stats


def scan(root: bytes) -> ScanResult:
    """Проблема с корнем, как и у list_files, летит наружу OSError (код 2)."""
    walked = list_files(root)
    elf: list[bytes] = []
    errors = {(e.path, e.code) for e in walked.errors}

    for rel in walked.files:
        try:
            if has_elf_magic(os.path.join(root, rel)):
                elf.append(rel)
        except OSError as exc:
            errors.add((rel, error_code(exc)))

    stats = Stats(
        files_seen=len(walked.files),
        elf_files=len(elf),
        files_with_errors=len({path for path, _ in errors}),
    )
    return ScanResult(
        files=walked.files,
        elf=elf,  # files уже отсортированы, порядок сохраняется
        errors=[WalkError(p, c) for p, c in sorted(errors)],
        stats=stats,
    )
