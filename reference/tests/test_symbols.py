"""Тесты L3: чтение ELF и сопоставление с сигнатурами, правило 10 (rules.md).

Чтение сверяется с docs/output-schema/checks/elf_vectors.json, сопоставление —
с l3_vectors.json: это общие векторы для C++ и Python. Файлы signatures/l3/
сверяются со своими примерами.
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
            s["name"],
            s["confidence"],
            re.compile(s["pattern"].encode()),
            {abi: (r["min"], r["max"]) for abi, r in s["versions"].items()},
        )
        for s in vector["sonames"]
    ]
    symbol_sets = [
        SymbolSet(
            s["id"],
            s["name"],
            frozenset(name.encode() for name in s["symbols"]),
            tuple((c, s["min_match"][c]) for c in l3.CONFIDENCES if c in s["min_match"]),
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


# --- signatures/l3/ в репозитории


def test_load_repository_signatures():
    signatures = load()
    ids = [s.id for s in signatures.sonames]
    assert ids == sorted(ids)
    assert {s.name for s in signatures.sonames} >= {"openssl", "zlib", "mbedtls", "sqlite"}
    assert all(s.symbols for s in signatures.symbol_sets)


def repository_examples():
    for path in sorted((l3.signatures_dir() / l3.SUBDIR).glob("*.json")):
        data = json.loads(path.read_text(encoding="utf-8"))
        for item in data["sonames"]:
            for example in item["examples"]:
                yield pytest.param(item, example, id=f"{item['id']}-{example['abi']}")


@pytest.mark.parametrize(("item", "example"), list(repository_examples()))
def test_repository_soname_examples(item, example):
    """SONAME из примера находит его сигнатура, с диапазоном из versions, если он там есть."""
    dynamic = Dynamic(example["soname"].encode(), 7, frozenset())
    hits = [h for h in find(dynamic, load()) if h.signature_id == item["id"]]
    bounds = item["versions"].get(example["abi"])
    assert [(h.offset, h.version_range) for h in hits] == [
        (7, (bounds["min"], bounds["max"]) if bounds else None)
    ]


def test_repository_symbol_sets_find_themselves():
    """Набор, найденный целиком, даёт находку с наибольшей уверенностью из порогов."""
    signatures = load()
    for symbol_set in signatures.symbol_sets:
        hits = find(Dynamic(None, None, symbol_set.symbols), signatures)
        mine = [h for h in hits if h.signature_id == symbol_set.id]
        assert [h.confidence for h in mine] == [symbol_set.levels[0][0]]


# --- загрузка


def write(directory, name, content):
    (directory / "l3").mkdir(exist_ok=True)
    (directory / "l3" / f"{name}.json").write_text(
        content if isinstance(content, str) else json.dumps(content), encoding="utf-8"
    )


def soname(id_="lib-soname", pattern="lib\\.so\\.([0-9]+)", confidence="medium", versions=None):
    return {
        "id": id_,
        "pattern": pattern,
        "confidence": confidence,
        "versions": versions or {},
        "examples": [],
    }


def symbol_set(id_="lib-symbols", symbols=("a", "b"), min_match=None):
    return {"id": id_, "symbols": list(symbols), "min_match": min_match or {"low": 1}}


def test_load_sorted_by_id_across_files(tmp_path):
    write(tmp_path, "zz", {"name": "zz", "sonames": [soname("a-z")], "symbol_sets": []})
    write(tmp_path, "aa", {"name": "aa", "sonames": [soname("b-a")], "symbol_sets": [symbol_set()]})
    signatures = load(tmp_path)
    assert [(s.id, s.name) for s in signatures.sonames] == [("a-z", "zz"), ("b-a", "aa")]
    assert [(s.id, s.levels) for s in signatures.symbol_sets] == [("lib-symbols", (("low", 1),))]


def test_load_levels_from_high_to_low(tmp_path):
    item = symbol_set(symbols="abc", min_match={"low": 1, "high": 3, "medium": 2})
    write(tmp_path, "lib", {"name": "lib", "sonames": [], "symbol_sets": [item]})
    assert load(tmp_path).symbol_sets[0].levels == (("high", 3), ("medium", 2), ("low", 1))


def test_load_from_env(tmp_path, monkeypatch):
    write(tmp_path, "lib", {"name": "lib", "sonames": [soname()], "symbol_sets": []})
    monkeypatch.setenv(DIR_ENV, str(tmp_path))
    assert [s.id for s in load().sonames] == ["lib-soname"]


@pytest.mark.parametrize(
    ("files", "message"),
    [
        ({}, "нет ни одной сигнатуры"),
        ({"lib": "{"}, "JSONDecodeError"),
        ({"lib": {"name": "other", "sonames": [], "symbol_sets": []}}, "не как у файла"),
        ({"lib": {"name": "lib", "sonames": []}}, "KeyError"),
        ({"lib": {"name": "lib", "sonames": [soname(pattern="lib")], "symbol_sets": []}}, "одна"),
        (
            {"lib": {"name": "lib", "sonames": [soname(confidence="sure")], "symbol_sets": []}},
            "confidence",
        ),
        ({"lib": {"name": "lib", "sonames": [soname(pattern="(")], "symbol_sets": []}}, "error"),
        (
            {
                "lib": {
                    "name": "lib",
                    "sonames": [],
                    "symbol_sets": [symbol_set(min_match={"x": 1})],
                }
            },
            "min_match",
        ),
        (
            {
                "lib": {
                    "name": "lib",
                    "sonames": [],
                    "symbol_sets": [symbol_set(min_match={"low": 0})],
                }
            },
            "порог",
        ),
        (
            {
                "lib": {
                    "name": "lib",
                    "sonames": [],
                    "symbol_sets": [symbol_set(symbols=("a",), min_match={"low": 2})],
                }
            },
            "порог",
        ),
        (
            {
                "lib": {
                    "name": "lib",
                    "sonames": [],
                    "symbol_sets": [
                        symbol_set(symbols=("a", "b"), min_match={"medium": 1, "low": 1})
                    ],
                }
            },
            "не выше",
        ),
        (
            {
                "a": {"name": "a", "sonames": [soname("same")], "symbol_sets": []},
                "b": {"name": "b", "sonames": [], "symbol_sets": [symbol_set("same")]},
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
