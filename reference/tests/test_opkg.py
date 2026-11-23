"""Тесты L1: база opkg, правило 8 (rules.md).

Разбор сверяется с docs/output-schema/checks/opkg_vectors.json: это общие
векторы для C++ и Python, ожидания в них записаны руками.
"""

import json
import os
import random

import pytest
from helpers import create_file, needs_non_root

import binoriq_ref.files as files
import binoriq_ref.opkg as opkg
from binoriq_ref.opkg import (
    SIZE_LIMIT,
    TooLargeError,
    is_status,
    parse_status,
    read_status,
)
from binoriq_ref.report import escape_truncated

VECTORS_FILE = os.path.join(
    os.path.dirname(__file__), "..", "..", "docs", "output-schema", "checks", "opkg_vectors.json"
)
with open(VECTORS_FILE, encoding="utf-8") as f:
    VECTORS = json.load(f)

INSTALLED = b"Status: install ok installed\n"


def as_vector(package):
    """Пакет в том виде, в каком он в векторах: match уже по правилам 3 и 5."""
    match, truncated = escape_truncated(package.record)
    result = {
        "name": package.name,
        "version": package.version,
        "offset": package.offset,
        "match": match,
    }
    if truncated:
        result["match_truncated"] = True
    return result


@pytest.mark.parametrize("vector", VECTORS, ids=[v["name"] for v in VECTORS])
def test_vectors(vector):
    packages = parse_status(bytes.fromhex(vector["input_hex"]))
    assert [as_vector(p) for p in packages] == vector["packages"]


def test_vector_names_are_unique():
    names = [v["name"] for v in VECTORS]
    assert len(names) == len(set(names))


def test_record_is_the_file_from_offset():
    """record — байты файла с offset: по ним match однозначно ведёт в исходный файл."""
    for vector in VECTORS:
        data = bytes.fromhex(vector["input_hex"])
        for package in parse_status(data):
            assert data[package.offset : package.offset + len(package.record)] == package.record


def test_random_bytes_never_break_parser():
    """Файл чужой: на любых байтах разбор не падает, а всё найденное проходит правило 8.5."""
    rng = random.Random(8)
    alphabet = [
        b"Package: ",
        b"Version: ",
        b"Status: ",
        b"ABIVersion: ",
        b"install ok installed",
        b"\n",
        b"\n\n",
        b" ",
        b"-",
        b":",
        b"r1",
        b"a",
        b"1.0",
        b"\xff",
        b"\r",
    ]
    for _ in range(3000):
        data = b"".join(rng.choice(alphabet) for _ in range(rng.randrange(40)))
        for package in parse_status(data):
            assert package.name and package.version
            assert package.name == package.name.lower()
            assert "@" not in package.name
            assert data[package.offset : package.offset + len(package.record)] == package.record


@pytest.mark.parametrize(
    ("rel", "expected"),
    [
        (b"usr/lib/opkg/status", True),
        (b"squashfs-root/usr/lib/opkg/status", True),
        (b"_fw.bin.extract/0-1024.squashfs_v4_le_extract/usr/lib/opkg/status", True),
        (b"xusr/lib/opkg/status", False),  # не граница каталога
        (b"usr/lib/opkg/status.bak", False),
        (b"usr/lib/opkg/info/busybox.control", False),
        (b"var/lib/opkg/status", False),
        (b"status", False),
    ],
)
def test_is_status(rel, expected):
    assert is_status(rel) is expected


def test_read_status_whole_file(tmp_path):
    data = b"Package: a\nVersion: 1.0-1\n" + INSTALLED
    create_file(tmp_path / "status", data)
    assert read_status(os.fsencode(tmp_path / "status")) == data


def test_read_status_at_limit(tmp_path, monkeypatch):
    monkeypatch.setattr(opkg, "SIZE_LIMIT", 10)
    create_file(tmp_path / "status", b"x" * 10)
    assert read_status(os.fsencode(tmp_path / "status")) == b"x" * 10


def test_read_status_too_large(tmp_path):
    path = tmp_path / "status"
    create_file(path)
    os.truncate(path, SIZE_LIMIT + 1)  # разреженный файл: место на диске не тратится
    with pytest.raises(TooLargeError, match=f"size {SIZE_LIMIT + 1} bytes"):
        read_status(os.fsencode(path))


def test_read_status_too_large_is_not_read(tmp_path, monkeypatch):
    """Больше предела по fstat — до чтения дело не доходит."""
    path = tmp_path / "status"
    create_file(path)
    os.truncate(path, SIZE_LIMIT + 1)

    def no_read(fd, n):
        raise AssertionError("файл больше предела читать не нужно")

    monkeypatch.setattr(files.os, "read", no_read)
    with pytest.raises(TooLargeError):
        read_status(os.fsencode(path))


def test_read_status_grows_while_reading(tmp_path, monkeypatch):
    """fstat видел маленький файл, а прочиталось больше: предел проверяется и по факту."""
    monkeypatch.setattr(opkg, "SIZE_LIMIT", 10)
    create_file(tmp_path / "status", b"x" * 11)
    real_fstat = os.fstat

    def small_fstat(fd):
        st = real_fstat(fd)
        return os.stat_result((*st[:6], 5, *st[7:]))  # st_size — седьмое поле

    monkeypatch.setattr(files.os, "fstat", small_fstat)
    with pytest.raises(TooLargeError, match="size 11 bytes"):
        read_status(os.fsencode(tmp_path / "status"))


def test_read_status_does_not_follow_symlink(tmp_path):
    create_file(tmp_path / "real", b"Package: a\nVersion: 1.0-1\n" + INSTALLED)
    os.symlink("real", tmp_path / "status")
    with pytest.raises(OSError):
        read_status(os.fsencode(tmp_path / "status"))


@needs_non_root
def test_read_status_permission_denied(tmp_path, set_perms):
    create_file(tmp_path / "status", b"Package: a\n")
    set_perms(tmp_path / "status", 0o000)
    with pytest.raises(PermissionError):
        read_status(os.fsencode(tmp_path / "status"))
