"""Тесты ELF: магия и разбор. Случаи — те же, что в C++ (tests/elf_tests/ElfFile_tests.cpp).

Имена по исходу, как в C++:
- accepts — True, файл начинается с магии ELF; у parse_elf — разобранный ElfFile;
- rejects — False, файл прочитан, но это не ELF; у parse_elf — None;
- reports — исключение: файл открыть, прочитать или разобрать не удалось.
"""

import errno
import os
import shutil
import struct
from pathlib import Path

import pytest
from helpers import create_socket_file, needs_non_root

import binoriq_ref.elf as elf
from binoriq_ref.elf import (
    ELF_MAGIC,
    MAX_ELF_SIZE,
    FileTooShortError,
    ParseFailedError,
    Symbol,
    has_elf_magic,
    parse_elf,
)
from binoriq_ref.files import TooLargeError


def check(path, data=None):
    if data is not None:
        path.write_bytes(data)
    return has_elf_magic(os.fsencode(path))


# --- обычные файлы


def test_accepts_elf_magic(tmp_path):
    assert check(tmp_path / "f", b"\x7fELF\x02\x01\x01" + b"\0" * 100)


def test_accepts_exactly_four_bytes(tmp_path):
    assert check(tmp_path / "f", b"\x7fELF")


@pytest.mark.parametrize(
    "data",
    [
        b"",  # пустой
        b"\x7fEL",  # первые 3 байта магии
        b"\x7fELG",  # отличается последний байт
        b"ELF\x7f",  # те же байты в другом порядке
        b"#!/bin/sh\n",  # скрипт
    ],
)
def test_rejects_non_elf(tmp_path, data):
    assert not check(tmp_path / "f", data)


def test_accepts_magic_read_in_pieces(tmp_path, monkeypatch):
    # read может отдать меньше, чем просили; магия собирается из кусков
    real_read = os.read
    monkeypatch.setattr(elf.os, "read", lambda fd, n: real_read(fd, 1))
    assert check(tmp_path / "f", b"\x7fELF")


# --- ошибки открытия и чтения летят наружу


def test_reports_missing_file(tmp_path):
    with pytest.raises(FileNotFoundError):
        check(tmp_path / "nope")


def test_reports_directory(tmp_path):
    # каталог открывается, EISDIR даёт только read
    with pytest.raises(IsADirectoryError):
        check(tmp_path)


def test_reports_symlink(tmp_path):
    (tmp_path / "real").write_bytes(b"\x7fELF")
    os.symlink("real", tmp_path / "link")
    with pytest.raises(OSError) as e:
        check(tmp_path / "link")
    assert e.value.errno == errno.ELOOP


def test_reports_read_error(tmp_path, monkeypatch):
    def fail(fd, n):
        raise OSError(errno.EIO, "I/O error")

    monkeypatch.setattr(elf.os, "read", fail)
    with pytest.raises(OSError):
        check(tmp_path / "f", b"\x7fELF")


def test_reports_read_error_and_closes_fd(tmp_path, monkeypatch):
    closed = []
    real_close = os.close

    def fail(fd, n):
        raise OSError(errno.EIO, "I/O error")

    monkeypatch.setattr(elf.os, "read", fail)
    monkeypatch.setattr(elf.os, "close", lambda fd: (closed.append(fd), real_close(fd)))
    with pytest.raises(OSError):
        check(tmp_path / "f", b"\x7fELF")
    assert len(closed) == 1


# --- права


@needs_non_root
def test_reports_no_read_permission(tmp_path, set_perms):
    (tmp_path / "f").write_bytes(b"\x7fELF")
    set_perms(tmp_path / "f", 0o000)
    with pytest.raises(PermissionError):
        check(tmp_path / "f")


@needs_non_root
def test_accepts_in_dir_with_search_only(tmp_path, set_perms):
    # чтобы открыть файл по имени, у каталога нужен x, r не нужен
    d = tmp_path / "d"
    d.mkdir()
    (d / "f").write_bytes(b"\x7fELF")
    set_perms(d, 0o100)
    assert check(d / "f")


