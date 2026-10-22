"""Обход распакованного дерева — то же, что list_files в C++ (src/lib/walk/list_files.cpp).

Пути — bytes, а не str: имя файла в прошивке может быть не в UTF-8.

Списки отсортированы по сырым байтам. Это внутренний порядок, чтобы результат
не зависел от порядка имён в каталоге. В выводе порядок другой: по готовым,
уже экранированным строкам (правило 2), и наводит его слой вывода в самом
конце. Они расходятся: сырой 0xFF идёт после "a", а готовый "\\xff" — раньше.

Правила — docs/output-schema/rules.md, разделы 4 и 7:
- в результат идут только обычные файлы; символические ссылки не открываем
  и не обходим, устройства, каналы и сокеты молча пропускаем;
- нечитаемый каталог внутри дерева — ошибка с его путём, обход идёт дальше;
- что успели прочитать из каталога до сбоя, остаётся; каталог — read_failed;
- EACCES и EPERM → permission_denied, всё остальное → read_failed;
- открыт один каталог за раз: в стеке пути, а не открытые каталоги.

Почему не os.walk и не Path.rglob: os.walk отдаёт ссылки как файлы (ссылка
на /etc/passwd ушла бы дальше на чтение) и теряет прочитанное при сбое посреди
каталога, а rglob молча пропускает нечитаемые каталоги.
"""

import os
from dataclasses import dataclass


@dataclass(frozen=True)
class WalkError:
    path: bytes  # относительно корня, через b"/", без ведущего b"/"
    code: str  # как в схеме: "permission_denied" | "read_failed"


@dataclass(frozen=True)
class WalkResult:
    files: list[bytes]  # обычные файлы, относительно корня, по возрастанию байтов
    errors: list[WalkError]  # по возрастанию (path, code), без повторов


def error_code(exc: OSError) -> str:
    # PermissionError — это и EACCES, и EPERM
    return "permission_denied" if isinstance(exc, PermissionError) else "read_failed"


def list_files(root: bytes) -> WalkResult:
    """Все обычные файлы под root.

    Корень проверяет вызывающий. Если сам корень не открылся или сломался
    посреди чтения, OSError летит наружу: это код 2, а не ошибка с путём "."
    (схема такой путь запрещает). Ссылка в самом корне проходится: корень
    дала платформа, а ссылки внутри — автор прошивки.
    """
    files: list[bytes] = []
    errors: set[tuple[bytes, str]] = set()
    # (полный путь каталога, путь от корня); у корня путь от корня пустой
    stack: list[tuple[bytes, bytes]] = [(root, b"")]

    while stack:
        full, rel = stack.pop()
        try:
            it = os.scandir(full)
        except OSError as exc:
            if not rel:
                raise
            errors.add((rel, error_code(exc)))
            continue

        with it:  # каталог закрывается до того, как возьмём следующий
            while True:
                try:
                    entry = next(it)
                except StopIteration:
                    break
                except OSError:
                    if not rel:
                        raise
                    errors.add((rel, "read_failed"))  # прочитанное до сбоя остаётся
                    break

                child = rel + b"/" + entry.name if rel else entry.name
                try:
                    if entry.is_symlink():
                        continue
                    if entry.is_dir(follow_symlinks=False):
                        stack.append((entry.path, child))
                    elif entry.is_file(follow_symlinks=False):
                        files.append(child)
                except OSError as exc:
                    errors.add((child, error_code(exc)))

    files.sort()
    return WalkResult(files=files, errors=[WalkError(p, c) for p, c in sorted(errors)])
