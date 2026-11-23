"""Тесты CLI: коды возврата и stdout/stderr по README_schema.md, корень по правилу 4.

main() гоняется в процессе, а через subprocess — то, что видит платформа:
код возврата процесса и сырые байты stdout.
"""

import errno
import json
import os
import resource
import subprocess
import sys

import jsonschema
import pytest
from helpers import create_file, needs_non_root

import binoriq_ref.cli as cli
from binoriq_ref.cli import (
    EXIT_BAD_INPUT,
    EXIT_INTERNAL_ERROR,
    EXIT_OK,
    EXIT_PARTIAL,
    check_root,
    main,
)
from binoriq_ref.report import build, dump
from binoriq_ref.scan import scan

SCHEMA = os.path.join(os.path.dirname(__file__), "..", "..", "docs", "output-schema", "schema.json")
with open(SCHEMA, encoding="utf-8") as f:
    VALIDATOR = jsonschema.Draft202012Validator(json.load(f))

# CLI от root сразу выходит с кодом 2 (правило 4.7). Под root тесты на коды 0, 1 и 3
# упали бы, а тесты на код 2 прошли бы по чужой причине. test_running_as_root_exit_2
# подменяет geteuid и проверяет это правило и без root
pytestmark = needs_non_root


def run_cli(*args):
    """Настоящий процесс, аргументы байтами, как их передаст платформа."""
    return subprocess.run(  # noqa: S603
        [sys.executable, "-m", "binoriq_ref", *args],
        stdin=subprocess.DEVNULL,
        capture_output=True,
        check=False,
    )


def run_main(capfdbinary, *args):
    code = main(list(args))
    out, err = capfdbinary.readouterr()
    return code, out, err


# --- коды 0 и 1: ровно один JSON в stdout


def test_ok_tree_exit_0_and_one_json(tmp_path):
    create_file(tmp_path / "bin" / "busybox", b"\x7fELF\x02")
    create_file(tmp_path / "etc" / "banner", b"OpenWrt")
    proc = run_cli(os.fsencode(tmp_path))
    assert proc.returncode == EXIT_OK
    assert proc.stdout.endswith(b"\n")
    assert proc.stdout.count(b"\n") == 1  # правило 1: одна строка
    document = json.loads(proc.stdout)
    VALIDATOR.validate(document)
    assert document["status"] == "ok"
    assert proc.stderr == b""


def test_stdout_is_dump_of_build_byte_for_byte(tmp_path):
    create_file(tmp_path / "bin" / "busybox", b"\x7fELF\x02")
    create_file(tmp_path / "usr" / "lib" / "libz.so", b"\x7fELF")
    root = os.fsencode(tmp_path)
    proc = run_cli(root)
    assert proc.stdout == dump(build(root, scan(root)))


def test_empty_tree_exit_0(tmp_path, capfdbinary):
    code, out, _ = run_main(capfdbinary, os.fsencode(tmp_path))
    assert code == EXIT_OK
    assert json.loads(out)["stats"] == {"files_seen": 0, "elf_files": 0, "files_with_errors": 0}


def test_partial_tree_exit_1(tmp_path, set_perms):
    create_file(tmp_path / "bin" / "busybox", b"\x7fELF")
    create_file(tmp_path / "etc" / "secret" / "shadow")
    set_perms(tmp_path / "etc" / "secret", 0o000)
    proc = run_cli(os.fsencode(tmp_path))
    assert proc.returncode == EXIT_PARTIAL
    document = json.loads(proc.stdout)
    VALIDATOR.validate(document)
    assert document["status"] == "partial"
    assert [e["path"] for e in document["file_errors"]] == ["etc/secret"]


def test_unreadable_file_is_partial_not_bad_input(tmp_path, set_perms, capfdbinary):
    create_file(tmp_path / "lib" / "libz.so", b"\x7fELF")
    set_perms(tmp_path / "lib" / "libz.so", 0o000)
    code, out, _ = run_main(capfdbinary, os.fsencode(tmp_path))
    assert code == EXIT_PARTIAL
    assert json.loads(out)["file_errors"][0]["path"] == "lib/libz.so"


