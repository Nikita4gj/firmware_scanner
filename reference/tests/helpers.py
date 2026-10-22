"""Общие функции тестов эталона — как tests/helpers/test_dir.hpp в C++."""

import os

import pytest

# root обходит проверку прав (CAP_DAC_OVERRIDE): под ним тест прошёл бы по неверной причине
needs_non_root = pytest.mark.skipif(os.geteuid() == 0, reason="root читает всё и без прав")


def create_file(path, content=b""):
    """Файл с переданными байтами, родительские каталоги создаются; без content файл пустой."""
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(content)
