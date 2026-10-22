"""Тесты ELF по магии. Случаи — те же, что в C++ (tests/elf_tests/ElfFile_tests.cpp).

Имена по исходу, как в C++:
- accepts — True, файл начинается с магии ELF;
- rejects — False, файл прочитан, но это не ELF;
- reports — OSError, файл открыть или прочитать не удалось.
"""

import errno
import os

import pytest

import otsos_ref.elf as elf
from otsos_ref.elf import has_elf_magic

needs_non_root = pytest.mark.skipif(os.geteuid() == 0, reason="root читает файлы и без прав")


def check(path, data=None):
    if data is not None:
        path.write_bytes(data)
    return has_elf_magic(os.fsencode(path))


@pytest.fixture
def locked(tmp_path):
    """Права после теста возвращаются, иначе pytest не удалит каталог."""
    paths = []

    def lock(path, mode):
        os.chmod(path, mode)
        paths.append(path)

    yield lock
    for p in paths:
        os.chmod(p, 0o700)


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
def test_reports_no_read_permission(tmp_path, locked):
    (tmp_path / "f").write_bytes(b"\x7fELF")
    locked(tmp_path / "f", 0o000)
    with pytest.raises(PermissionError):
        check(tmp_path / "f")


@needs_non_root
def test_accepts_in_dir_with_search_only(tmp_path, locked):
    # чтобы открыть файл по имени, у каталога нужен x, r не нужен
    d = tmp_path / "d"
    d.mkdir()
    (d / "f").write_bytes(b"\x7fELF")
    locked(d, 0o100)
    assert check(d / "f")


@needs_non_root
def test_reports_in_dir_with_read_only(tmp_path, locked):
    d = tmp_path / "d"
    d.mkdir()
    (d / "f").write_bytes(b"\x7fELF")
    locked(d, 0o400)
    with pytest.raises(PermissionError):
        check(d / "f")


# --- особые файлы: обход их не отдаёт, но файл могли подменить после обхода


def test_rejects_fifo_without_writer(tmp_path):
    os.mkfifo(tmp_path / "p")
    assert not check(tmp_path / "p")  # O_NONBLOCK: open не ждёт писателя, read отдаёт 0


def test_rejects_fifo_without_data(tmp_path, monkeypatch):
    def would_block(fd, n):
        raise BlockingIOError(errno.EAGAIN, "would block")

    monkeypatch.setattr(elf.os, "read", would_block)
    assert not check(tmp_path / "f", b"\x7fELF")
