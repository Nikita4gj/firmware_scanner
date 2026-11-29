"""Тесты слоя вывода. Каждый тест — один пункт правил 1, 2, 3, 5 и 6 (rules.md).

Функции правил сверяются с docs/output-schema/checks/rules.py, где правила
записаны кодом, а готовые документы — с docs/output-schema/schema.json.
"""

import importlib.util
import json
import os
import random
import re

import jsonschema
import pytest
from helpers import create_file, make_elf, needs_non_root

import binoriq_ref.opkg as opkg
from binoriq_ref import report
from binoriq_ref import symbols as l3
from binoriq_ref.opkg import Package
from binoriq_ref.report import (
    MESSAGES,
    build,
    components,
    dump,
    error_details,
    escape,
    escape_truncated,
    evidence_key,
    file_errors,
    symbol_set_match,
)
from binoriq_ref.scan import scan
from binoriq_ref.signatures import Hit, Signature
from binoriq_ref.walk import WalkError

OUTPUT_SCHEMA = os.path.join(os.path.dirname(__file__), "..", "..", "docs", "output-schema")


def load_json(*parts):
    with open(os.path.join(OUTPUT_SCHEMA, *parts), encoding="utf-8") as f:
        return json.load(f)


def load_rules():
    spec = importlib.util.spec_from_file_location(
        "rules", os.path.join(OUTPUT_SCHEMA, "checks", "rules.py")
    )
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


rules = load_rules()
VALIDATOR = jsonschema.Draft202012Validator(load_json("schema.json"))
VECTORS = load_json("checks", "escape_vectors.json")

# Куски, из которых собираются случайные строки: всё, на чём правило 3 может ошибиться
PIECES = [
    b"a", b"Z", b"/", b".", b"-", b" ", b"\\", b"\\x", b"ff",
    "ж".encode(), "😀".encode(), "\u0085".encode(), "\u2028".encode(), "\u2029".encode(),
    "\u0080".encode(), "\u00a0".encode(), "\ufeff".encode(),
    b"\x00", b"\t", b"\n", b"\r", b"\x1b", b"\x7f",
    b"\xff", b"\xfe", b"\x80", b"\xc0\xaf", b"\xe2\x82", b"\xed\xa0\x80", b"\xf4\x90\x80\x80",
]  # fmt: skip


def random_inputs(count, max_pieces, seed):
    rng = random.Random(seed)
    for _ in range(count):
        yield b"".join(rng.choice(PIECES) for _ in range(rng.randint(0, max_pieces)))


def output(root):
    return build(root, scan(root))


# --- правило 3: экранирование


@pytest.mark.parametrize("vector", VECTORS, ids=[v["name"] for v in VECTORS])
def test_escape_vectors(vector):
    assert escape(bytes.fromhex(vector["input_hex"])) == vector["expected"]


def test_escape_matches_rules_on_random_bytes():
    for raw in random_inputs(20_000, 12, seed=1):
        assert escape(raw) == rules.escape(raw), raw


def test_escape_is_reversible():
    # по готовой строке однозначно восстанавливаются исходные байты
    for raw in random_inputs(20_000, 12, seed=2):
        assert rules.unescape(escape(raw)) == raw, raw


def test_escaped_string_has_no_line_breaks():
    # имя с переводом строки не должно подделать строку в логе (CWE-117)
    for raw in random_inputs(20_000, 12, seed=3):
        assert len(escape(raw).splitlines()) <= 1, raw


# --- правило 5: match


@pytest.mark.parametrize(
    ("raw", "length", "cut"),
    [
        (b"a" * 512, 512, False),
        (b"a" * 513, 512, True),
        (b"a" * 511 + b"\xff", 511, True),  # \xff (4 символа) не влез целиком
        (b"a" * 508 + b"\xff", 512, False),
        ("ж".encode() * 600, 512, True),  # считаются символы, а не байты
        (b"a" * 505 + "\u2028".encode(), 505, True),  # разделитель строк — одна единица в 12
    ],
)
def test_escape_truncated_cuts_by_whole_units(raw, length, cut):
    text, truncated = escape_truncated(raw)
    assert (len(text), truncated) == (length, cut)


