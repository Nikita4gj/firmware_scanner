"""Деревья для побайтового сравнения C++ и эталона: python3 testdata/make_trees.py <каталог>.

Деревья не лежат в git готовыми: в них права 000, каналы, сокеты, имена не
в UTF-8 и разреженные файлы больше 512 МиБ, а git хранит только содержимое
и бит исполнения. Поэтому они собираются этим скриптом, каждый раз одинаково.
Входы для L1, L2 и экранирования берутся из общих векторов
docs/output-schema/checks/*.json — тех же, на которых проверяются обе реализации.

Только stdlib. Запускать не от root: от root ядро не работает (правило 4.7).
"""

import errno
import json
import os
import random
import shutil
import socket
import stat
import sys
import sysconfig
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
CHECKS = REPO / "docs" / "output-schema" / "checks"

ELF_MAGIC = b"\x7fELF"
ELF_LIMIT = 512 * 1024 * 1024
STATUS_LIMIT = 16 * 1024 * 1024
STATUS = b"usr/lib/opkg/status"

# Настоящие библиотеки хоста: на них L2 видит настоящие строки версий.
# Каких нет на машине, те пропускаются — сравнение всё равно идёт между двумя ядрами
# Каталог библиотек хоста по архитектуре (x86_64-linux-gnu, aarch64-linux-gnu):
# с жёстким x86_64 под arm64 дерево host_libs выходило пустым и L2/L3 на
# настоящих ELF не проверялись
MULTIARCH = sysconfig.get_config_var("MULTIARCH") or "x86_64-linux-gnu"
HOST_LIBS = [
    *(f"/lib/{MULTIARCH}/{name}" for name in (
        "libz.so.1",
        "libcrypto.so.3",
        "libssl.so.3",
        "libcurl.so.4",
        "libexpat.so.1",
        "libpng16.so.16",
        "libxml2.so.2",
        "libsqlite3.so.0",
    )),
    "/bin/busybox",
]


def vectors(name: str) -> list[dict]:
    return json.loads((CHECKS / name).read_text(encoding="utf-8"))


