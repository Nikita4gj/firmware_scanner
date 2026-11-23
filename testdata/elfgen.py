"""Маленькие ELF с DYNAMIC для L3 (правило 10): SONAME, NEEDED, экспорты и импорты.

Только stdlib: им пользуются make_trees.py и тесты эталона, а собрать настоящую
.so под Linux на любой машине нельзя. Файл устроен как у линкера, только без кода:

    заголовок ELF, PT_LOAD на весь файл (адрес = смещение), PT_DYNAMIC,
    .dynstr, .dynsym, .hash (SysV), .dynamic и, если sections, заголовки секций.

Таблица символов: нулевой символ, затем экспорты (GLOBAL FUNC, секция 1,
адрес 0x1000), затем импорты (GLOBAL FUNC, SHN_UNDEF). Имена — байты как есть,
в том числе не UTF-8: так проверяется экранирование (правило 3).
"""

import struct
from dataclasses import dataclass

DT_NULL, DT_NEEDED, DT_HASH, DT_STRTAB, DT_SYMTAB, DT_STRSZ, DT_SYMENT, DT_SONAME = 0, 1, 4, 5, 6, 10, 11, 14


@dataclass(frozen=True)
class Elf:
    data: bytes
    soname_offset: int | None  # где в файле лежит строка SONAME


def make_elf(
    soname: bytes | None = None,
    exports: tuple[bytes, ...] | list[bytes] = (),
    imports: tuple[bytes, ...] | list[bytes] = (),
    needed: tuple[bytes, ...] | list[bytes] = (),
    *,
    bits: int = 64,
    big: bool = False,
    sections: bool = True,
    elf_type: int = 3,  # ET_DYN
    soname_shift: int = 0,  # DT_SONAME показывает на soname_shift байт дальше настоящей строки
    extra: bytes = b"",  # байты в конце файла, например строка версии для L2
) -> Elf:
    e = ">" if big else "<"
    word = "Q" if bits == 64 else "I"

    strtab = bytearray(b"\0")

    def add(name: bytes) -> int:
        offset = len(strtab)
        strtab.extend(name + b"\0")
        return offset

    soname_index = add(soname) if soname is not None else None
    needed_index = [add(name) for name in needed]
    symbols = [(add(name), True) for name in exports] + [(add(name), False) for name in imports]

    ehsize = 64 if bits == 64 else 52
    phentsize = 56 if bits == 64 else 32
    shentsize = 64 if bits == 64 else 40
    syment = 24 if bits == 64 else 16
    dynent = 16 if bits == 64 else 8
    phnum = 2

    def align(value: int) -> int:
        return (value + 7) & ~7

    strtab_off = ehsize + phentsize * phnum
    symtab_off = align(strtab_off + len(strtab))

    symtab = bytearray(syment)
    for name, defined in symbols:
        info = (1 << 4) | 2  # STB_GLOBAL, STT_FUNC
        shndx = 1 if defined else 0
        value = 0x1000 if defined else 0
        if bits == 64:
            symtab += struct.pack(e + "IBBHQQ", name, info, 0, shndx, value, 0)
        else:
            symtab += struct.pack(e + "IIIBBH", name, value, 0, info, 0, shndx)

    nsym = len(symbols) + 1
    hash_off = symtab_off + len(symtab)
    hashtab = struct.pack(e + "III", 1, nsym, 0) + struct.pack(e + "I" * nsym, *([0] * nsym))

    dyn_off = align(hash_off + len(hashtab))
    entries = [(DT_NEEDED, index) for index in needed_index]
    if soname_index is not None:
        entries.append((DT_SONAME, soname_index + soname_shift))
    entries += [
        (DT_STRTAB, strtab_off),
        (DT_STRSZ, len(strtab)),
        (DT_SYMTAB, symtab_off),
        (DT_SYMENT, syment),
        (DT_HASH, hash_off),
        (DT_NULL, 0),
    ]
    dynamic = b"".join(struct.pack(e + word + word, tag, value) for tag, value in entries)

    shstrtab = b"\0.dynstr\0.dynsym\0.hash\0.dynamic\0.shstrtab\0"
    shstr_off = dyn_off + len(dynamic)
    extra_off = shstr_off + len(shstrtab)
    shoff = align(extra_off + len(extra))

    def section(name, kind, flags, offset, size, link, info, alignment, entsize) -> bytes:
        # адрес секции равен её смещению, как и у PT_LOAD
        addr = offset if flags else 0
        if bits == 64:
            fmt = e + "IIQQQQIIQQ"
        else:
            fmt = e + "IIIIIIIIII"
        return struct.pack(fmt, name, kind, flags, addr, offset, size, link, info, alignment, entsize)

    headers = b""
    if sections:
        headers = section(0, 0, 0, 0, 0, 0, 0, 0, 0)
        headers += section(1, 3, 2, strtab_off, len(strtab), 0, 0, 1, 0)  # .dynstr
        headers += section(9, 11, 2, symtab_off, len(symtab), 1, 1, 8, syment)  # .dynsym
        headers += section(17, 5, 2, hash_off, len(hashtab), 2, 0, 4, 4)  # .hash
        headers += section(23, 6, 3, dyn_off, len(dynamic), 1, 0, 8, dynent)  # .dynamic
        headers += section(32, 3, 0, shstr_off, len(shstrtab), 0, 0, 1, 0)  # .shstrtab
    shnum, shstrndx = (6, 5) if sections else (0, 0)
    total = shoff + len(headers) if sections else extra_off + len(extra)

    ident = b"\x7fELF" + bytes([2 if bits == 64 else 1, 2 if big else 1, 1, 0]) + b"\0" * 8
    machine = 62 if bits == 64 else 8  # x86-64 или MIPS
    if bits == 64:
        header = ident + struct.pack(
            e + "HHIQQQIHHHHHH", elf_type, machine, 1, 0, ehsize, shoff if sections else 0, 0,
            ehsize, phentsize, phnum, shentsize, shnum, shstrndx,
        )
        program = struct.pack(e + "IIQQQQQQ", 1, 5, 0, 0, 0, total, total, 0x1000)
        program += struct.pack(e + "IIQQQQQQ", 2, 6, dyn_off, dyn_off, dyn_off, len(dynamic), len(dynamic), 8)
    else:
        header = ident + struct.pack(
            e + "HHIIIIIHHHHHH", elf_type, machine, 1, 0, ehsize, shoff if sections else 0, 0,
            ehsize, phentsize, phnum, shentsize, shnum, shstrndx,
        )
        program = struct.pack(e + "IIIIIIII", 1, 0, 0, 0, total, total, 5, 0x1000)
        program += struct.pack(e + "IIIIIIII", 2, dyn_off, dyn_off, dyn_off, len(dynamic), len(dynamic), 6, 4)

    out = bytearray(total)

    def put(offset: int, data: bytes) -> None:
        out[offset : offset + len(data)] = data

    put(0, header + program)
    put(strtab_off, strtab)
    put(symtab_off, symtab)
    put(hash_off, hashtab)
    put(dyn_off, dynamic)
    put(shstr_off, shstrtab)
    put(extra_off, extra)
    if sections:
        put(shoff, headers)

    soname_offset = strtab_off + soname_index if soname_index is not None else None
    return Elf(bytes(out), soname_offset)