def test_exit_code_matches_status(tmp_path, capfdbinary):
    # Платформа сверяет: 0 ⇔ ok, 1 ⇔ partial
    create_file(tmp_path / "a")
    code, out, _ = run_main(capfdbinary, os.fsencode(tmp_path))
    assert (code, json.loads(out)["status"]) == (EXIT_OK, "ok")


# --- корень (правило 4.4): код 2, stdout пуст, причина в stderr


def test_missing_root_exit_2(tmp_path):
    proc = run_cli(os.fsencode(tmp_path / "nope"))
    assert proc.returncode == EXIT_BAD_INPUT
    assert proc.stdout == b""
    assert proc.stderr != b""


def test_root_is_file_exit_2(tmp_path):
    create_file(tmp_path / "firmware.bin", b"\x7fELF")
    proc = run_cli(os.fsencode(tmp_path / "firmware.bin"))
    assert proc.returncode == EXIT_BAD_INPUT
    assert proc.stdout == b""


def test_unreadable_root_exit_2(tmp_path, set_perms):
    root = tmp_path / "rootfs"
    create_file(root / "bin" / "busybox", b"\x7fELF")
    set_perms(root, 0o000)
    proc = run_cli(os.fsencode(root))
    assert proc.returncode == EXIT_BAD_INPUT
    assert proc.stdout == b""


def test_root_without_x_is_partial(tmp_path, set_perms):
    # Корень r-- читается, значит вход не кривой. Дальше как с любым каталогом r--
    # (правило 4.2): его файлы в списке, но не открываются, подкаталоги — permission_denied
    root = tmp_path / "rootfs"
    create_file(root / "bin" / "busybox", b"\x7fELF")
    create_file(root / "version", b"1.0")
    set_perms(root, 0o444)
    proc = run_cli(os.fsencode(root))
    assert proc.returncode == EXIT_PARTIAL
    document = json.loads(proc.stdout)
    VALIDATOR.validate(document)
    assert [(e["path"], e["code"]) for e in document["file_errors"]] == [
        ("bin", "permission_denied"),
        ("version", "permission_denied"),
    ]
    assert document["stats"] == {"files_seen": 1, "elf_files": 0, "files_with_errors": 2}


def test_dangling_root_symlink_exit_2(tmp_path):
    os.symlink(tmp_path / "nope", tmp_path / "rootfs")
    proc = run_cli(os.fsencode(tmp_path / "rootfs"))
    assert proc.returncode == EXIT_BAD_INPUT


def test_root_symlink_to_dir_is_followed(tmp_path, capfdbinary):
    create_file(tmp_path / "real" / "bin" / "busybox", b"\x7fELF")
    os.symlink("real", tmp_path / "rootfs")
    root = os.fsencode(tmp_path / "rootfs")
    code, out, _ = run_main(capfdbinary, root)
    assert code == EXIT_OK
    document = json.loads(out)
    assert document["stats"]["files_seen"] == 1
    assert document["input"]["path"] == os.fsdecode(root)  # как передали, ссылку не раскрываем


def test_check_root_accepts_dir(tmp_path):
    check_root(os.fsencode(tmp_path))


@pytest.mark.parametrize(
    ("make", "error"),
    [
        (lambda p: None, FileNotFoundError),
        (lambda p: p.write_bytes(b""), NotADirectoryError),
    ],
    ids=["missing", "file"],
)
def test_check_root_rejects(tmp_path, make, error):
    path = tmp_path / "rootfs"
    make(path)
    with pytest.raises(error):
        check_root(os.fsencode(path))


