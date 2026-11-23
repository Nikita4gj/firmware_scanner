"""CLI эталона: `binoriq-ref <каталог>` — тот же вызов, что `binoriq_cli <каталог>` у C++.

Коды возврата — docs/output-schema/README_schema.md:

| Код | Когда | stdout |
|---|---|---|
| 0 | всё прочитано, file_errors пуст | один JSON, status "ok" |
| 1 | часть файлов или каталогов не прочиталась | один JSON, status "partial" |
| 2 | кривой вход: не один аргумент, запуск от root, плохой корень (правило 4.4) | пусто |
| 3 | внутренняя ошибка эталона, в том числе не загрузились сигнатуры L2 или L3 | пусто |

Причина при кодах 2 и 3 пишется в stderr, при коде 1 там же подробности
по каждой записи file_errors (правило 6, report.error_details). stderr
не сравнивается с C++, stdout сравнивается побайтово. JSON собирается
целиком и только потом пишется: внутренняя ошибка при обходе или сборке
не оставит в stdout обрывка.
"""

import contextlib
import errno
import os
import stat
import sys
import traceback

from binoriq_ref import symbols as l3
from binoriq_ref.report import build, dump, error_details, escape
from binoriq_ref.scan import scan
from binoriq_ref.signatures import SignatureError, load
from binoriq_ref.walk import error_detail

EXIT_OK = 0
EXIT_PARTIAL = 1
EXIT_BAD_INPUT = 2
EXIT_INTERNAL_ERROR = 3

USAGE = "usage: binoriq-ref <dir>"


def check_root(root: bytes) -> None:
    """Корень существует, это каталог и он читается — то же, что check_root в C++
    (src/lib/report/report_path.cpp). Иначе OSError: это код 2 (правило 4.4).

    stat идёт по ссылке: ссылка в самом корне проходится, корень дала платформа.
    """
    if not stat.S_ISDIR(os.stat(root).st_mode):
        raise NotADirectoryError(errno.ENOTDIR, os.strerror(errno.ENOTDIR), root)
    # Каталог без права на чтение обойти нельзя: пробуем открыть, как directory_iterator
    with os.scandir(root):
        pass


def _write_all(fd: int, data: bytes) -> None:
    """Пишет в fd мимо буфера sys.stdout. Если запись не прошла (диск, RLIMIT_FSIZE
    в песочнице, закрытый канал), OSError вылетает здесь и даёт код 3. Через буфер
    ошибка всплыла бы только при выходе интерпретатора, с кодом 120 вне контракта.
    """
    view = memoryview(data)
    while view:
        view = view[os.write(fd, view) :]  # write может записать не всё


def _error(message: str) -> None:
    """Строка в stderr, байтами в UTF-8, мимо буфера sys.stderr. Если stderr не
    пишется, это не повод терять stdout или менять код возврата: ошибку глотаем."""
    line = f"binoriq-ref: {message}\n".encode("utf-8", "surrogateescape")
    with contextlib.suppress(OSError):
        _write_all(2, line)


def _escaped(text: str) -> str:
    """Текст ОС по правилу 3, как строки из прошивки: одна строка, всегда UTF-8."""
    return escape(text.encode("utf-8", "surrogateescape"))


def main(args: list[bytes]) -> int:
    """args — аргументы без имени программы, байтами: путь может быть не в UTF-8."""
    if len(args) != 1:
        _error(USAGE)
        return EXIT_BAD_INPUT

    # Правило 4.7: от root тот же вход даёт другой вывод, ошибок прав нет
    if os.geteuid() == 0:
        _error("must not run as root: root reads closed directories and the output changes")
        return EXIT_BAD_INPUT

    # Сигнатуры — часть ядра, а не вход: если их нет, это код 3, а не 2
    try:
        signatures = load()
        l3_signatures = l3.load()
    except SignatureError as exc:
        _error(f"cannot load signatures: {_escaped(str(exc))}")
        return EXIT_INTERNAL_ERROR

    root = args[0]
    try:
        check_root(root)
        # Корень может сломаться и посреди обхода: list_files бросит OSError, это тоже код 2
        result = scan(root, signatures, l3_signatures)
    except OSError as exc:
        _error(f"bad input {escape(root)}: {_escaped(error_detail(exc))}")
        return EXIT_BAD_INPUT

    # Правило 6: подробности до JSON — их увидят и при сбое записи stdout (код 3)
    for line in error_details(result.errors):
        _error(line)

    document = build(root, result)
    _write_all(sys.stdout.fileno(), dump(document))
    return EXIT_OK if document["status"] == "ok" else EXIT_PARTIAL


def run() -> None:
    """Точка входа: binoriq-ref и python -m binoriq_ref."""
    # sys.argv декодирован с surrogateescape, os.fsencode возвращает исходные байты
    args = [os.fsencode(arg) for arg in sys.argv[1:]]
    try:
        code = main(args)
    except Exception:
        traceback.print_exc()
        code = EXIT_INTERNAL_ERROR
    sys.exit(code)