def write(path: bytes, data: bytes = b"") -> None:
    os.makedirs(os.path.dirname(path) or b".", exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def sparse(path: bytes, head: bytes, size: int) -> None:
    write(path, head)
    os.truncate(path, size)


def tree_empty(root: bytes) -> None:
    os.makedirs(root)


def tree_opkg_vectors(root: bytes) -> None:
    """Каждый вектор L1 — своя база в своём подкаталоге (правило 8.1: база где угодно)."""
    for vector in vectors("opkg_vectors.json"):
        name = vector["name"].encode()
        write(os.path.join(root, name, STATUS), bytes.fromhex(vector["input_hex"]))


def tree_l2_vectors(root: bytes) -> None:
    """Каждый вектор L2 — ELF-файл. Сигнатуры здесь из signatures/l2.json, а не из вектора,
    поэтому находки могут отличаться от вектора: сравниваются только два ядра."""
    for vector in vectors("l2_vectors.json"):
        write(os.path.join(root, b"lib", vector["name"].encode() + b".so"),
              ELF_MAGIC + bytes.fromhex(vector["input_hex"]))


def tree_signature_examples(root: bytes) -> None:
    """Пример каждой сигнатуры L2 из векторов — в ELF-файле; там же не-ELF с той же строкой."""
    index = 0
    for vector in vectors("l2_vectors.json"):
        if not vector["name"].startswith("example_"):
            continue
        [hit] = vector["hits"]
        raw = hit["match"].encode("ascii").replace(b"\\x00", b"\x00")
        write(os.path.join(root, b"bin", b"elf%03d" % index), ELF_MAGIC + b"\0" + raw + b"\0")
        write(os.path.join(root, b"share", b"text%03d" % index), raw)
        index += 1


def tree_escape_names(root: bytes) -> None:
    """Имена файлов из векторов экранирования (правило 3). '/' и NUL в имени быть не может."""
    os.makedirs(root)
    for vector in vectors("escape_vectors.json"):
        name = bytes.fromhex(vector["input_hex"])
        if not name or b"\0" in name or name in (b".", b".."):
            continue
        for part in name.split(b"/"):
            if part in (b"", b".", b".."):
                break
        else:
            # Путь в выводе появляется только в доказательстве или ошибке: файл без прав
            # даёт ошибку с этим путём, а заодно проверяет порядок по готовым строкам (правило 2)
            path = os.path.join(root, name)
            write(path, b"x")
            os.chmod(path, 0)


def tree_random_names(root: bytes) -> None:
    """Случайные имена из битого UTF-8, кириллицы, эмодзи, разделителей строк, '\\' и управляющих
    символов (правила 2 и 3). Seed постоянный: дерево всегда одно и то же."""
    rng = random.Random(2026)
    pieces = [b"a", b"Z", b"\xd0\xb6", b"\xf0\x9f\x98\x80", b"\xc2\x85", b"\xe2\x80\xa8", b"\xe2\x80\xa9",
              b"\\", b"\n", b"\x1b", b"\x7f", b"\xff", b"\xe2\x82", b"\xed\xa0\x80", b"\xc0\xaf", b".", b" "]
    os.makedirs(root)
    names: set[bytes] = set()
    while len(names) < 400:
        name = b"".join(rng.choice(pieces) if rng.random() < 0.7 else bytes([rng.randrange(1, 256)])
                        for _ in range(rng.randrange(1, 8)))
        if b"/" in name or b"\0" in name or name in (b".", b".."):
            continue
        names.add(name)
    for name in sorted(names):
        path = os.path.join(root, name)
        write(path, b"x")
        os.chmod(path, 0)


def tree_merge_l1_l2(root: bytes) -> None:
    """Один id из L1 и из L2 — один компонент, слой L1 (правила 2 и 9.6)."""
    write(os.path.join(root, STATUS),
          b"Package: zlib\nVersion: 1.3.1-r1\nStatus: install ok installed\n\n"
          b"Package: libopenssl3\nABIVersion: 3\nVersion: 3.0.22-r1\nStatus: install ok installed\n")
    write(os.path.join(root, b"lib/libz.so.1"),
          ELF_MAGIC + b"\0 deflate 1.3.1 Copyright 1995-2024 Jean-loup Gailly \0"
          b" inflate 1.3.1 Copyright 1995-2024 Mark Adler \0")
    write(os.path.join(root, b"lib/libcrypto.so.3"), ELF_MAGIC + b"\0OpenSSL 3.0.22 25 Aug 2026\0")
    write(os.path.join(root, b"lib/copy/libz.so.1"),
          ELF_MAGIC + b"\0 deflate 1.3.1 Copyright 1995-2024 Jean-loup Gailly \0")


def tree_long_record(root: bytes) -> None:
    """Длинное поле между Package и Version: match обрезается (правила 5 и 8.6)."""
    write(os.path.join(root, STATUS),
          b"Package: big\nDescription: " + b"\xd0\xb6" * 300 + b"\\" * 200
          + b"\nVersion: 1.0-1\nStatus: install ok installed\n")


def tree_special_files(root: bytes) -> None:
    """Ссылки, каналы, сокеты и пустые каталоги пропускаются молча (правило 4.8)."""
    write(os.path.join(root, b"file"), b"data")
    os.symlink(b"/etc/passwd", os.path.join(root, b"link"))
    os.symlink(b"file", os.path.join(root, b"link_to_file"))
    os.symlink(b"missing", os.path.join(root, b"dangling"))
    os.mkfifo(os.path.join(root, b"fifo"))
    os.makedirs(os.path.join(root, b"empty_dir"))
    os.symlink(b"/usr", os.path.join(root, b"dir_link"))
    # Путь сокета ограничен (~104 байта на macOS, 108 на Linux): привязываем по
    # короткому имени из самого каталога, иначе длинный путь к деревьям не проходит
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    cwd = os.getcwd()
    try:
        os.chdir(root)
        sock.bind(b"sock")
    finally:
        os.chdir(cwd)
        sock.close()
    # Ссылка на базу opkg не читается: L1 видит только обычный файл
    write(os.path.join(root, b"real/usr/lib/opkg/status"),
          b"Package: a\nVersion: 1\nStatus: install ok installed\n")
    os.makedirs(os.path.join(root, b"via_link/usr/lib/opkg"))
    os.symlink(os.path.join(root, b"real/usr/lib/opkg/status"),
               os.path.join(root, b"via_link/usr/lib/opkg/status"))


def tree_permissions(root: bytes) -> None:
    """Нечитаемые каталоги и файлы — file_errors, статус partial (правила 4 и 7)."""
    write(os.path.join(root, b"closed_dir/inside"), b"x")
    write(os.path.join(root, b"closed_file"), ELF_MAGIC)
    write(os.path.join(root, b"listable/visible"), ELF_MAGIC)
    write(os.path.join(root, b"listable/sub/hidden"), b"x")
    write(os.path.join(root, STATUS), b"Package: a\nVersion: 1\nStatus: install ok installed\n")
    write(os.path.join(root, b"ok"), b"ok")
    os.chmod(os.path.join(root, b"closed_dir"), 0)
    os.chmod(os.path.join(root, b"closed_file"), 0)
    os.chmod(os.path.join(root, STATUS), 0)
    # r--: имена видны, войти нельзя
    os.chmod(os.path.join(root, b"listable"), stat.S_IRUSR)
    # Имя с переводом строки в ошибке не подделает строку лога
    bad = os.path.join(root, b"a\nERROR: fake")
    os.makedirs(bad)
    os.chmod(bad, 0)


def tree_too_large(root: bytes) -> None:
    """Разреженные файлы больше предела: too_large, ELF всё равно считается (правила 8.2 и 9.3)."""
    sparse(os.path.join(root, b"huge.so"), ELF_MAGIC, ELF_LIMIT + 1)
    sparse(os.path.join(root, STATUS), b"Package: a\n", STATUS_LIMIT + 1)
    sparse(os.path.join(root, b"huge.txt"), b"text", ELF_LIMIT + 1)
    write(os.path.join(root, b"short"), b"\x7fEL")


def tree_not_a_dir(root: bytes) -> None:
    """Корень — файл: кривой вход, код 2 и пустой stdout у обоих (правило 4.4)."""
    write(root, b"not a directory")


def tree_root_link(root: bytes) -> None:
    """По ссылке в самом корне обход идёт: корень дала платформа (правило 4.4)."""
    target = root + b"_target"
    write(os.path.join(target, b"lib/libz.so.1"),
          ELF_MAGIC + b"\0 inflate 1.3.1 Copyright 1995-2024 Mark Adler \0")
    os.symlink(os.path.basename(target), root)


def _elfgen():
    """testdata/elfgen.py рядом с этим файлом; импорт по пути, как в reference/tests/helpers.py."""
    import importlib.util
    spec = importlib.util.spec_from_file_location("elfgen", Path(__file__).resolve().parent / "elfgen.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def _l3_symbols(set_id: str) -> list[bytes]:
    """Имена набора set_id из signatures/l3.json, по возрастанию, как в файле."""
    libraries = json.loads((REPO / "signatures" / "l3.json").read_text(encoding="utf-8"))["libraries"]
    for library in libraries:
        for item in library["symbol_sets"]:
            if item["id"] == set_id:
                return [name.encode("ascii") for name in item["symbols"]]
    raise KeyError(set_id)


def tree_l3_signature_examples(root: bytes) -> None:
    """Правило 10: каждый пример SONAME из векторов и каждый набор имён из signatures/l3.json."""
    make_elf = _elfgen().make_elf
    os.makedirs(root)
    for vector in vectors("l3_vectors.json"):
        if not vector["name"].startswith("example_"):
            continue
        [hit] = vector["hits"]
        soname = vector["soname"].encode("ascii")
        write(os.path.join(root, hit["signature_id"].encode(), soname), make_elf(soname).data)
    libraries = json.loads((REPO / "signatures" / "l3.json").read_text(encoding="utf-8"))["libraries"]
    for library in libraries:
        for item in library["symbol_sets"]:
            symbols = [name.encode("ascii") for name in item["symbols"]]
            write(os.path.join(root, item["id"].encode() + b".so"), make_elf(None, symbols).data)


def tree_l3_cases(root: bytes) -> None:
    """Правило 10, пограничные случаи: диапазон и @?, пороги, слияние с L2, SONAME не там,
    32 бита big-endian, ET_EXEC, две библиотеки в одном файле, обрезанный ELF."""
    make_elf = _elfgen().make_elf
    ssl = _l3_symbols("openssl-libssl-symbols")  # medium 10, low 5
    curl = _l3_symbols("curl-libcurl-symbols")  # medium 10, low 5
    zlib = _l3_symbols("zlib-symbols")  # medium 12, low 6
    mbed = _l3_symbols("mbedtls-libmbedtls-symbols")  # medium 9, low 5
    zlib_strings = (b"\0 deflate 1.2.13 Copyright 1995-2022 Jean-loup Gailly \0"
                    b" inflate 1.2.12 Copyright 1995-2022 Mark Adler \0")
    files = {
        # 10.3: номер есть в versions → диапазон; нет → @?
        b"range/libssl.so.1.1": make_elf(b"libssl.so.1.1", ssl),
        b"range/libcrypto.so.1.0.0": make_elf(b"libcrypto.so.1.0.0"),
        b"unknown/libssl.so.3": make_elf(b"libssl.so.3", ssl[:4]),  # 4 < low: только SONAME
        # 10.4: пороги на границах
        b"thresholds/curl_4": make_elf(None, curl[:4]),
        b"thresholds/curl_5": make_elf(None, curl[:5]),
        b"thresholds/curl_9": make_elf(None, curl[:9]),
        b"thresholds/curl_10": make_elf(None, curl[:10]),
        b"thresholds/curl_all": make_elf(None, curl),
        # 10.6: L2 в том же файле — L3 идёт к каждой версии L2
        b"l2/libz.so.1": make_elf(b"libz.so.1", zlib, extra=zlib_strings),
        # то же без L2, но в другом файле: свой компонент zlib@?
        b"l2/other/libz.so.1": make_elf(b"libz.so.1", zlib[:6]),
        # 10.2: DT_SONAME не на той строке → SONAME нет, имена считаются
        b"shift/libz.so.1": make_elf(b"libz.so.1", zlib[:6], soname_shift=1),
        # 32 бита big-endian без заголовков секций; ET_EXEC
        b"be32/libmbedtls.so.12": make_elf(b"libmbedtls.so.12", mbed, bits=32, big=True, sections=False),
        b"exec/sqlite": make_elf(b"libsqlite3.so.0", elf_type=2),
        # две библиотеки в одном файле
        b"two/libssl.so.3": make_elf(b"libssl.so.3", zlib[:6]),
        # SONAME совпадает только частью или с хвостом хеша
        b"nomatch/libssl.so.1.1.1.1": make_elf(b"libssl.so.1.1.1.1"),
        b"nomatch/libz.so.1x": make_elf(b"libz.so.1x"),
        b"nomatch/xlibz.so.1": make_elf(b"xlibz.so.1"),
        b"wolfssl/libwolfssl.so.5.5.3.99a5b54a": make_elf(b"libwolfssl.so.5.5.3.99a5b54a"),
        # имена не UTF-8 и с переводом строки рядом с настоящими
        b"weird/libz.so.1": make_elf(None, [b"\xff\xfe", b"a\nb", *zlib[:6]]),
        # обрезанный ELF: ни находок, ни ошибки
        b"broken/libssl.so.1.1": make_elf(b"libssl.so.1.1", ssl).data[:100],
    }
    for name, elf in files.items():
        write(os.path.join(root, name), elf if isinstance(elf, bytes) else elf.data)


def tree_host_libs(root: bytes) -> None:
    """Настоящие ELF хоста: строки версий в настоящих бинарниках."""
    os.makedirs(root)
    for lib in HOST_LIBS:
        if os.path.isfile(lib):
            shutil.copyfile(lib, os.path.join(root, os.path.basename(lib).encode()))


def tree_nested_rootfs(root: bytes) -> None:
    """Как кладёт unblob: корневая ФС глубоко в выходном каталоге, баз несколько."""
    deep = os.path.join(root, b"_fw.bin.extract/0/squashfs-root")
    write(os.path.join(deep, STATUS),
          b"Package: busybox\nVersion: 1.36.1-r2\nStatus: install ok installed\n\n"
          b"Package: dnsmasq\nVersion: 2.90-r4\nStatus: install hold installed\n\n"
          b"Package: old\nVersion: 1\nStatus: deinstall ok not-installed\n")
    write(os.path.join(deep, b"bin/busybox"), ELF_MAGIC + b"\0BusyBox v1.36.1 (2024-01-01)\0")
    write(os.path.join(deep, b"usr/lib/opkg/info/busybox.control"),
          b"Package: busybox\nVersion: 1.36.1-r2\nStatus: unknown hold not-installed\n")
    write(os.path.join(root, b"_fw.bin.extract/1/" + STATUS),
          b"Package: dnsmasq\nVersion: 2.90-r4\nStatus: install ok installed\n")


TREES = {
    "empty": tree_empty,
    "opkg_vectors": tree_opkg_vectors,
    "l2_vectors": tree_l2_vectors,
    "signature_examples": tree_signature_examples,
    "escape_names": tree_escape_names,
    "random_names": tree_random_names,
    "merge_l1_l2": tree_merge_l1_l2,
    "long_record": tree_long_record,
    "special_files": tree_special_files,
    "permissions": tree_permissions,
    "too_large": tree_too_large,
    "not_a_dir": tree_not_a_dir,
    "root_link": tree_root_link,
    "host_libs": tree_host_libs,
    "l3_signature_examples": tree_l3_signature_examples,
    "l3_cases": tree_l3_cases,
    "nested_rootfs": tree_nested_rootfs,
}


def restore_perms(path: Path) -> None:
    """Вернуть права, чтобы старые деревья можно было удалить."""
    if not path.exists():
        return
    for dirpath, dirnames, _ in os.walk(path):
        for name in dirnames:
            child = os.path.join(dirpath, name)
            if not os.path.islink(child):
                os.chmod(child, 0o755)
    for dirpath, _, filenames in os.walk(path):
        for name in filenames:
            child = os.path.join(dirpath, name)
            if not os.path.islink(child):
                os.chmod(child, 0o644)


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: make_trees.py <dir>", file=sys.stderr)
        return 2
    if os.geteuid() == 0:
        print("make_trees.py: не от root: ядро от root не работает (правило 4.7)", file=sys.stderr)
        return 2

    out = Path(sys.argv[1])
    restore_perms(out)
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)

    made = []
    for name, make in TREES.items():
        try:
            make(os.fsencode(out / name))
        except OSError as exc:
            # APFS на macOS не принимает имена не в UTF-8 (EILSEQ). Дерево пропускаем
            # целиком, а не оставляем половину: compare.py сравнит остальные
            if exc.errno != errno.EILSEQ:
                raise
            restore_perms(out / name)
            shutil.rmtree(out / name, ignore_errors=True)
            print(f"make_trees.py: {name} пропущено: ФС не принимает имена не в UTF-8", file=sys.stderr)
            continue
        made.append(name)
    print("\n".join(made))
    return 0


if __name__ == "__main__":
    sys.exit(main())