def test_escape_truncated_matches_rules_on_random_bytes():
    for raw in random_inputs(5_000, 400, seed=4):
        assert escape_truncated(raw) == rules.escape_truncated(raw), raw


def test_truncated_match_is_501_to_512_and_a_prefix():
    for raw in random_inputs(5_000, 400, seed=5):
        text, truncated = escape_truncated(raw)
        if truncated:
            assert 501 <= len(text) <= 512
            assert escape(raw).startswith(text)
        else:
            assert text == escape(raw)


def test_symbol_set_unique_sorted_joined():
    names = [b"png_set_IHDR", b"png_read_info", b"png_create_read_struct", b"png_read_info"]
    assert symbol_set_match(names) == ("png_create_read_struct\npng_read_info\npng_set_IHDR", False)


def test_symbol_set_sorted_by_escaped_names():
    # сырой 0xFF больше "a", а готовый "\xff" меньше: "\" (0x5C) < "a" (0x61)
    assert symbol_set_match([b"a", b"\xff"]) == ("\\xff\na", False)


def test_symbol_set_keeps_whole_names_only():
    assert symbol_set_match([b"a" * 300, b"b" * 300]) == ("a" * 300, True)


def test_symbol_set_cuts_first_name_if_it_does_not_fit():
    assert symbol_set_match([b"b", b"a" * 600]) == ("a" * 512, True)


def test_symbol_set_skips_empty_names():
    assert symbol_set_match([b"lib2.so", b"", b"lib1.so"]) == ("lib1.so\nlib2.so", False)
    assert symbol_set_match([b"", b""]) == ("", False)


def test_symbol_set_matches_rules_on_random_names():
    rng = random.Random(6)
    for _ in range(2_000):
        names = list(random_inputs(rng.randint(1, 30), 40, seed=rng.random()))
        assert symbol_set_match(names) == rules.symbol_set_match(names), names


# --- правило 2: порядок


def evidence(**fields):
    base = {"layer": "L2", "kind": "version_string", "path": "p", "offset": 0, "match": "m"}
    return base | fields


def test_evidence_order():
    expected = [
        evidence(layer="L1"),  # самое надёжное первым
        evidence(offset=None),  # null раньше любого числа
        evidence(offset=5120),
        evidence(offset=106784),  # числа как числа, а не как строки
        evidence(offset=106784, signature_id="openssl-1"),  # нет signature_id — раньше
        evidence(offset=106784, signature_id="openssl-1", match_truncated=True),
        evidence(path="q"),
    ]
    shuffled = expected[::-1]
    assert sorted(shuffled, key=evidence_key) == expected


def test_evidence_key_matches_rules():
    items = [
        evidence(layer=layer, offset=offset, **extra)
        for layer in ("L1", "L3")
        for offset in (None, 0, 9, 10)
        for extra in ({}, {"signature_id": "s"}, {"match_truncated": True})
    ]
    assert [evidence_key(e) for e in items] == [rules.evidence_key(e) for e in items]


def test_file_errors_sorted_by_escaped_path():
    errors = [WalkError(b"a", "read_failed"), WalkError(b"\xff", "read_failed")]
    assert [e["path"] for e in file_errors(errors)] == ["\\xff", "a"]


def test_file_errors_same_path_sorted_by_code():
    # все шесть code на одном пути: порядок не может сложиться случайно
    errors = [WalkError(b"x", code) for code in reversed(sorted(MESSAGES))]
    assert [e["code"] for e in file_errors(errors)] == sorted(MESSAGES)