def test_root_breaking_during_scan_exit_2(tmp_path, monkeypatch, capfdbinary):
    # Корень прошёл проверку, но сломался посреди обхода: list_files бросает OSError
    def broken(root, signatures, l3_signatures):
        raise OSError(5, "Input/output error", root)

    monkeypatch.setattr(cli, "scan", broken)
    code, out, err = run_main(capfdbinary, os.fsencode(tmp_path))
    assert code == EXIT_BAD_INPUT
    assert out == b""
    assert b"Input/output error" in err


# --- аргументы: код 2


@pytest.mark.parametrize("args", [[], [b"a", b"b"]], ids=["none", "two"])
def test_wrong_number_of_args_exit_2(tmp_path, capfdbinary, args):
    code, out, err = run_main(capfdbinary, *args)
    assert code == EXIT_BAD_INPUT
    assert out == b""
    assert b"usage" in err


def test_no_args_process_exit_2():
    proc = run_cli()
    assert proc.returncode == EXIT_BAD_INPUT
    assert proc.stdout == b""


def test_empty_path_exit_2(capfdbinary):
    code, out, _ = run_main(capfdbinary, b"")
    assert code == EXIT_BAD_INPUT
    assert out == b""


# --- root (правило 4.7): код 2 до любого чтения


def test_running_as_root_exit_2(tmp_path, monkeypatch, capfdbinary):
    create_file(tmp_path / "a")
    monkeypatch.setattr(cli.os, "geteuid", lambda: 0)

    def must_not_scan(root):
        raise AssertionError("от root обход не запускается")

    monkeypatch.setattr(cli, "scan", must_not_scan)
    code, out, err = run_main(capfdbinary, os.fsencode(tmp_path))
    assert code == EXIT_BAD_INPUT
    assert out == b""
    assert b"root" in err


# --- внутренняя ошибка: код 3, stdout пуст


def test_internal_error_exit_3(tmp_path, monkeypatch, capfdbinary):
    def bug(root, result):
        raise KeyError("bug")

    monkeypatch.setattr(cli, "build", bug)
    monkeypatch.setattr(sys, "argv", ["binoriq-ref", os.fsdecode(tmp_path)])
    with pytest.raises(SystemExit) as exc:
        cli.run()
    out, err = capfdbinary.readouterr()
    assert exc.value.code == EXIT_INTERNAL_ERROR
    assert out == b""
    assert b"KeyError" in err


# --- путь не в UTF-8: доходит до ядра байтами и экранируется в input.path


@pytest.mark.skipif(sys.platform == "darwin", reason="APFS не даёт создать имя не в UTF-8")
def test_non_utf8_root_reaches_core_as_bytes(tmp_path):
    root = os.fsencode(tmp_path) + b"/fw\xff"
    os.mkdir(root)
    create_file(tmp_path / "fw\udcff" / "bin" / "busybox", b"\x7fELF")
    proc = run_cli(root)
    assert proc.returncode == EXIT_OK
    document = json.loads(proc.stdout)
    VALIDATOR.validate(document)
    assert document["input"]["path"].endswith("/fw\\xff")


def test_backslash_in_root_is_escaped(tmp_path):
    root = tmp_path / "fw\\rootfs"
    root.mkdir()
    proc = run_cli(os.fsencode(root))
    assert proc.returncode == EXIT_OK
    assert json.loads(proc.stdout)["input"]["path"].endswith("/fw\\x5crootfs")


@pytest.mark.skipif(sys.platform == "darwin", reason="RLIMIT_FSIZE и SIGXFSZ проверяются на Linux")
def test_stdout_write_failure_exit_3(tmp_path):
    # Песочница платформы ставит RLIMIT_FSIZE: если stdout — файл, запись падает с EFBIG.
    # Это должно быть кодом 3, а не 0 с пустым выводом и не 120 при выходе Python
    create_file(tmp_path / "rootfs" / "a")
    out = tmp_path / "out.json"

    def limit():
        resource.setrlimit(resource.RLIMIT_FSIZE, (0, 0))

    with open(out, "wb") as stdout:
        proc = subprocess.run(  # noqa: S603
            [sys.executable, "-m", "binoriq_ref", os.fsencode(tmp_path / "rootfs")],
            stdout=stdout,
            stderr=subprocess.PIPE,
            preexec_fn=limit,
            check=False,
        )
    assert proc.returncode == EXIT_INTERNAL_ERROR
    assert out.read_bytes() == b""
    assert b"File too large" in proc.stderr