@needs_non_root
def test_reports_in_dir_with_read_only(tmp_path, set_perms):
    d = tmp_path / "d"
    d.mkdir()
    (d / "f").write_bytes(b"\x7fELF")
    set_perms(d, 0o400)
    with pytest.raises(PermissionError):
        check(d / "f")


@needs_non_root
def test_reports_in_dir_with_read_write(tmp_path, set_perms):
    # w без x тоже не даёт открыть файл по имени
    d = tmp_path / "d"
    d.mkdir()
    (d / "f").write_bytes(b"\x7fELF")
    set_perms(d, 0o600)
    with pytest.raises(PermissionError):
        check(d / "f")


# --- особые файлы: обход их не отдаёт, но файл могли подменить после обхода


def test_rejects_fifo_without_writer(tmp_path):
    os.mkfifo(tmp_path / "p")
    assert not check(tmp_path / "p")  # O_NONBLOCK: open не ждёт писателя, read отдаёт 0


def test_rejects_fifo_with_writer(tmp_path):
    # писатель держит канал открытым, данных нет: read с O_NONBLOCK даёт EAGAIN.
    # O_RDWR, потому что O_WRONLY ждал бы читателя, а с O_NONBLOCK без читателя — ENXIO
    os.mkfifo(tmp_path / "p")
    writer = os.open(tmp_path / "p", os.O_RDWR | os.O_CLOEXEC)
    try:
        assert not check(tmp_path / "p")
    finally:
        os.close(writer)


def test_reports_socket(tmp_path):
    # open на файле сокета не проходит: ENXIO в Linux, EOPNOTSUPP в macOS.
    # Это не отказ в правах, значит в выводе read_failed
    create_socket_file(tmp_path / "s")
    with pytest.raises(OSError) as exc:
        check(tmp_path / "s")
    assert exc.value.errno in {errno.ENXIO, errno.EOPNOTSUPP}


def test_rejects_fifo_without_data(tmp_path, monkeypatch):
    def would_block(fd, n):
        raise BlockingIOError(errno.EAGAIN, "would block")

    monkeypatch.setattr(elf.os, "read", would_block)
    assert not check(tmp_path / "f", b"\x7fELF")


# --- разбор ELF: parse_elf. Случаи те же, что у ElfFile::create в C++.
# Исходы те же: accepts — ElfFile, rejects — None, reports — исключение.
#
# libfixture.so и libfixture_nostd.so в tests/data собраны под aarch64 из
# tests/elf_tests/fixtures C++ теми же командами, что в tests/CMakeLists.txt
# (как пересобрать, написано в tests/data/README.md). Ожидания те же, что в C++,
# кроме версии glibc у импортов: на aarch64 это GLIBC_2.17, на x86_64 GLIBC_2.2.5.

DATA = Path(__file__).resolve().parent / "data"
LIBFIXTURE = DATA / "libfixture.so"
LIBFIXTURE_NOSTD = DATA / "libfixture_nostd.so"

LIBFIXTURE_EXPORTS = [
    Symbol(b"fixture_add", b"FIXTURE_1.0"),
    Symbol(b"fixture_global_counter", b"FIXTURE_1.0"),
    Symbol(b"fixture_int_divide", b"FIXTURE_2.0"),
    Symbol(b"fixture_int_mult", b"FIXTURE_2.0"),
    Symbol(b"fixture_name_length", b"FIXTURE_2.0"),
]
NOSTD_EXPORTS = [
    Symbol(b"fixture_add"),
    Symbol(b"fixture_global_counter"),
    Symbol(b"fixture_int_divide"),
    Symbol(b"fixture_int_mult"),
    Symbol(b"fixture_name_length"),
]


def by_name(symbols):
    # Порядок в .dynsym задаёт линкер, поэтому сравнение без порядка, как
    # UnorderedElementsAreArray в C++
    return sorted(symbols, key=lambda s: (s.name, s.version or b""))


def copy_elf(tmp_path, source=LIBFIXTURE):
    path = tmp_path / "elf"
    shutil.copyfile(source, path)
    return path


def parse(path):
    return parse_elf(os.fsencode(path))