def test_file_errors_duplicates_collapse():
    errors = [WalkError(b"x", "read_failed"), WalkError(b"x", "read_failed")]
    assert file_errors(errors) == [
        {"path": "x", "code": "read_failed", "message": "cannot read file"}
    ]


def test_file_errors_order_matches_rules():
    errors = [WalkError(raw or b"x", "read_failed") for raw in random_inputs(500, 6, seed=7)]
    result = file_errors(errors)
    assert result == sorted(result, key=rules.file_error_key)


# --- правило 6: message


@pytest.mark.parametrize("code", sorted(MESSAGES))
def test_file_error_message_is_fixed_by_code(code):
    assert file_errors([WalkError(b"x", code)])[0]["message"] == rules.MESSAGES[code]


def test_messages_and_limit_match_rules():
    assert MESSAGES == rules.MESSAGES
    assert report.MATCH_LIMIT == rules.MATCH_LIMIT


# --- правило 6: подробности для stderr


def test_details_line_per_file_error():
    errors = [WalkError(b"etc/secret", "permission_denied", "Permission denied")]
    assert error_details(errors) == ["etc/secret: permission_denied: Permission denied"]


def test_details_match_file_errors_one_to_one():
    # те же записи в том же порядке, что file_errors, на случайных путях и всех code
    rng = random.Random(11)
    codes = sorted(MESSAGES)
    errors = [
        WalkError(raw or b"x", rng.choice(codes), rng.choice(["", "I/O error", "a\nb"]))
        for raw in random_inputs(500, 6, seed=11)
    ]
    lines = error_details(errors)
    expected = file_errors(errors)
    assert len(lines) == len(expected)
    for line, entry in zip(lines, expected, strict=True):
        assert line.startswith(f"{entry['path']}: {entry['code']}")


def test_details_are_one_line_and_utf8():
    # имя с переводом строки и байтом не из UTF-8, текст ОС с управляющими символами
    errors = [WalkError(b"a\nERROR: fake\xff", "read_failed", "bad\r\ntext\udcff")]
    [line] = error_details(errors)
    assert line == "a\\x0aERROR: fake\\xff: read_failed: bad\\x0d\\x0atext\\xff"
    assert line.splitlines() == [line]
    line.encode("utf-8")  # без суррогатов: кодируется строго


def test_details_without_os_text():
    assert error_details([WalkError(b"d", "read_failed")]) == ["d: read_failed"]


def test_details_duplicates_collapse_with_sorted_texts():
    errors = [
        WalkError(b"d", "read_failed", "b"),
        WalkError(b"d", "read_failed", "a"),
        WalkError(b"d", "read_failed", "b"),
        WalkError(b"d", "read_failed"),
    ]
    assert error_details(errors) == ["d: read_failed: a; b"]


# --- правило 1: запись JSON


def test_dump_is_compact_sorted_and_ends_with_newline():
    assert dump({"b": [1, {"d": 2, "c": None}], "a": True}) == (
        b'{"a":true,"b":[1,{"c":null,"d":2}]}\n'
    )


def test_dump_keeps_non_ascii_and_doubles_backslash():
    # кириллица как есть, а не \u0436; обратный слэш после escape удваивает JSON
    assert dump({"path": escape("ж\\".encode())}) == '{"path":"ж\\\\x5c"}\n'.encode()


def test_dump_matches_rules():
    document = load_json("examples", "partial.json")
    assert dump(document) == rules.dump(document)


# --- документ целиком


def test_empty_tree_document(tmp_path):
    root = os.fsencode(tmp_path)
    assert dump(output(root)) == (
        b'{"components":[],"file_errors":[],"input":{"path":"' + root + b'"},'
        b'"scanner":{"name":"binoriq","version":"0.1.0"},"schema_version":"0.2.1",'
        b'"stats":{"elf_files":0,"files_seen":0,"files_with_errors":0},"status":"ok"}\n'
    )


