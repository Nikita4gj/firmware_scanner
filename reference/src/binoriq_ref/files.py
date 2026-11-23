"""Файл прошивки целиком, но не больше предела: для разбора содержимого (правила 8.2 и 9.3).

Открывается как в has_elf_magic: ссылки не читаются, канал не повесит open.
Размер проверяется и до чтения, и по факту: файл может расти, пока мы его
читаем. OSError летит наружу, ошибку на путь пишет вызывающий.
"""

import os


class TooLargeError(Exception):
    """Файл больше предела: в file_errors это too_large."""

    def __init__(self, size: int, limit: int) -> None:
        super().__init__(f"size {size} bytes, limit {limit}")


def read_limited(path: bytes, limit: int) -> bytes:
    """Весь файл, не больше limit байт, иначе TooLargeError."""
    fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK | os.O_CLOEXEC | os.O_NOFOLLOW)
    try:
        size = os.fstat(fd).st_size
        if size > limit:
            raise TooLargeError(size, limit)

        chunks: list[bytes] = []
        total = 0
        while chunk := os.read(fd, limit + 1 - total):
            chunks.append(chunk)
            total += len(chunk)
            if total > limit:
                raise TooLargeError(total, limit)
        return b"".join(chunks)
    finally:
        os.close(fd)
