"""Тесты L3: чтение ELF и сопоставление с сигнатурами, правило 10 (rules.md).

Чтение сверяется с docs/output-schema/checks/elf_vectors.json, сопоставление —
с l3_vectors.json: это общие векторы для C++ и Python. Примеры SONAME
из signatures/l3.json тоже лежат в векторах, отдельно от правил.
"""

import json
import os
import re

import pytest
from helpers import make_elf

from binoriq_ref import symbols as l3
from binoriq_ref.elf import Dynamic, read_dynamic
from binoriq_ref.report import l3_evidence
from binoriq_ref.signatures import DIR_ENV, SignatureError
from binoriq_ref.symbols import Signatures, SonameSignature, SymbolSet, find, load

CHECKS = os.path.join(os.path.dirname(__file__), "..", "..", "docs", "output-schema", "checks")


def vectors(name):
    with open(os.path.join(CHECKS, name), encoding="utf-8") as f:
        return json.load(f)


ELF_VECTORS = vectors("elf_vectors.json")
L3_VECTORS = vectors("l3_vectors.json")


def unescape(text):
    """Правило 3 обратно: \\xNN — байт, остальное — UTF-8."""
    return re.sub(rb"\\x([0-9a-f]{2})", lambda m: bytes([int(m.group(1), 16)]), text.encode())


# --- чтение ELF: правило 10.2


@pytest.mark.parametrize("vector", ELF_VECTORS, ids=[v["name"] for v in ELF_VECTORS])
def test_elf_vectors(vector):
    dynamic = read_dynamic(bytes.fromhex(vector["input_hex"]))
    expected = vector["dynamic"]
    if expected is None:
        assert dynamic is None
        return
    assert dynamic == Dynamic(
        bytes.fromhex(expected["soname_hex"]) if expected["soname_hex"] else None,
        expected["soname_offset"],
        frozenset(bytes.fromhex(name) for name in expected["exports_hex"]),
    )


def test_soname_offset_points_at_soname():
    elf = make_elf(b"libz.so.1", [b"deflate"], bits=32, big=True, sections=False)
    dynamic = read_dynamic(elf.data)
    assert dynamic.soname_offset == elf.soname_offset
    assert elf.data[dynamic.soname_offset :].startswith(b"libz.so.1\0")


def test_imports_are_not_exports():
    dynamic = read_dynamic(make_elf(None, [b"mine"], [b"malloc"]).data)
    assert dynamic.exports == frozenset({b"mine"})


# --- сопоставление: правило 10.4


def compiled(vector):
    sonames = [
        SonameSignature(
            s["id"],
            s["component"],
            s["confidence"],
            re.compile(s["pattern"].encode()),
            {abi: (r["min"], r["max"]) for abi, r in s["versions"].items()},
        )
        for s in vector["sonames"]
    ]
    symbol_sets = [
        SymbolSet(
            s["id"],
            s["component"],
            frozenset(name.encode() for name in s["symbols"]),
            tuple(
                (c, s["confidence_thresholds"][c])
                for c in l3.CONFIDENCES
                if c in s["confidence_thresholds"]
            ),
        )
        for s in vector["symbol_sets"]
    ]
    return Signatures(sorted(sonames, key=lambda s: s.id), sorted(symbol_sets, key=lambda s: s.id))


def as_vector(hit):
    evidence = l3_evidence(b"lib/x.so", hit)
    del evidence["path"], evidence["layer"]
    bounds = hit.version_range
    return {
        "name": hit.name,
        "confidence": hit.confidence,
        "version_range": {"min": bounds[0], "max": bounds[1]} if bounds else None,
        **evidence,
    }


@pytest.mark.parametrize("vector", L3_VECTORS, ids=[v["name"] for v in L3_VECTORS])
def test_l3_vectors(vector):
    soname = unescape(vector["soname"]) if vector["soname"] is not None else None
    dynamic = Dynamic(soname, vector["soname_offset"], frozenset(map(unescape, vector["exports"])))
    assert [as_vector(h) for h in find(dynamic, compiled(vector))] == vector["hits"]


# --- signatures/l3.json в репозитории


def test_load_repository_signatures():
    signatures = load()
    ids = [s.id for s in signatures.sonames]
    assert ids == sorted(ids)
    assert {s.component for s in signatures.sonames} >= {"openssl", "zlib", "mbedtls", "sqlite"}
    assert all(s.symbols for s in signatures.symbol_sets)