def test_ok_tree_matches_schema(tmp_path):
    create_file(tmp_path / "bin" / "busybox", b"\x7fELF\x02")
    create_file(tmp_path / "etc" / "banner", b"OpenWrt")
    document = output(os.fsencode(tmp_path))
    VALIDATOR.validate(document)
    assert document["status"] == "ok"
    assert document["stats"] == {"files_seen": 2, "elf_files": 1, "files_with_errors": 0}


@needs_non_root
def test_errors_give_partial_and_match_schema(tmp_path, set_perms):
    create_file(tmp_path / "bin" / "busybox", b"\x7fELF")
    create_file(tmp_path / "etc" / "secret" / "shadow")
    create_file(tmp_path / "lib" / "libz.so", b"\x7fELF")
    set_perms(tmp_path / "etc" / "secret", 0o000)
    set_perms(tmp_path / "lib" / "libz.so", 0o000)
    document = output(os.fsencode(tmp_path))
    VALIDATOR.validate(document)
    assert document["status"] == "partial"
    assert document["file_errors"] == [
        {"path": "etc/secret", "code": "permission_denied", "message": "permission denied"},
        {"path": "lib/libz.so", "code": "permission_denied", "message": "permission denied"},
    ]
    assert document["stats"] == {"files_seen": 2, "elf_files": 1, "files_with_errors": 2}


@needs_non_root
def test_unusual_name_in_error_is_escaped(tmp_path, set_perms):
    create_file(tmp_path / "a\nERROR: b" / "x")
    set_perms(tmp_path / "a\nERROR: b", 0o000)
    document = output(os.fsencode(tmp_path))
    VALIDATOR.validate(document)
    assert [e["path"] for e in document["file_errors"]] == ["a\\x0aERROR: b"]


def test_input_path_as_given(tmp_path):
    # без нормализации: завершающий слэш остаётся
    root = os.fsencode(tmp_path) + b"/"
    assert output(root)["input"]["path"] == os.fsdecode(root)


def test_input_path_is_escaped(tmp_path):
    (tmp_path / "fw\\rootfs").mkdir()
    root = os.fsencode(tmp_path / "fw\\rootfs")
    document = output(root)
    VALIDATOR.validate(document)
    assert document["input"]["path"].endswith("/fw\\x5crootfs")


# --- правило 8: компоненты из базы opkg

INSTALLED = b"Status: install ok installed\n"


def opkg_package(name, version, offset=0, record=None):
    return Package(
        name, version, offset, record or f"Package: {name}\nVersion: {version}-1".encode()
    )


def test_component_from_record_like_ok_json():
    # то же доказательство, что в examples/ok.json, только без L2
    record = b"Package: dnsmasq\nVersion: 2.80-16"
    [component] = components([(b"usr/lib/opkg/status", Package("dnsmasq", "2.80", 5120, record))])
    example = next(
        c for c in load_json("examples", "ok.json")["components"] if c["name"] == "dnsmasq"
    )
    assert component["evidence"] == [e for e in example["evidence"] if e["layer"] == "L1"]
    assert component == {
        "id": "dnsmasq@2.80",
        "name": "dnsmasq",
        "version": "2.80",
        "version_range": None,
        "layer": "L1",
        "confidence": "high",
        "evidence": component["evidence"],
    }


def test_same_id_merges_evidence_in_rule_2_order():
    found = [
        (b"z/usr/lib/opkg/status", opkg_package("a", "1.0")),
        (b"usr/lib/opkg/status", opkg_package("a", "1.0", 100)),
        (b"usr/lib/opkg/status", opkg_package("a", "1.0", 7)),
        (b"usr/lib/opkg/status", opkg_package("a", "1.0", 7)),  # одинаковые склеиваются
    ]
    [component] = components(found)
    assert [(e["path"], e["offset"]) for e in component["evidence"]] == [
        ("usr/lib/opkg/status", 7),
        ("usr/lib/opkg/status", 100),
        ("z/usr/lib/opkg/status", 0),
    ]


