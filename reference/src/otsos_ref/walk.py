"""Обход распакованного дерева — то же, что list_files в C++ (src/lib/walk/list_files.cpp).

Пути — bytes, а не str: имя файла в прошивке может быть не в UTF-8,
и сортировать надо по байтам, как C++.
"""

from dataclasses import dataclass


@dataclass(frozen=True)
class WalkError:
    path: bytes  # относительно корня, через b"/", без ведущего b"/"
    code: str  # как в схеме: "permission_denied" | "read_failed"


@dataclass(frozen=True)
class WalkResult:
    files: list[bytes]  # обычные файлы, относительно корня, по возрастанию байтов
    errors: list[WalkError]  # тоже по возрастанию path


def list_files(root: bytes) -> WalkResult:
    """Все обычные файлы под root. Символические ссылки не открываем и не обходим.

    Корень проверяет вызывающий: сюда приходит существующий каталог.
    """
    raise NotImplementedError("пишешь ты: шаг 1")
