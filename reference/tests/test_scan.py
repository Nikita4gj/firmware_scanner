"""Тесты scan: счётчики stats по правилу 7, базы opkg по правилу 8, поиск L2 по правилу 9."""

import errno
import os

import pytest
from helpers import create_file, needs_non_root

import binoriq_ref.elf as elf
import binoriq_ref.opkg as opkg
import binoriq_ref.scan as scan_mod
import binoriq_ref.signatures as l2
from binoriq_ref.opkg import SIZE_LIMIT, Package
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


# --- правило 6: текст ОС для stderr


@needs_non_root
def test_unreadable_file_keeps_os_text(tmp_path, set_perms):
    create_file(tmp_path / "secret", ELF)
    set_perms(tmp_path / "secret", 0o000)
    assert [e.detail for e in run(tmp_path).errors] == [os.strerror(errno.EACCES)]


def test_walk_and_read_texts_merge_on_same_error(tmp_path, monkeypatch):
    # обход и чтение дали одну и ту же пару (path, code) с разными текстами: одна ошибка
    create_file(tmp_path / "f", ELF)
    walked = WalkError(b"f", "read_failed", "walk text")
    monkeypatch.setattr(
        scan_mod, "list_files", lambda root: WalkResult(files=[b"f"], errors=[walked])
    )

    def fail(path, flags):
        raise OSError(errno.EIO, "read text")

    monkeypatch.setattr(elf.os, "open", fail)
    [error] = run(tmp_path).errors
    assert (error.path, error.code, error.detail) == (b"f", "read_failed", "read text; walk text")


# --- правило 8: базы opkg

STATUS = b"Package: dnsmasq\nVersion: 2.80-16\nStatus: install ok installed\n"
DNSMASQ = Package("dnsmasq", "2.80", 0, b"Package: dnsmasq\nVersion: 2.80-16")


def test_status_at_root(tmp_path):
    create_file(tmp_path / "usr" / "lib" / "opkg" / "status", STATUS)
    result = run(tmp_path)
    assert result.packages == [(b"usr/lib/opkg/status", DNSMASQ)]
    assert result.errors == []


def test_status_deeper_in_tree(tmp_path):
    # unblob кладёт корневую ФС вглубь выходного каталога
    create_file(
        tmp_path / "fw.extract" / "squashfs-root" / "usr" / "lib" / "opkg" / "status", STATUS
    )
    create_file(tmp_path / "usr" / "lib" / "opkg" / "status", STATUS)
    result = run(tmp_path)
    assert result.packages == [
        (b"fw.extract/squashfs-root/usr/lib/opkg/status", DNSMASQ),
        (b"usr/lib/opkg/status", DNSMASQ),
    ]


def test_other_opkg_files_are_not_read(tmp_path):
    create_file(tmp_path / "usr" / "lib" / "opkg" / "info" / "dnsmasq.control", STATUS)
    create_file(tmp_path / "var" / "lib" / "opkg" / "status", STATUS)
    assert run(tmp_path).packages == []


def test_status_symlink_is_not_read(tmp_path):
    create_file(tmp_path / "real", STATUS)
    (tmp_path / "usr" / "lib" / "opkg").mkdir(parents=True)
    os.symlink("../../../real", tmp_path / "usr" / "lib" / "opkg" / "status")
    result = run(tmp_path)
    assert result.packages == []
    assert result.errors == []


def test_too_large_status(tmp_path):
    path = tmp_path / "usr" / "lib" / "opkg" / "status"
    create_file(path, STATUS)
    os.truncate(path, SIZE_LIMIT + 1)
    result = run(tmp_path)
    assert result.packages == []
    assert result.errors == [WalkError(b"usr/lib/opkg/status", "too_large")]
    assert result.errors[0].detail == f"size {SIZE_LIMIT + 1} bytes, limit {SIZE_LIMIT}"
    assert result.stats == Stats(files_seen=1, elf_files=0, files_with_errors=1)


