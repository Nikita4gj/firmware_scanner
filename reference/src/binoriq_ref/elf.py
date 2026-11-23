"""ELF: магия по правилу 7 и разбор через LIEF — то же, что ElfFile::create в C++
(src/lib/elf/ElfFile.cpp).

Правило 7 в docs/output-schema/rules.md: ELF — файл, который начинается
с 7F 45 4C 46. Файл короче 4 байт — не ELF и не ошибка. Если файл не открылся
или не прочитался, OSError летит наружу: ошибку на путь файла пишет вызывающий.

parse_elf повторяет ElfFile::create шаг в шаг: те же проверки в том же порядке,
тот же LIEF 1.0.0 (Python-пакет `lief`, версия закреплена в uv.lock), те же три
проверки после разбора. Поэтому на одном файле обе реализации дают один исход.
parse_data — то же, что ElfFile::parse: разбор уже прочитанных байтов, им пользуется
скан, чтобы L2 и L3 видели один и тот же файл (правило 10.2). read_dynamic — то,
что из разбора берёт L3: SONAME с его смещением и имена экспортов.
"""

import errno
import os
import stat
from dataclasses import dataclass

import lief

from binoriq_ref.files import TooLargeError

ELF_MAGIC = b"\x7fELF"

# Как MAX_FILE_SIZE в ElfFile.cpp; тот же предел у поиска L2 (правило 9.3)
MAX_ELF_SIZE = 512 * 1024 * 1024

# O_NONBLOCK: если на месте файла окажется канал, open не зависнет.
# O_NOFOLLOW: ссылки не читаются никогда (правило 4.8), даже если файл
# подменили ссылкой уже после обхода.
OPEN_FLAGS = os.O_RDONLY | os.O_NONBLOCK | os.O_CLOEXEC | os.O_NOFOLLOW


def has_elf_magic(path: bytes) -> bool:
    fd = os.open(path, OPEN_FLAGS)
    try:
        head = b""
        while len(head) < len(ELF_MAGIC):
            # EINTR Python повторяет сам (PEP 475)
            try:
                chunk = os.read(fd, len(ELF_MAGIC) - len(head))
            except BlockingIOError:
                # Канал без данных. В C++ до чтения канала дело не доходит: fstat
                # показывает, что это не обычный файл. Итог тот же: не ELF и не ошибка
                return False
            if not chunk:
                return False  # файл кончился раньше 4 байт
            head += chunk
        return head == ELF_MAGIC
    finally:
        os.close(fd)


# --- разбор ELF


class FileTooShortError(Exception):
    """Файл кончился раньше, чем обещал fstat: FileErrors::file_too_short в C++."""


class ParseFailedError(Exception):
    """Магия на месте, но LIEF файл не разобрал или он не прошёл проверки:
    ElfErrors::file_parse_failed в C++."""


@dataclass(frozen=True)
class Symbol:
    """Символ из .dynsym: имя и имя версии. version None — версии нет (NO_VERSION в C++)."""

    name: bytes
    version: bytes | None = None


@dataclass(frozen=True)
class ElfFile:
    """Разобранный ELF. soname None — SONAME нет (NO_SONAME в C++).

    Порядок в списках тот же, что в файле: needed по записям DT_NEEDED,
    exports и imports по .dynsym. soname_offset — первый байт строки SONAME
    в файле (правило 10.2), как ElfFile::soname_offset в C++.
    """

    path: bytes
    needed: list[bytes]
    soname: bytes | None
    exports: list[Symbol]
    imports: list[Symbol]
    soname_offset: int | None = None


@dataclass(frozen=True)
class Dynamic:
    """Что L3 берёт из ELF (правило 10.2)."""

    soname: bytes | None  # DT_SONAME, только непустой и только если он лежит по soname_offset
    soname_offset: int | None  # первый байт строки SONAME в файле
    exports: frozenset[bytes]  # непустые имена экспортов из .dynsym, без версий


def _pread_exact(fd: int, size: int, pos: int) -> bytes:
    """Ровно size байт с позиции pos, как read_from_file в C++ (src/lib/utility/file.cpp)."""
    chunks: list[bytes] = []
    done = 0
    while done < size:
        chunk = os.pread(fd, size - done, pos + done)  # EINTR Python повторяет сам
        if not chunk:
            raise FileTooShortError(f"read {pos + done} bytes, expected {pos + size}")
        chunks.append(chunk)
        done += len(chunk)
    return b"".join(chunks)


def _read_elf_file(path: bytes) -> bytes | None:
    """Весь ELF или None, если это не ELF. Как read_elf_file в ElfFile.cpp."""
    fd = os.open(path, OPEN_FLAGS)
    try:
        st = os.fstat(fd)
        if stat.S_ISDIR(st.st_mode):
            # На Linux open каталога с O_RDONLY проходит, поэтому каталог ловится по fstat
            raise IsADirectoryError(errno.EISDIR, os.strerror(errno.EISDIR), path)
        if not stat.S_ISREG(st.st_mode):
            return None  # FIFO, сокет, устройство: не ELF и не ошибка

        size = st.st_size
        if size < len(ELF_MAGIC):
            return None

        head = _pread_exact(fd, len(ELF_MAGIC), 0)
        if head != ELF_MAGIC:
            return None

        # Предел проверяется после магии: большой файл без магии — просто не ELF
        if size > MAX_ELF_SIZE:
            raise TooLargeError(size, MAX_ELF_SIZE)

        # Читается ровно столько, сколько сказал fstat: если файл растёт, хвост
        # не читается, как в C++
        return head + _pread_exact(fd, size - len(ELF_MAGIC), len(ELF_MAGIC))
    finally:
        os.close(fd)


