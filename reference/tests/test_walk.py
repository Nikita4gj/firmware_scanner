"""Тесты обхода. Каждый тест — один пункт правил (rules.md, разделы 4 и 7)."""

import errno
import os
import socket
import sys

import pytest

import otsos_ref.walk as walk
from otsos_ref.walk import WalkError, WalkResult, list_files

needs_non_root = pytest.mark.skipif(os.geteuid() == 0, reason="root читает каталоги и без прав")


def touch(path, data=b"x"):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def run(tmp_path):
    return list_files(os.fsencode(tmp_path))


@pytest.fixture
def locked(tmp_path):
    """Каталоги с урезанными правами; после теста права возвращаются, иначе pytest не удалит их."""
    paths = []

    def lock(path, mode):
        os.chmod(path, mode)
        paths.append(path)

    yield lock
    for p in paths:
        os.chmod(p, 0o700)


def test_empty_dir(tmp_path):
    assert run(tmp_path) == WalkResult(files=[], errors=[])


def test_nested_paths_are_relative(tmp_path):
    touch(tmp_path / "a.txt")
    touch(tmp_path / "usr" / "lib" / "libssl.so")
    assert run(tmp_path).files == [b"a.txt", b"usr/lib/libssl.so"]


def test_byte_order_not_path_order(tmp_path):
    # по байтам '-' (0x2d) < '/' (0x2f): lib-old раньше lib/x, как у C++ после report_paths
    touch(tmp_path / "lib" / "x")
    touch(tmp_path / "lib-old")
    touch(tmp_path / "Z")
    assert run(tmp_path).files == [b"Z", b"lib-old", b"lib/x"]


def test_symlinks_are_skipped(tmp_path):
    touch(tmp_path / "usr" / "lib" / "libssl.so.1.1")
    touch(tmp_path / "target" / "inner")
    os.symlink("libssl.so.1.1", tmp_path / "usr" / "lib" / "libssl.so")  # на файл внутри
    os.symlink("/etc/passwd", tmp_path / "usr" / "lib" / "outside")  # наружу
    os.symlink("nowhere", tmp_path / "usr" / "lib" / "dangling")  # битая
    os.symlink("..", tmp_path / "usr" / "lib" / "loop")  # петля
    os.symlink("../target", tmp_path / "usr" / "dirlink")  # на каталог внутри
    assert run(tmp_path) == WalkResult(files=[b"target/inner", b"usr/lib/libssl.so.1.1"], errors=[])


@needs_non_root
def test_closed_dir_is_error_and_walk_goes_on(tmp_path, locked):
    touch(tmp_path / "bin" / "busybox")
    touch(tmp_path / "etc" / "secret" / "shadow")
    locked(tmp_path / "etc" / "secret", 0o000)
    assert run(tmp_path) == WalkResult(
        files=[b"bin/busybox"],
        errors=[WalkError(b"etc/secret", "permission_denied")],
    )


@needs_non_root
def test_read_only_dir_lists_files_but_not_subdirs(tmp_path, locked):
    # r--: имена видны, зайти нельзя — файл в списке, подкаталог — ошибка
    touch(tmp_path / "etc" / "r_only" / "a")
    touch(tmp_path / "etc" / "r_only" / "sub" / "b")
    locked(tmp_path / "etc" / "r_only", 0o444)
    assert run(tmp_path) == WalkResult(
        files=[b"etc/r_only/a"],
        errors=[WalkError(b"etc/r_only/sub", "permission_denied")],
    )


@needs_non_root
def test_exec_only_dir_is_error(tmp_path, locked):
    touch(tmp_path / "etc" / "x_only" / "c")
    locked(tmp_path / "etc" / "x_only", 0o111)
    assert run(tmp_path).errors == [WalkError(b"etc/x_only", "permission_denied")]


@needs_non_root
def test_unreadable_file_is_listed(tmp_path, locked):
    # обход файлы не открывает: ошибка будет на шаге чтения, не здесь
    touch(tmp_path / "lib" / "unreadable.so")
    locked(tmp_path / "lib" / "unreadable.so", 0o000)
    assert run(tmp_path) == WalkResult(files=[b"lib/unreadable.so"], errors=[])


@pytest.mark.skipif(sys.platform == "darwin", reason="macOS не создаёт имена не в UTF-8")
def test_non_utf8_name_is_kept_as_bytes(tmp_path):
    with open(os.fsencode(tmp_path) + b"/bin-\xff\xfe", "wb") as f:
        f.write(b"x")
    assert run(tmp_path).files == [b"bin-\xff\xfe"]


def test_hard_links_count_per_path(tmp_path):
    touch(tmp_path / "bin" / "busybox")
    os.link(tmp_path / "bin" / "busybox", tmp_path / "bin" / "ls")
    assert run(tmp_path).files == [b"bin/busybox", b"bin/ls"]