def elf64_header(path):
    """e_phoff, e_phentsize, e_phnum из заголовка Elf64 (little-endian)."""
    data = path.read_bytes()[:64]
    assert data[4] == 2, f"{path} собран не под 64 бита"
    (e_phoff,) = struct.unpack_from("<Q", data, 0x20)
    e_phentsize, e_phnum = struct.unpack_from("<HH", data, 0x36)
    return e_phoff, e_phentsize, e_phnum


# обычные файлы


def test_parse_accepts_libfixture(tmp_path):
    result = parse(copy_elf(tmp_path))
    assert result.needed == [b"libc.so.6"]
    assert result.soname == b"libfixture.so.1"
    assert by_name(result.exports) == LIBFIXTURE_EXPORTS
    assert by_name(result.imports) == [
        Symbol(b"__cxa_finalize", b"GLIBC_2.17"),
        Symbol(b"strlen", b"GLIBC_2.17"),
    ]


def test_parse_accepts_nostd(tmp_path):
    # без libc, SONAME и скрипта версий: нет NEEDED, SONAME и .gnu.version
    result = parse(copy_elf(tmp_path, LIBFIXTURE_NOSTD))
    assert result.needed == []
    assert result.soname is None
    assert by_name(result.exports) == NOSTD_EXPORTS
    assert result.imports == []


def test_parse_accepts_elf_and_keeps_path_as_given(tmp_path):
    path = os.fsencode(copy_elf(tmp_path))
    assert parse_elf(path).path == path


def test_parse_accepts_non_utf8_names(tmp_path):
    # Имена в ELF — байты, не текст. LIEF отдаёт str только для правильного UTF-8,
    # остальное bytes; эталон обязан вернуть ровно байты из файла, как std::string в C++
    path = copy_elf(tmp_path)
    data = path.read_bytes()
    for old, new in [
        (b"libc.so.6\0", b"libc.s\xe9.6\0"),
        (b"libfixture.so.1\0", b"libfixture.s\x80.1\0"),
        (b"\0fixture_add\0", b"\0fixture_\xffdd\0"),
        (b"\0FIXTURE_2.0\0", b"\0FIXTURE_\xc3.0\0"),
    ]:
        assert old in data
        data = data.replace(old, new)
    path.write_bytes(data)

    result = parse(path)
    assert result.needed == [b"libc.s\xe9.6"]
    assert result.soname == b"libfixture.s\x80.1"
    assert Symbol(b"fixture_\xffdd", b"FIXTURE_1.0") in result.exports
    assert Symbol(b"fixture_int_mult", b"FIXTURE_\xc3.0") in result.exports


# не ELF: None


@pytest.mark.parametrize(
    "data",
    [
        b"",  # пустой
        b"\x7fEL",  # первые 3 байта магии
        b"\x7fELG",  # отличается последний байт
        b"not an ELF file",
    ],
)
def test_parse_rejects_non_elf(tmp_path, data):
    path = tmp_path / "f"
    path.write_bytes(data)
    assert parse(path) is None


def test_parse_rejects_large_non_elf(tmp_path):
    # предел проверяется после магии: большой файл без магии — просто не ELF
    path = tmp_path / "f"
    path.write_bytes(b"MZ")
    os.truncate(path, MAX_ELF_SIZE + 1)  # дыра, места на диске не занимает
    assert parse(path) is None


def test_parse_rejects_fifo_with_writer(tmp_path):
    # не обычный файл: fstat отсекает его до чтения, канал не читается
    os.mkfifo(tmp_path / "p")
    writer = os.open(tmp_path / "p", os.O_RDWR | os.O_CLOEXEC)
    try:
        assert parse(tmp_path / "p") is None
    finally:
        os.close(writer)


# не разобрался: ParseFailedError и TooLargeError


def test_parse_reports_file_too_large(tmp_path):
    path = copy_elf(tmp_path)
    os.truncate(path, MAX_ELF_SIZE + 1)
    with pytest.raises(TooLargeError):
        parse(path)


def test_parse_accepts_file_at_size_limit(tmp_path):
    # ровно 512 МиБ ещё разбирается: хвост из нулей LIEF не мешает
    path = copy_elf(tmp_path)
    os.truncate(path, MAX_ELF_SIZE)
    assert parse(path).soname == b"libfixture.so.1"


