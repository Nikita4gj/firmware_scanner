"""L1: база установленных пакетов opkg — правило 8 в docs/output-schema/rules.md.

База — текстовый файл usr/lib/opkg/status. Запись — подряд идущие непустые
строки, записи разделены пустыми. Из записи нужны четыре поля:

    Package: liblucihttp0
    ABIVersion: 0
    Version: 2023.03.15~9b5b683f-r1
    Status: install ok installed

Разбор повторяет opkg (libopkg/pkg_parse.c в opkg-lede) там, где это влияет
на ответ: пустая строка — из одних пробельных символов, эпоха и ревизия
отрезаются как в parse_version, суффикс ABIVersion — как strip_abi.

Файл чужой, верить ему нельзя. Запись, в которой что-то не так (поля нет,
поле дважды, пакет не установлен, в имени или версии посторонние символы),
пропускается молча: L1 выдаёт только то, в чём уверен. Ошибкой может стать
только сам файл: не прочитался или больше SIZE_LIMIT.
"""

import re
from collections.abc import Iterator
from dataclasses import dataclass

from binoriq_ref.files import TooLargeError, read_limited

__all__ = ["SIZE_LIMIT", "Package", "TooLargeError", "is_status", "parse_status", "read_status"]

# Правило 8.1: база в любом месте дерева. unblob кладёт корневую ФС не в корень
# выходного каталога, а глубже: _firmware.bin.extract/.../squashfs-root/usr/...
STATUS_PATH = b"usr/lib/opkg/status"

# Правило 8.2: больше не читаем. База на тысячи пакетов весит несколько мегабайт
SIZE_LIMIT = 16 * 1024 * 1024

# Пробельные символы isspace() в локали "C": так opkg решает, что строка пустая
_SPACE = b" \t\n\v\f\r"

# Правило 8.5: допустимые символы. Не пропускают @ (разделитель в id), пробелы,
# управляющие символы и не-ASCII, поэтому имя и версию не нужно экранировать
_NAME = re.compile(rb"[A-Za-z0-9+._-]+")
_VERSION = re.compile(rb"[A-Za-z0-9+._~-]+")

_FIELDS = (b"Package", b"Version", b"Status", b"ABIVersion")


@dataclass(frozen=True)
class Package:
    name: str  # в нижнем регистре, без суффикса ABIVersion
    version: str  # без эпохи и ревизии
    offset: int  # первый байт записи в файле
    record: bytes  # из файла: от начала записи до конца последней из строк Package и Version


def is_status(rel: bytes) -> bool:
    """Путь от корня — база opkg: сама usr/lib/opkg/status или она внутри подкаталога."""
    return rel == STATUS_PATH or rel.endswith(b"/" + STATUS_PATH)


def read_status(path: bytes) -> bytes:
    """Вся база, не больше SIZE_LIMIT, иначе TooLargeError (правило 8.2)."""
    return read_limited(path, SIZE_LIMIT)


def _records(data: bytes) -> Iterator[list[tuple[int, bytes]]]:
    """Записи: списки (начало строки, строка без \\n), только непустые строки.

    Правило 8.3: пустые строки в начале и в конце в запись не входят, поэтому
    запись всегда начинается с непустой строки. Последняя строка без \\n — тоже строка.
    """
    record: list[tuple[int, bytes]] = []
    start = 0
    while start < len(data):
        end = data.find(b"\n", start)
        if end == -1:
            end = len(data)
        line = data[start:end]

        if line.strip(_SPACE):
            record.append((start, line))
        elif record:
            yield record
            record = []
        start = end + 1

    if record:
        yield record


def _version(raw: bytes) -> bytes:
    """Правило 8.5, как parse_version в opkg: эпоха до первого ':', ревизия после последнего '-'."""
    rest = raw.partition(b":")[2] if b":" in raw else raw
    return rest.rpartition(b"-")[0] if b"-" in rest else rest


def _package(data: bytes, record: list[tuple[int, bytes]]) -> Package | None:
    """Пакет из записи или None, если запись не годится (правило 8.4)."""
    # поле → [(значение, конец строки)]; строки продолжения начинаются с пробела и полями не бывают
    fields: dict[bytes, list[tuple[bytes, int]]] = {}
    for start, line in record:
        name, colon, value = line.partition(b":")
        if colon and name in _FIELDS:
            fields.setdefault(name, []).append((value.strip(_SPACE), start + len(line)))

    # Поле дважды — неоднозначно, какое из них правда
    if any(len(values) > 1 for values in fields.values()):
        return None
    if not all(field in fields for field in (b"Package", b"Version", b"Status")):
        return None

    ((package, package_end),) = fields[b"Package"]
    ((version, version_end),) = fields[b"Version"]
    ((status, _),) = fields[b"Status"]
    abi = fields[b"ABIVersion"][0][0] if b"ABIVersion" in fields else b""

    # Status: желание, флаг, состояние. Ставили, но не доставили — не компонент
    words = status.split()
    if len(words) < 3 or words[2] != b"installed":
        return None

    # Как strip_abi в opkg: libubus20250102 с ABIVersion 20250102 — это libubus
    if abi and len(package) > len(abi) and package.endswith(abi):
        package = package[: -len(abi)]
    version = _version(version)

    if not _NAME.fullmatch(package) or not _VERSION.fullmatch(version):
        return None

    offset = record[0][0]
    return Package(
        name=package.decode("ascii").lower(),
        version=version.decode("ascii"),
        offset=offset,
        record=data[offset : max(package_end, version_end)],
    )


def parse_status(data: bytes) -> list[Package]:
    """Установленные пакеты в порядке записей в файле."""
    packages = (_package(data, record) for record in _records(data))
    return [package for package in packages if package is not None]
