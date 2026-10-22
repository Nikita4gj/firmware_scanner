"""ELF по магии — то же, что ElfFile::create в C++ (src/lib/elf/ElfFile.cpp).

Правило 7 в docs/output-schema/rules.md: ELF — файл, который начинается
с 7F 45 4C 46. Файл короче 4 байт — не ELF и не ошибка. Если файл не открылся
или не прочитался, OSError летит наружу: ошибку на путь файла пишет вызывающий.
"""

import os

ELF_MAGIC = b"\x7fELF"


def has_elf_magic(path: bytes) -> bool:
    # O_NONBLOCK — как в C++: если на месте файла окажется канал, open не зависнет.
    # O_NOFOLLOW — ссылки не читаются никогда (правило 4.8), даже если файл
    # подменили ссылкой уже после обхода.
    fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK | os.O_CLOEXEC | os.O_NOFOLLOW)
    try:
        head = b""
        while len(head) < len(ELF_MAGIC):
            # EINTR Python повторяет сам (PEP 475)
            try:
                chunk = os.read(fd, len(ELF_MAGIC) - len(head))
            except BlockingIOError:
                return False  # канал без данных, как EAGAIN в C++
            if not chunk:
                return False  # файл кончился раньше 4 байт
            head += chunk
        return head == ELF_MAGIC
    finally:
        os.close(fd)