def test_parse_reports_magic_only(tmp_path):
    path = tmp_path / "f"
    path.write_bytes(ELF_MAGIC)
    with pytest.raises(ParseFailedError):
        parse(path)


def test_parse_reports_header_without_segments(tmp_path):
    # класс ELF64 на месте, а таблицы сегментов в файле нет
    path = copy_elf(tmp_path)
    os.truncate(path, 64)  # sizeof(Elf64_Ehdr)
    with pytest.raises(ParseFailedError):
        parse(path)


def test_parse_reports_dynamic_segment_without_entries(tmp_path):
    # таблица сегментов цела, а всё, что за ней, отрезано вместе с содержимым DYNAMIC
    path = copy_elf(tmp_path)
    e_phoff, e_phentsize, e_phnum = elf64_header(path)
    os.truncate(path, e_phoff + e_phnum * e_phentsize)
    with pytest.raises(ParseFailedError):
        parse(path)


def test_parse_reports_class_none(tmp_path):
    path = copy_elf(tmp_path)
    data = bytearray(path.read_bytes())
    # LIEF угадывает класс по e_machine, если EI_CLASS не годится: NONE выходит,
    # только когда не годятся оба
    data[4] = 0  # EI_CLASS = ELFCLASSNONE
    data[18:20] = b"\0\0"  # e_machine = EM_NONE
    path.write_bytes(bytes(data))
    with pytest.raises(ParseFailedError):
        parse(path)


def test_parse_reports_when_lief_returns_none(tmp_path, monkeypatch):
    monkeypatch.setattr(elf.lief.ELF, "parse", lambda data, config: None)
    with pytest.raises(ParseFailedError):
        parse(copy_elf(tmp_path))


# не прочитался: OSError и FileTooShortError


def test_parse_reports_missing_file(tmp_path):
    with pytest.raises(FileNotFoundError):
        parse(tmp_path / "nope")


def test_parse_reports_directory(tmp_path):
    with pytest.raises(IsADirectoryError):
        parse(tmp_path)


def test_parse_reports_symlink_to_elf(tmp_path):
    copy_elf(tmp_path)
    os.symlink("elf", tmp_path / "link")
    with pytest.raises(OSError) as exc:
        parse(tmp_path / "link")
    assert exc.value.errno == errno.ELOOP


def test_parse_reports_socket(tmp_path):
    create_socket_file(tmp_path / "s")
    with pytest.raises(OSError) as exc:
        parse(tmp_path / "s")
    assert exc.value.errno in {errno.ENXIO, errno.EOPNOTSUPP}


@needs_non_root
def test_parse_reports_no_read_permission(tmp_path, set_perms):
    path = copy_elf(tmp_path)
    set_perms(path, 0o000)
    with pytest.raises(PermissionError):
        parse(path)


def test_parse_reports_file_shrunk_while_reading(tmp_path, monkeypatch):
    # fstat обещал больше, чем дал pread: после 100 байт файл кончился
    real_pread = os.pread

    def short_pread(fd, n, pos):
        return real_pread(fd, n, pos)[: max(0, 100 - pos)]

    monkeypatch.setattr(elf.os, "pread", short_pread)
    with pytest.raises(FileTooShortError):
        parse(copy_elf(tmp_path))


def test_parse_reads_in_pieces(tmp_path, monkeypatch):
    # pread может отдать меньше, чем просили; файл собирается из кусков
    real_pread = os.pread
    monkeypatch.setattr(elf.os, "pread", lambda fd, n, pos: real_pread(fd, min(n, 4096), pos))
    assert parse(copy_elf(tmp_path)).soname == b"libfixture.so.1"


def test_parse_reports_read_error_and_closes_fd(tmp_path, monkeypatch):
    closed = []
    real_close = os.close

    def fail(fd, n, pos):
        raise OSError(errno.EIO, "I/O error")

    monkeypatch.setattr(elf.os, "pread", fail)
    monkeypatch.setattr(elf.os, "close", lambda fd: (closed.append(fd), real_close(fd)))
    with pytest.raises(OSError) as exc:
        parse(copy_elf(tmp_path))
    assert exc.value.errno == errno.EIO
    assert len(closed) == 1