def test_repository_symbol_sets_find_themselves():
    """Набор, найденный целиком, даёт находку с наибольшей уверенностью из порогов."""
    signatures = load()
    for symbol_set in signatures.symbol_sets:
        hits = find(Dynamic(None, None, symbol_set.symbols), signatures)
        mine = [h for h in hits if h.signature_id == symbol_set.id]
        assert [h.confidence for h in mine] == [symbol_set.levels[0][0]]


# --- загрузка


def write(directory, content):
    (directory / l3.FILE_NAME).write_text(
        content if isinstance(content, str) else json.dumps(content), encoding="utf-8"
    )


def soname(id_="lib-soname", pattern=r"lib\.so\.([0-9]+)", confidence="medium", versions=None):
    return {
        "id": id_,
        "pattern": pattern,
        "confidence": confidence,
        "versions": versions or {},
    }


def symbol_set(id_="lib-symbols", symbols=("a", "b"), confidence_thresholds=None):
    return {
        "id": id_,
        "symbols": list(symbols),
        "confidence_thresholds": confidence_thresholds or {"low": 1},
    }


def library(component="lib", sonames=(), symbol_sets=()):
    return {
        "component": component,
        "sonames": list(sonames),
        "symbol_sets": list(symbol_sets),
    }


def document(libraries):
    return {"format_version": 2, "libraries": libraries}


def test_load_sorted_by_id(tmp_path):
    write(
        tmp_path,
        document(
            [
                library("zz", [soname("a-z")]),
                library("aa", [soname("b-a")], [symbol_set()]),
            ]
        ),
    )
    signatures = load(tmp_path)
    assert [(s.id, s.component) for s in signatures.sonames] == [("a-z", "zz"), ("b-a", "aa")]
    assert [(s.id, s.levels) for s in signatures.symbol_sets] == [("lib-symbols", (("low", 1),))]


def test_load_levels_from_high_to_low(tmp_path):
    item = symbol_set(symbols="abc", confidence_thresholds={"low": 1, "high": 3, "medium": 2})
    write(tmp_path, document([library(symbol_sets=[item])]))
    assert load(tmp_path).symbol_sets[0].levels == (("high", 3), ("medium", 2), ("low", 1))


def test_load_from_env(tmp_path, monkeypatch):
    write(tmp_path, document([library(sonames=[soname()])]))
    monkeypatch.setenv(DIR_ENV, str(tmp_path))
    assert [s.id for s in load().sonames] == ["lib-soname"]


@pytest.mark.parametrize(
    ("content", "message"),
    [
        ("{", "JSONDecodeError"),
        ({"libraries": []}, "ровно поля"),
        ({"format_version": 1, "libraries": [library(sonames=[soname()])]}, "format_version"),
        ({"format_version": 2, "libraries": []}, "непустой список"),
        (document([{"component": "lib", "sonames": []}]), "ровно поля"),
        (document([library()]), "хотя бы один"),
        (document([library("UPPER", [soname()])]), "component"),
        (document([library(sonames=[soname(pattern="lib")])]), "одна"),
        (document([library(sonames=[soname(confidence="sure")])]), "confidence"),
        (document([library(sonames=[soname(pattern="(")])]), "error"),
        (
            document([library(symbol_sets=[{**symbol_set(), "min_match": {"low": 1}}])]),
            "ровно поля",
        ),
        (
            document([library(symbol_sets=[symbol_set(confidence_thresholds={"x": 1})])]),
            "confidence_thresholds",
        ),
        (
            document([library(symbol_sets=[symbol_set(confidence_thresholds={"low": 0})])]),
            "порог",
        ),
        (
            document(
                [
                    library(
                        symbol_sets=[symbol_set(symbols=("a",), confidence_thresholds={"low": 2})]
                    )
                ]
            ),
            "порог",
        ),
        (
            document(
                [
                    library(
                        symbol_sets=[
                            symbol_set(
                                symbols=("a", "b"),
                                confidence_thresholds={"medium": 1, "low": 1},
                            )
                        ]
                    )
                ]
            ),
            "не выше",
        ),
        (
            document(
                [library(sonames=[soname("same")]), library(symbol_sets=[symbol_set("same")])]
            ),
            "повторяются",
        ),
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
