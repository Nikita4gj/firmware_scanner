"""Тесты счётчиков stats. Каждый тест — один пункт правила 7 (rules.md)."""

import errno
import os

import pytest
from helpers import create_file, needs_non_root

import binoriq_ref.elf as elf
import binoriq_ref.scan as scan_mod
from binoriq_ref.scan import Stats, scan
from binoriq_ref.walk import WalkError, WalkResult

ELF = b"\x7fELF\x02\x01\x01" + b"\0" * 9


def run(tmp_path):
    return scan(os.fsencode(tmp_path))


def test_empty_tree(tmp_path):
    result = run(tmp_path)
    assert result.stats == Stats(files_seen=0, elf_files=0, files_with_errors=0)
    assert result.elf == []
    assert result.errors == []


def test_counts_elf_among_files(tmp_path):
    create_file(tmp_path / "bin" / "busybox", ELF)
    create_file(tmp_path / "usr" / "lib" / "libc.so", ELF)
    create_file(tmp_path / "etc" / "passwd", b"root:x:0:0")
    create_file(tmp_path / "short", b"\x7fE")  # короче 4 байт: не ELF и не ошибка
    create_file(tmp_path / "empty", b"")  # пустой тоже считается
    result = run(tmp_path)
    assert result.stats == Stats(files_seen=5, elf_files=2, files_with_errors=0)
    assert result.elf == [b"bin/busybox", b"usr/lib/libc.so"]
    assert result.errors == []


def test_hard_links_count_per_path(tmp_path):
    create_file(tmp_path / "bin" / "busybox", ELF)
    for name in ["ls", "cat", "sh"]:
        os.link(tmp_path / "bin" / "busybox", tmp_path / "bin" / name)
    result = run(tmp_path)
    assert result.stats == Stats(files_seen=4, elf_files=4, files_with_errors=0)


def test_symlinks_are_not_counted(tmp_path):
    create_file(tmp_path / "lib" / "libssl.so.1.1", ELF)
    os.symlink("libssl.so.1.1", tmp_path / "lib" / "libssl.so")
    result = run(tmp_path)
    assert result.stats == Stats(files_seen=1, elf_files=1, files_with_errors=0)
    assert result.elf == [b"lib/libssl.so.1.1"]


@needs_non_root
def test_unreadable_file_is_seen_not_elf_and_error(tmp_path, set_perms):
    create_file(tmp_path / "bin" / "secret", ELF)
    create_file(tmp_path / "bin" / "ok", ELF)
    set_perms(tmp_path / "bin" / "secret", 0o000)
    result = run(tmp_path)
    assert result.stats == Stats(files_seen=2, elf_files=1, files_with_errors=1)
    assert result.errors == [WalkError(b"bin/secret", "permission_denied")]


@needs_non_root
def test_files_in_closed_dir_are_not_seen(tmp_path, set_perms):
    create_file(tmp_path / "etc" / "secret" / "a", ELF)
    create_file(tmp_path / "etc" / "secret" / "b", ELF)
    set_perms(tmp_path / "etc" / "secret", 0o000)
    result = run(tmp_path)
    # нечитаемый каталог — ошибка, но не файл: files_with_errors больше files_seen
    assert result.stats == Stats(files_seen=0, elf_files=0, files_with_errors=1)
    assert result.errors == [WalkError(b"etc/secret", "permission_denied")]


@needs_non_root
def test_elf_in_read_only_dir(tmp_path, set_perms):
    # r--: имена видны, обход файл нашёл, а открыть его нельзя
    create_file(tmp_path / "r_only" / "libz.so", ELF)
    set_perms(tmp_path / "r_only", 0o400)
    result = run(tmp_path)
    assert result.files == [b"r_only/libz.so"]
    assert result.stats == Stats(files_seen=1, elf_files=0, files_with_errors=1)
    assert result.errors == [WalkError(b"r_only/libz.so", "permission_denied")]


@needs_non_root
def test_read_only_root(tmp_path, set_perms):
    # корень r--: обход идёт, а открыть по имени нельзя ни один файл
    root = tmp_path / "rootfs"
    create_file(root / "bin", ELF)
    create_file(root / "etc", b"text")
    set_perms(root, 0o400)
    result = run(root)
    assert result.stats == Stats(files_seen=2, elf_files=0, files_with_errors=2)
    assert result.errors == [
        WalkError(b"bin", "permission_denied"),
        WalkError(b"etc", "permission_denied"),
    ]


@needs_non_root
def test_walk_and_read_errors_merge_sorted(tmp_path, set_perms):
    create_file(tmp_path / "a" / "x", ELF)
    create_file(tmp_path / "b" / "y", ELF)
    create_file(tmp_path / "c", ELF)
    set_perms(tmp_path / "a" / "x", 0o000)  # ошибка чтения
    set_perms(tmp_path / "b", 0o000)  # ошибка обхода
    result = run(tmp_path)
    assert result.errors == [
        WalkError(b"a/x", "permission_denied"),
        WalkError(b"b", "permission_denied"),
    ]
    assert result.stats == Stats(files_seen=2, elf_files=1, files_with_errors=2)


@pytest.mark.parametrize(
    ("exc", "code"),
    [
        (PermissionError(errno.EACCES, "denied"), "permission_denied"),
        (PermissionError(errno.EPERM, "not permitted"), "permission_denied"),
        (OSError(errno.EIO, "I/O error"), "read_failed"),
        (OSError(errno.ELOOP, "loop"), "read_failed"),  # файл подменили ссылкой после обхода
    ],
)
def test_read_error_codes_by_errno(tmp_path, monkeypatch, exc, code):
    create_file(tmp_path / "f", ELF)

    def fail(path, flags):
        raise exc

    monkeypatch.setattr(elf.os, "open", fail)
    result = run(tmp_path)
    assert result.errors == [WalkError(b"f", code)]
    assert result.stats == Stats(files_seen=1, elf_files=0, files_with_errors=1)


def test_two_errors_on_one_path_count_once(tmp_path, monkeypatch):
    # сейчас у пути бывает одна ошибка, но с шагами разбора их станет больше;
    # подсовываем обходу ошибку на тот же файл, который потом не откроется
    create_file(tmp_path / "f", ELF)
    monkeypatch.setattr(
        scan_mod,
        "list_files",
        lambda root: WalkResult(files=[b"f"], errors=[WalkError(b"f", "read_failed")]),
    )

    def fail(path, flags):
        raise PermissionError(errno.EACCES, "denied")

    monkeypatch.setattr(elf.os, "open", fail)
    result = run(tmp_path)
    assert result.errors == [WalkError(b"f", "permission_denied"), WalkError(b"f", "read_failed")]
    assert result.stats.files_with_errors == 1


def test_root_with_trailing_slash(tmp_path):
    create_file(tmp_path / "bin" / "busybox", ELF)
    assert scan(os.fsencode(tmp_path) + b"/").elf == [b"bin/busybox"]


def test_missing_root_raises(tmp_path):
    with pytest.raises(FileNotFoundError):
        scan(os.fsencode(tmp_path / "nope"))
