"""Тесты L2: сигнатуры и поиск строк версий, правило 9 (rules.md).

Поиск сверяется с docs/output-schema/checks/l2_vectors.json: это общие
векторы для C++ и Python, ожидания в них записаны руками. Файлы signatures/
сверяются со своими примерами.
"""

import json
import os
import re

import pytest

from binoriq_ref import signatures as l2
from binoriq_ref.report import escape_truncated
from binoriq_ref.signatures import Signature, SignatureError, find, load

CHECKS = os.path.join(os.path.dirname(__file__), "..", "..", "docs", "output-schema", "checks")
with open(os.path.join(CHECKS, "l2_vectors.json"), encoding="utf-8") as f:
    VECTORS = json.load(f)


def unescape(text):
    """Правило 3 обратно: \\xNN — байт, остальное — UTF-8."""
    return re.sub(rb"\\x([0-9a-f]{2})", lambda m: bytes([int(m.group(1), 16)]), text.encode())


def compiled(items):
    return sorted(
        (Signature(s["id"], s["name"], "high", re.compile(s["pattern"].encode())) for s in items),
        key=lambda s: s.id,
    )


def as_vector(hit):
    match, truncated = escape_truncated(hit.match)
    result = {
        "signature_id": hit.signature.id,
        "version": hit.version,
        "offset": hit.offset,
        "match": match,
    }
    if truncated:
        result["match_truncated"] = True
    return result


@pytest.mark.parametrize("vector", VECTORS, ids=[v["name"] for v in VECTORS])
def test_vectors(vector):
    hits = find(bytes.fromhex(vector["input_hex"]), compiled(vector["signatures"]))
    assert [as_vector(h) for h in hits] == vector["hits"]


def test_match_is_the_file_from_offset():
    for vector in VECTORS:
        data = bytes.fromhex(vector["input_hex"])
        for hit in find(data, compiled(vector["signatures"])):
            assert data[hit.offset : hit.offset + len(hit.match)] == hit.match


# --- signatures/ в репозитории


def test_load_repository_signatures():
    signatures = load()
    assert [s.id for s in signatures] == sorted(s.id for s in signatures)
    assert len({s.id for s in signatures}) == len(signatures)
    assert {s.name for s in signatures} >= {"busybox", "dnsmasq", "openssl", "zlib"}
    assert all(s.confidence in ("high", "medium", "low") for s in signatures)


def repository_examples():
    for path in sorted(l2.DEFAULT_DIR.glob("*.json")):
        data = json.loads(path.read_text(encoding="utf-8"))
        for item in data["signatures"]:
            for example in item["examples"]:
                yield pytest.param(item["id"], example, id=f"{item['id']}-{example['version']}")


@pytest.mark.parametrize(("signature_id", "example"), list(repository_examples()))
def test_repository_examples(signature_id, example):
    """Каждый пример из файла находит ровно своя сигнатура, с его версией, в середине мусора."""
    data = b"\x00\xff" + unescape(example["match"]) + b"\xfe\x00"
    hits = find(data, load())
    assert [(h.signature.id, h.version, h.offset) for h in hits] == [
        (signature_id, example["version"], 2)
    ]


# --- загрузка


def write(directory, name, content):
    (directory / f"{name}.json").write_text(
        content if isinstance(content, str) else json.dumps(content), encoding="utf-8"
    )


def signature(id_="lib-version", pattern="lib ([0-9]+)", confidence="high"):
    return {"id": id_, "pattern": pattern, "confidence": confidence, "examples": []}


def test_load_sorted_by_id_across_files(tmp_path):
    write(tmp_path, "zz", {"name": "zz", "signatures": [signature("a-first", "zz ([0-9]+)")]})
    write(tmp_path, "aa", {"name": "aa", "signatures": [signature("b-second", "aa ([0-9]+)")]})
    assert [(s.id, s.name) for s in load(tmp_path)] == [("a-first", "zz"), ("b-second", "aa")]


def test_load_from_env(tmp_path, monkeypatch):
    write(tmp_path, "lib", {"name": "lib", "signatures": [signature()]})
    monkeypatch.setenv(l2.DIR_ENV, str(tmp_path))
    assert [s.id for s in load()] == ["lib-version"]


@pytest.mark.parametrize(
    ("files", "message"),
    [
        ({}, "нет ни одной сигнатуры"),
        ({"lib": "{"}, "JSONDecodeError"),
        ({"lib": {"name": "other", "signatures": [signature()]}}, "не как у файла"),
        ({"lib": {"name": "lib"}}, "KeyError"),
        ({"lib": {"name": "lib", "signatures": [signature(pattern="lib [0-9]+")]}}, "ровно одна"),
        (
            {"lib": {"name": "lib", "signatures": [signature(pattern="(lib) ([0-9]+)")]}},
            "ровно одна",
        ),
        ({"lib": {"name": "lib", "signatures": [signature(pattern="lib (")]}}, "error"),
        (
            {
                "a": {"name": "a", "signatures": [signature("same", "a ([0-9]+)")]},
                "b": {"name": "b", "signatures": [signature("same", "b ([0-9]+)")]},
            },
            "повторяются",
        ),
    ],
)
def test_load_errors(tmp_path, files, message):
    for name, content in files.items():
        write(tmp_path, name, content)
    with pytest.raises(SignatureError, match=message):
        load(tmp_path)


def test_load_missing_dir(tmp_path):
    with pytest.raises(SignatureError):
        load(tmp_path / "nope")
