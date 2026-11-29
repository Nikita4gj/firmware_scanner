"""Тесты L2: сигнатуры и поиск строк версий, правило 9 (rules.md).

Поиск сверяется с docs/output-schema/checks/l2_vectors.json: это общие
векторы для C++ и Python, ожидания в них записаны руками. Примеры сигнатур
из signatures/l2.json тоже лежат в векторах, отдельно от правил.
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


def anchor_bytes(text):
    """Якорь из JSON в байты: \\xNN — байт, \\\\ — обратная косая черта."""
    result = bytearray()
    position = 0
    while position < len(text):
        if text[position] == "\\" and text[position + 1] == "x":
            result.append(int(text[position + 2 : position + 4], 16))
            position += 4
        elif text[position] == "\\":
            result.append(0x5C)
            position += 2
        else:
            result += text[position].encode("ascii")
            position += 1
    return bytes(result)


def compiled(items):
    return sorted(
        (
            Signature(
                s["id"],
                s["component"],
                s.get("confidence", "high"),
                anchor_bytes(s["anchor"]),
                re.compile(s["pattern"].encode()),
            )
            for s in items
        ),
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


def test_anchor_absent_skips_signature():
    signature = Signature(
        "lib-version", "lib", "high", b"absent-anchor", re.compile(b"lib ([0-9]+)")
    )
    assert find(b"lib 1.0", [signature]) == []


# --- signatures/l2.json в репозитории


def test_load_repository_signatures():
    signatures = load()
    assert [s.id for s in signatures] == sorted(s.id for s in signatures)
    assert len({s.id for s in signatures}) == len(signatures)
    assert {s.component for s in signatures} >= {"busybox", "dnsmasq", "openssl", "zlib"}
    assert all(s.confidence in ("high", "medium", "low") for s in signatures)
    assert all(s.anchor for s in signatures)


def test_repository_anchors_are_in_vector_matches():
    anchors = {signature.id: signature.anchor for signature in load()}
    for vector in VECTORS:
        for hit in vector["hits"]:
            anchor = anchors.get(hit["signature_id"])
            if anchor is not None:
                assert anchor in unescape(hit["match"])


# --- загрузка


def write(directory, content):
    (directory / l2.FILE_NAME).write_text(
        content if isinstance(content, str) else json.dumps(content), encoding="utf-8"
    )


def rule(
    id_="lib-version",
    component="lib",
    anchor="lib ",
    pattern="lib ([0-9]+)",
    confidence="high",
):
    return {
        "id": id_,
        "component": component,
        "confidence": confidence,
        "anchor": anchor,
        "pattern": pattern,
    }


def document(signatures):
    return {"format_version": 2, "signatures": signatures}


def test_load_sorted_by_id(tmp_path):
    write(tmp_path, document([rule("b-second", "zz", "zz "), rule("a-first", "aa", "aa ")]))
    assert [(s.id, s.component) for s in load(tmp_path)] == [("a-first", "aa"), ("b-second", "zz")]


def test_load_from_env(tmp_path, monkeypatch):
    write(tmp_path, document([rule()]))
    monkeypatch.setenv(l2.DIR_ENV, str(tmp_path))
    assert [s.id for s in load()] == ["lib-version"]


@pytest.mark.parametrize(
    ("content", "message"),
    [
        ("{", "JSONDecodeError"),
        ({"signatures": []}, "ровно поля"),
        ({"format_version": 1, "signatures": [rule()]}, "format_version"),
        ({"format_version": 2, "signatures": []}, "непустой список"),
        ({"format_version": 2, "signatures": [{**rule(), "examples": []}]}, "ровно поля"),
        (document([rule(id_="UPPER")]), "плохой id"),
        (document([rule(component="UPPER")]), "component"),
        (document([rule(confidence="certain")]), "confidence"),
        (document([rule(anchor="")]), "непустая"),
        (document([rule(anchor="lib \\d")]), "обратная косая"),
        (document([rule(pattern="lib [0-9]+")]), "ровно одна"),
        (document([rule(pattern="(lib) ([0-9]+)")]), "ровно одна"),
        (document([rule(pattern="lib (")]), "error"),
        (document([rule("same"), rule("same", anchor="lib ")]), "повторяются"),
    ],
)
def test_load_errors(tmp_path, content, message):
    write(tmp_path, content)
    with pytest.raises(SignatureError, match=message):
        load(tmp_path)


def test_load_missing_file(tmp_path):
    with pytest.raises(SignatureError):
        load(tmp_path)
    with pytest.raises(SignatureError):
        load(tmp_path / "nope")