def test_two_versions_are_two_components_sorted_by_id():
    found = [
        (b"usr/lib/opkg/status", opkg_package("openssl", "3.0.13")),
        (b"usr/lib/opkg/status", opkg_package("openssl", "1.1.1k")),
        (b"usr/lib/opkg/status", opkg_package("busybox", "1.36.1")),
    ]
    assert [c["id"] for c in components(found)] == [
        "busybox@1.36.1",
        "openssl@1.1.1k",
        "openssl@3.0.13",
    ]


def test_long_record_is_truncated():
    record = b"Package: a\nDescription: " + b"\xff" * 600 + b"\nVersion: 1.0-1"
    [component] = components([(b"usr/lib/opkg/status", opkg_package("a", "1.0", 0, record))])
    [evidence] = component["evidence"]
    assert evidence["match_truncated"] is True
    assert 501 <= len(evidence["match"]) <= 512


def test_status_path_is_escaped():
    [component] = components([(b"fw\xff/usr/lib/opkg/status", opkg_package("a", "1.0"))])
    assert component["evidence"][0]["path"] == "fw\\xff/usr/lib/opkg/status"


def test_opkg_tree_matches_schema(tmp_path):
    status = (
        b"Package: libubus20250102\nABIVersion: 20250102\nVersion: 2025.10.17~60e04048-r1\n"
        + INSTALLED
        + b"\n\n\nPackage: busybox\nVersion: 1.36.1-r2\nStatus: install hold installed\n"
        + b"\nPackage: gone\nVersion: 1.0-1\nStatus: deinstall ok not-installed\n"
    )
    create_file(tmp_path / "rootfs" / "usr" / "lib" / "opkg" / "status", status)
    create_file(tmp_path / "rootfs" / "bin" / "busybox", b"\x7fELF")
    document = output(os.fsencode(tmp_path))
    VALIDATOR.validate(document)
    for component in document["components"]:
        assert component["evidence"] == sorted(component["evidence"], key=rules.evidence_key)
    assert document["status"] == "ok"
    assert [c["id"] for c in document["components"]] == [
        "busybox@1.36.1",
        "libubus@2025.10.17~60e04048",
    ]
    assert document["components"][0]["evidence"] == [
        {
            "layer": "L1",
            "kind": "opkg_record",
            "path": "rootfs/usr/lib/opkg/status",
            "offset": 110,
            "match": "Package: busybox\\x0aVersion: 1.36.1-r2",
        }
    ]


def test_too_large_status_gives_partial(tmp_path, monkeypatch):
    monkeypatch.setattr(opkg, "SIZE_LIMIT", 10)
    create_file(
        tmp_path / "usr" / "lib" / "opkg" / "status", b"Package: a\nVersion: 1-1\n" + INSTALLED
    )
    document = output(os.fsencode(tmp_path))
    VALIDATOR.validate(document)
    assert document["status"] == "partial"
    assert document["components"] == []
    assert document["file_errors"] == [
        {"path": "usr/lib/opkg/status", "code": "too_large", "message": "file is too large"}
    ]


# --- правило 9: компоненты из L2 и слияние с L1


def l2_hit(name, version, offset=0, confidence="high", signature_id=None, match=None):
    signature = Signature(
        signature_id or f"{name}-version", name, confidence, b"", re.compile(b"(x)")
    )
    return Hit(signature, version, offset, match or f"{name} {version}".encode())


def test_l2_component():
    [component] = components([], [(b"usr/lib/libssl.so.1.1", l2_hit("openssl", "1.1.1k", 238880))])
    assert component == {
        "id": "openssl@1.1.1k",
        "name": "openssl",
        "version": "1.1.1k",
        "version_range": None,
        "layer": "L2",
        "confidence": "high",
        "evidence": [
            {
                "layer": "L2",
                "kind": "version_string",
                "path": "usr/lib/libssl.so.1.1",
                "offset": 238880,
                "match": "openssl 1.1.1k",
                "signature_id": "openssl-version",
            }
        ],
    }


