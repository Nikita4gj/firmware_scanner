"""Фикстуры, общие для всех тестов эталона."""

import os

import pytest


@pytest.fixture
def set_perms(tmp_path):
    """Права в тестах меняются только через неё — как set_perms в TempDirPermsTest.

    Путь должен лежать внутри tmp_path. После теста права возвращаются в обратном
    порядке: без w и x у каталога pytest не удалит его содержимое, а вернуть права
    вложенному каталогу можно, только пока у внешнего ещё есть x.
    """
    root = os.path.realpath(tmp_path)
    changed = []

    def set_(path, mode):
        assert os.path.realpath(path).startswith(root + os.sep), f"{path} не внутри {root}"
        changed.append((path, os.lstat(path).st_mode & 0o7777))
        os.chmod(path, mode)

    yield set_
    for path, mode in reversed(changed):
        os.chmod(path, mode)