def test_fifo_and_socket_are_skipped(tmp_path):
    touch(tmp_path / "f")
    os.mkfifo(tmp_path / "fifo")
    sock = socket.socket(socket.AF_UNIX)
    try:
        sock.bind(os.fsencode(tmp_path / "s"))
    except OSError:  # путь к сокету длиннее лимита — тогда без сокета
        pass
    finally:
        sock.close()
    assert run(tmp_path) == WalkResult(files=[b"f"], errors=[])


def test_empty_dirs_give_nothing(tmp_path):
    (tmp_path / "a" / "b" / "c").mkdir(parents=True)
    assert run(tmp_path) == WalkResult(files=[], errors=[])


def test_root_with_trailing_slash(tmp_path):
    touch(tmp_path / "lib" / "x")
    assert list_files(os.fsencode(tmp_path) + b"/").files == [b"lib/x"]


def test_root_symlink_is_followed(tmp_path):
    touch(tmp_path / "real" / "bin" / "busybox")
    os.symlink("real", tmp_path / "link")
    assert list_files(os.fsencode(tmp_path / "link")).files == [b"bin/busybox"]


@needs_non_root
def test_closed_root_raises(tmp_path, locked):
    locked(tmp_path, 0o000)
    with pytest.raises(PermissionError):
        list_files(os.fsencode(tmp_path))


@needs_non_root
def test_read_only_root_is_walked(tmp_path, locked):
    # корень r--: список имён читается, значит это не кривой вход (как check_root в C++);
    # дальше всё как у каталога r-- внутри дерева
    touch(tmp_path / "a")
    touch(tmp_path / "sub" / "b")
    locked(tmp_path, 0o400)
    result = list_files(os.fsencode(tmp_path))
    assert result == WalkResult(files=[b"a"], errors=[WalkError(b"sub", "permission_denied")])


def test_missing_root_raises(tmp_path):
    with pytest.raises(FileNotFoundError):
        list_files(os.fsencode(tmp_path / "nope"))


def test_deep_tree_has_no_recursion_limit(tmp_path):
    depth = 300  # обход без рекурсии: глубина ограничена только длиной пути в ОС
    d = tmp_path
    for _ in range(depth):
        d = d / "d"
    touch(d / "leaf")
    assert run(tmp_path).files == [b"d/" * depth + b"leaf"]


def test_same_input_same_output(tmp_path):
    for name in ["b", "a/c", "a/b", "z/y/x", "a-b"]:
        touch(tmp_path / name)
    assert run(tmp_path) == run(tmp_path)


# --- сбои, которые на настоящей ФС не воспроизвести: подменяем os.scandir


class _FailingIterator:
    """Отдаёт первые элементы настоящего каталога, потом падает с exc."""

    def __init__(self, real, keep, exc):
        self._real, self._keep, self._exc = real, keep, exc

    def __enter__(self):
        return self

    def __exit__(self, *a):
        self._real.close()

    def __iter__(self):
        return self

    def __next__(self):
        if self._keep == 0:
            raise self._exc
        self._keep -= 1
        return next(self._real)


def _fail_in(monkeypatch, victim, *, keep=0, exc):
    real_scandir = os.scandir

    def fake(path):
        if path.endswith(victim):
            if keep < 0:
                raise exc
            return _FailingIterator(real_scandir(path), keep, exc)
        return real_scandir(path)

    monkeypatch.setattr(walk.os, "scandir", fake)


def test_failure_mid_dir_keeps_what_was_read(tmp_path, monkeypatch):
    for name in ["d/1", "d/2", "d/3", "other"]:
        touch(tmp_path / name)
    _fail_in(monkeypatch, b"/d", keep=1, exc=OSError(errno.EIO, "I/O error"))
    result = run(tmp_path)
    assert len(result.files) == 2  # other + один из d/, прочитанный до сбоя
    assert b"other" in result.files
    assert result.errors == [WalkError(b"d", "read_failed")]


def test_failure_mid_root_raises(tmp_path, monkeypatch):
    touch(tmp_path / "a")
    touch(tmp_path / "b")
    _fail_in(monkeypatch, os.fsencode(tmp_path.name), keep=1, exc=OSError(errno.EIO, "I/O error"))
    with pytest.raises(OSError):
        run(tmp_path)


@pytest.mark.parametrize(
    ("exc", "code"),
    [
        (PermissionError(errno.EACCES, "denied"), "permission_denied"),
        (PermissionError(errno.EPERM, "not permitted"), "permission_denied"),
        (OSError(errno.EIO, "I/O error"), "read_failed"),
        (OSError(errno.ENAMETOOLONG, "too long"), "read_failed"),
        (OSError(errno.ELOOP, "loop"), "read_failed"),
    ],
)
def test_error_codes_by_errno(tmp_path, monkeypatch, exc, code):
    touch(tmp_path / "d" / "x")
    _fail_in(monkeypatch, b"/d", keep=-1, exc=exc)
    assert run(tmp_path).errors == [WalkError(b"d", code)]


def test_os_maps_eperm_to_permission_error():
    # опора правила: Python сам делает из EPERM исключение PermissionError
    assert type(OSError(errno.EPERM, "x")) is PermissionError
    assert type(OSError(errno.EACCES, "x")) is PermissionError