def test_l1_and_l2_merge_like_ok_json():
    """dnsmasq из ok.json: доказательства L1 и L2 в одном компоненте, слой L1."""
    record = b"Package: dnsmasq\nVersion: 2.80-16"
    hit = l2_hit("dnsmasq", "2.80", 106784, signature_id="dnsmasq-version", match=b"dnsmasq-2.80")
    [component] = components(
        [(b"usr/lib/opkg/status", Package("dnsmasq", "2.80", 5120, record))],
        [(b"usr/sbin/dnsmasq", hit)],
    )
    example = next(
        c for c in load_json("examples", "ok.json")["components"] if c["name"] == "dnsmasq"
    )
    assert component["evidence"] == example["evidence"]
    assert (component["layer"], component["confidence"]) == ("L1", "high")


@pytest.mark.parametrize(
    ("confidences", "expected"),
    [
        (["low"], "low"),
        (["medium", "low"], "medium"),
        (["low", "high", "medium"], "high"),
    ],
)
def test_confidence_is_highest(confidences, expected):
    hits = [
        (b"f", l2_hit("lib", "1.0", offset, conf, signature_id=f"s{offset}"))
        for offset, conf in enumerate(confidences)
    ]
    [component] = components([], hits)
    assert component["confidence"] == expected


def test_l1_raises_l2_confidence():
    found = [(b"usr/lib/opkg/status", opkg_package("hostapd", "2.10"))]
    [component] = components(found, [(b"usr/sbin/hostapd", l2_hit("hostapd", "2.10", 0, "medium"))])
    assert component["confidence"] == "high"


def test_l2_match_is_escaped_and_truncated():
    hit = l2_hit("lib", "1.0", match=b"\x00" * 200)
    [evidence] = components([], [(b"f", hit)])[0]["evidence"]
    assert evidence["match"] == "\\x00" * 128
    assert evidence["match_truncated"] is True


def test_busybox_tree_matches_schema(tmp_path):
    create_file(
        tmp_path / "bin" / "busybox",
        b"\x7fELF\x00BusyBox v1.36.1 (2024)\x00crond (busybox 1.36.1) started",
    )
    create_file(
        tmp_path / "usr" / "lib" / "opkg" / "status",
        b"Package: busybox\nVersion: 1.36.1-r2\n" + INSTALLED,
    )
    document = output(os.fsencode(tmp_path))
    VALIDATOR.validate(document)
    [component] = document["components"]
    assert component["id"] == "busybox@1.36.1"
    assert component["layer"] == "L1"
    assert [(e["layer"], e["path"], e.get("signature_id")) for e in component["evidence"]] == [
        ("L1", "usr/lib/opkg/status", None),
        ("L2", "bin/busybox", "busybox-banner"),
        ("L2", "bin/busybox", "busybox-crond"),
    ]


# --- правило 10: компоненты из L3 и к чему они идут


def soname_hit(name, soname, offset=100, version_range=None, confidence="medium"):
    return l3.Hit(f"{name}-soname", name, "soname", confidence, version_range, offset, soname, ())


def symbols_hit(name, symbols, confidence="low"):
    return l3.Hit(
        f"{name}-symbols", name, "symbol_set", confidence, None, None, b"", tuple(symbols)
    )


def test_l3_soname_with_range():
    found = [
        (
            b"usr/lib/libssl.so.1.1",
            soname_hit("openssl", b"libssl.so.1.1", 177, ("1.1.0", "1.1.1w")),
        )
    ]
    [component] = components([], [], found)
    assert component == {
        "id": "openssl@1.1.0..1.1.1w",
        "name": "openssl",
        "version": None,
        "version_range": {"min": "1.1.0", "max": "1.1.1w"},
        "layer": "L3",
        "confidence": "medium",
        "evidence": [
            {
                "layer": "L3",
                "kind": "soname",
                "path": "usr/lib/libssl.so.1.1",
                "offset": 177,
                "match": "libssl.so.1.1",
                "signature_id": "openssl-soname",
            }
        ],
    }


