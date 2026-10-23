"""Общие функции тестов эталона — как tests/helpers/test_dir.hpp в C++."""

import os
import socket

import pytest

# root обходит проверку прав (CAP_DAC_OVERRIDE): под ним тест прошёл бы по неверной причине
needs_non_root = pytest.mark.skipif(os.geteuid() == 0, reason="root читает всё и без прав")


def create_file(path, content=b""):
    """Файл с переданными байтами, родительские каталоги создаются; без content файл пустой."""
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(content)


def create_socket_file(path):
    """Файл UNIX-сокета. Имя привязывается относительно родителя: полный путь к tmp_path
    на macOS длиннее предела sun_path (104 байта), и bind по нему не проходит."""
    path.parent.mkdir(parents=True, exist_ok=True)
    cwd = os.getcwd()
    sock = socket.socket(socket.AF_UNIX)
    try:
        os.chdir(path.parent)
        sock.bind(os.fsencode(path.name))
    finally:
        sock.close()
        os.chdir(cwd)