# --- правило 6: подробности в stderr


def test_partial_writes_details_to_stderr(tmp_path, set_perms):
    root = tmp_path / "rootfs"
    create_file(root / "etc" / "secret" / "shadow")
    create_file(root / "lib" / "libz.so", b"\x7fELF")
    set_perms(root / "etc" / "secret", 0o000)
    set_perms(root / "lib" / "libz.so", 0o000)
    proc = run_cli(os.fsencode(root))
    assert proc.returncode == EXIT_PARTIAL
    denied = os.strerror(errno.EACCES)
    assert proc.stderr.decode("utf-8").splitlines() == [
        f"binoriq-ref: etc/secret: permission_denied: {denied}",
        f"binoriq-ref: lib/libz.so: permission_denied: {denied}",
    ]
    # по строке на запись file_errors и в том же порядке
    paths = [e["path"] for e in json.loads(proc.stdout)["file_errors"]]
    assert paths == ["etc/secret", "lib/libz.so"]


def test_details_do_not_change_stdout(tmp_path, set_perms):
    root = tmp_path / "rootfs"
    create_file(root / "d" / "x")
    set_perms(root / "d", 0o000)
    proc = run_cli(os.fsencode(root))
    assert proc.stdout == dump(build(os.fsencode(root), scan(os.fsencode(root))))


def test_name_with_newline_is_one_stderr_line(tmp_path, set_perms):
    # CWE-117: имя из прошивки не может подделать вторую строку лога
    root = tmp_path / "rootfs"
    create_file(root / "a\nERROR: fake" / "x")
    set_perms(root / "a\nERROR: fake", 0o000)
    proc = run_cli(os.fsencode(root))
    lines = proc.stderr.decode("utf-8").splitlines()
    assert len(lines) == 1
    assert lines[0].startswith("binoriq-ref: a\\x0aERROR: fake: permission_denied: ")


def test_broken_stderr_keeps_stdout_and_exit_code(tmp_path, set_perms):
    # stderr — канал, который никто не читает: запись в него падает (EPIPE)
    root = tmp_path / "rootfs"
    create_file(root / "d" / "x")
    set_perms(root / "d", 0o000)
    read_end, write_end = os.pipe()
    os.close(read_end)
    try:
        proc = subprocess.run(  # noqa: S603
            [sys.executable, "-m", "binoriq_ref", os.fsencode(root)],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=write_end,
            check=False,
        )
    finally:
        os.close(write_end)
    assert proc.returncode == EXIT_PARTIAL
    VALIDATOR.validate(json.loads(proc.stdout))


def test_bad_input_message_escapes_root(tmp_path):
    proc = run_cli(os.fsencode(tmp_path / "no\nsuch"))
    assert proc.returncode == EXIT_BAD_INPUT
    lines = proc.stderr.decode("utf-8").splitlines()
    assert len(lines) == 1
    assert "no\\x0asuch" in lines[0]
    assert lines[0].endswith(os.strerror(errno.ENOENT))


def test_broken_signatures_exit_3(tmp_path, monkeypatch, capfdbinary):
    # сигнатуры — часть ядра: если их нет, это внутренняя ошибка, а не кривой вход
    monkeypatch.setenv("BINORIQ_SIGNATURES_DIR", os.fsdecode(tmp_path / "nope"))
    code, out, err = run_main(capfdbinary, os.fsencode(tmp_path))
    assert code == 3
    assert out == b""
    assert err.startswith(b"binoriq-ref: cannot load signatures: ")
    assert err.count(b"\n") == 1