def _parser_config() -> lief.ELF.ParserConfig:
    # Как parser_conf в ElfFile.cpp: только то, что нужно для NEEDED, SONAME и .dynsym
    config = lief.ELF.ParserConfig()
    config.parse_relocations = False
    config.parse_dyn_symbols = True
    config.parse_symtab_symbols = False
    config.parse_symbol_versions = True
    config.parse_notes = False
    config.parse_overlay = False
    return config


_PARSER_CONFIG = _parser_config()

# Логи LIEF настраиваются на весь процесс, как в C++
lief.logging.disable()


def _raw(text: str | bytes) -> bytes:
    """Строка из LIEF в сырые байты файла.

    LIEF в Python отдаёт str, если байты — правильный UTF-8, и bytes, если нет.
    Строгий UTF-8 обратим, поэтому encode возвращает ровно байты из файла,
    те же, что std::string в C++.
    """
    return text.encode("utf-8") if isinstance(text, str) else text


def _symbol(sym: lief.ELF.Symbol) -> Symbol:
    version = sym.symbol_version
    if version is not None and version.has_auxiliary_version:
        return Symbol(_raw(sym.name), _raw(version.symbol_version_auxiliary.name))
    return Symbol(_raw(sym.name))


def _soname_offset(
    binary: lief.ELF.Binary, entry: lief.ELF.DynamicEntry, name: bytes, data: bytes
) -> int | None:
    """Правило 10.2: смещение строки SONAME — DT_STRTAB в файле плюс d_val. LIEF мог взять
    строку и из секции .dynstr, поэтому смещение есть, только если по нему лежат ровно
    эти байты. То же, что soname_offset в ElfFile.cpp."""
    if not name:
        return None
    strtab = binary.get(lief.ELF.DynamicEntry.TAG.STRTAB)
    if strtab is None:
        return None
    base = binary.virtual_address_to_offset(strtab.value)
    if not isinstance(base, int):
        return None  # lief_errors: адрес не попал ни в один сегмент
    if base >= len(data) or entry.value >= len(data) - base:
        return None
    offset = base + entry.value
    if data[offset : offset + len(name)] != name:
        return None
    return offset


def parse_data(path: bytes, data: bytes) -> ElfFile:
    """Разбор уже прочитанных байтов файла path, как ElfFile::parse в C++.

    ParseFailedError — LIEF файл не разобрал или заголовок, сегменты или DYNAMIC
    не сходятся. Магию и предел размера проверяет тот, кто читал файл.
    """
    binary = lief.ELF.parse(data, _PARSER_CONFIG)

    # None: пустой поток, неверная магия или LIEF сам отказался разбирать,
    # например только магия без заголовка
    if binary is None:
        raise ParseFailedError("LIEF did not parse the file")

    # Три проверки ElfFile.cpp: сам LIEF такие файлы не отвергает
    if binary.type == lief.ELF.Header.CLASS.NONE:
        raise ParseFailedError("ELF class is NONE")
    if len(binary.segments) != binary.header.numberof_segments:
        raise ParseFailedError(
            f"{len(binary.segments)} segments parsed, e_phnum {binary.header.numberof_segments}"
        )
    if binary.has(lief.ELF.Segment.TYPE.DYNAMIC) and not binary.dynamic_entries:
        raise ParseFailedError("DYNAMIC segment without entries")

    soname = None
    soname_offset = None
    entry = binary.get(lief.ELF.DynamicEntry.TAG.SONAME)
    if isinstance(entry, lief.ELF.DynamicSharedObject):
        soname = _raw(entry.name)
        soname_offset = _soname_offset(binary, entry, soname, data)

    exports: list[Symbol] = []
    imports: list[Symbol] = []
    for sym in binary.dynamic_symbols:
        if sym.exported:
            exports.append(_symbol(sym))
        elif sym.imported:
            imports.append(_symbol(sym))

    return ElfFile(
        path=path,
        needed=[_raw(name) for name in binary.libraries],
        soname=soname,
        exports=exports,
        imports=imports,
        soname_offset=soname_offset,
    )


def parse_elf(path: bytes) -> ElfFile | None:
    """Разбор ELF, как ElfFile::create в C++: чтение, затем parse_data.

    ElfFile — файл разобран. None — это не ELF: не обычный файл, короче магии,
    не та магия. Ошибки летят наружу:
    - OSError — open, fstat или чтение; IsADirectoryError на каталоге;
    - FileTooShortError — файл стал короче, пока его читали;
    - TooLargeError — ELF больше 512 МиБ;
    - ParseFailedError — магия на месте, но заголовок, сегменты или DYNAMIC не сходятся.
    """
    data = _read_elf_file(path)
    if data is None:
        return None
    return parse_data(path, data)


def read_dynamic(data: bytes) -> Dynamic | None:
    """Правило 10.2: что L3 берёт из ELF. None — файл не разобрался (ParseFailedError
    у parse_data); для L3 это не ошибка, а «доказательств нет»."""
    try:
        parsed = parse_data(b"", data)
    except ParseFailedError:
        return None
    soname = parsed.soname if parsed.soname_offset is not None else None
    exports = frozenset(sym.name for sym in parsed.exports if sym.name)
    return Dynamic(soname, parsed.soname_offset, exports)