@needs_non_root
def test_unreadable_status(tmp_path, set_perms):
    create_file(tmp_path / "usr" / "lib" / "opkg" / "status", STATUS)
    set_perms(tmp_path / "usr" / "lib" / "opkg" / "status", 0o000)
    result = run(tmp_path)
    assert result.packages == []
    # магия и база не прочитались с одной причиной: ошибка одна
    assert result.errors == [WalkError(b"usr/lib/opkg/status", "permission_denied")]
    assert result.stats.files_with_errors == 1


def test_status_read_error_after_magic(tmp_path, monkeypatch):
    # магию прочитали, а базу уже нет: ошибка на путь базы
    create_file(tmp_path / "usr" / "lib" / "opkg" / "status", STATUS)

    def fail(path):
        raise OSError(errno.EIO, "I/O error")

    monkeypatch.setattr(scan_mod, "read_status", fail)
    result = run(tmp_path)
    assert result.packages == []
    assert result.errors == [WalkError(b"usr/lib/opkg/status", "read_failed")]
    assert result.errors[0].detail == "I/O error"


def test_garbage_status_is_not_an_error(tmp_path):
    create_file(tmp_path / "usr" / "lib" / "opkg" / "status", ELF + bytes(range(256)))
    result = run(tmp_path)
    assert result.packages == []
    assert result.errors == []
    assert result.stats == Stats(files_seen=1, elf_files=1, files_with_errors=0)


def test_size_limit_is_read_at_call_time(tmp_path, monkeypatch):
    monkeypatch.setattr(opkg, "SIZE_LIMIT", 10)
    create_file(tmp_path / "usr" / "lib" / "opkg" / "status", STATUS)
    assert run(tmp_path).errors == [WalkError(b"usr/lib/opkg/status", "too_large")]


# --- правило 9: поиск L2 по ELF

BANNER = b"BusyBox v1.36.1 (2024-07-22 22:56:41 UTC)"


def found(result):
    return [(path, hit.signature.id, hit.version, hit.offset) for path, hit in result.hits]


def test_elf_is_searched(tmp_path):
    create_file(tmp_path / "bin" / "busybox", ELF + b"\x00" + BANNER)
    assert found(run(tmp_path)) == [(b"bin/busybox", "busybox-banner", "1.36.1", 17)]


def test_non_elf_is_not_searched(tmp_path):
    create_file(tmp_path / "usr" / "share" / "doc" / "README", BANNER)
    assert run(tmp_path).hits == []


def test_hits_sorted_by_path(tmp_path):
    create_file(tmp_path / "z", ELF + BANNER)
    create_file(tmp_path / "a", ELF + BANNER)
    assert [path for path, _ in run(tmp_path).hits] == [b"a", b"z"]


def test_too_large_elf_is_counted_but_not_searched(tmp_path, monkeypatch):
    monkeypatch.setattr(l2, "SIZE_LIMIT", 20)
    create_file(tmp_path / "bin" / "busybox", ELF + BANNER)
    result = run(tmp_path)
    assert result.hits == []
    assert result.errors == [WalkError(b"bin/busybox", "too_large")]
    assert result.stats == Stats(files_seen=1, elf_files=1, files_with_errors=1)


def test_elf_read_error_after_magic(tmp_path, monkeypatch):
    create_file(tmp_path / "bin" / "busybox", ELF + BANNER)

    def fail(path, limit):
        raise OSError(errno.EIO, "I/O error")

    monkeypatch.setattr(scan_mod, "read_limited", fail)
    result = run(tmp_path)
    assert result.hits == []
    assert result.errors == [WalkError(b"bin/busybox", "read_failed")]
    assert result.stats == Stats(files_seen=1, elf_files=1, files_with_errors=1)


def test_signatures_are_passed_through(tmp_path):
    create_file(tmp_path / "bin" / "busybox", ELF + BANNER)
    assert run_with(tmp_path, []).hits == []


def run_with(tmp_path, signatures):
    return scan(os.fsencode(tmp_path), signatures)