def test_l3_without_version_is_unknown_and_merges_in_one_file():
    path = b"usr/lib/libz.so.1"
    found = [
        (path, soname_hit("zlib", b"libz.so.1")),
        (path, symbols_hit("zlib", [b"inflate", b"crc32"])),
    ]
    [component] = components([], [], found)
    assert (component["id"], component["version"], component["version_range"]) == (
        "zlib@?",
        None,
        None,
    )
    # offset null раньше любого числа (правило 2)
    assert [(e["kind"], e["offset"], e["match"]) for e in component["evidence"]] == [
        ("symbol_set", None, "crc32\ninflate"),
        ("soname", 100, "libz.so.1"),
    ]
    assert component["confidence"] == "medium"


def test_l3_symbols_go_to_soname_range_of_same_file():
    path = b"lib/libssl.so.1.1"
    found = [
        (path, symbols_hit("openssl", [b"SSL_new"])),
        (path, soname_hit("openssl", b"libssl.so.1.1", 9, ("1.1.0", "1.1.1w"))),
    ]
    [component] = components([], [], found)
    assert component["id"] == "openssl@1.1.0..1.1.1w"
    assert [e["kind"] for e in component["evidence"]] == ["symbol_set", "soname"]


def test_l3_confirms_l2_version_of_same_file():
    """Правило 10.6: L2 нашёл версию в том же файле — L3 идёт в его компонент, диапазон не нужен."""
    path = b"usr/lib/libcrypto.so.1.1"
    hits = [(path, l2_hit("openssl", "1.1.1k", 5000, "high"))]
    found = [(path, soname_hit("openssl", b"libcrypto.so.1.1", 9, ("1.1.0", "1.1.1w")))]
    [component] = components([], hits, found)
    assert (component["id"], component["layer"], component["confidence"]) == (
        "openssl@1.1.1k",
        "L2",
        "high",
    )
    assert [e["layer"] for e in component["evidence"]] == ["L2", "L3"]


def test_l3_in_other_file_does_not_join_l2():
    hits = [(b"a/libcrypto.so", l2_hit("openssl", "3.0.13"))]
    found = [(b"b/libcrypto.so.3", soname_hit("openssl", b"libcrypto.so.3"))]
    assert [c["id"] for c in components([], hits, found)] == ["openssl@3.0.13", "openssl@?"]


def test_l3_joins_every_l2_version_of_same_file():
    path = b"lib/x.so"
    hits = [(path, l2_hit("zlib", "1.2.11")), (path, l2_hit("zlib", "1.3.1", 9))]
    found = [(path, symbols_hit("zlib", [b"inflate"]))]
    result = components([], hits, found)
    assert [(c["id"], [e["layer"] for e in c["evidence"]]) for c in result] == [
        ("zlib@1.2.11", ["L2", "L3"]),
        ("zlib@1.3.1", ["L2", "L3"]),
    ]


def test_l3_documents_match_schema(tmp_path):
    elf = make_elf(
        b"libz.so.1", [b"inflate", b"deflate", b"crc32", b"adler32", b"compress", b"zlibVersion"]
    )
    create_file(tmp_path / "usr" / "lib" / "libz.so.1", elf.data)
    document = build(os.fsencode(tmp_path), scan(os.fsencode(tmp_path)))
    VALIDATOR.validate(document)
    [component] = document["components"]
    assert (component["id"], component["layer"]) == ("zlib@?", "L3")
    assert [e["kind"] for e in component["evidence"]] == ["symbol_set", "soname"]
