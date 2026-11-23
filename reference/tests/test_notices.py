"""THIRD_PARTY_NOTICES называет те версии зависимостей эталона, что ставит uv.lock.

В pyproject.toml версии тестовых пакетов заданы снизу (pytest>=8.3), точные выбирает
uv lock; lief закреплён точно (lief==1.0.0), как LIEF в C++.
Обновили uv.lock — этот тест напомнит поправить и THIRD_PARTY_NOTICES.
"""

import re
import tomllib
from pathlib import Path

import pytest

REFERENCE = Path(__file__).resolve().parent.parent
NOTICES = REFERENCE.parent / "THIRD_PARTY_NOTICES"

# пакет в uv.lock → как он записан в заголовке раздела THIRD_PARTY_NOTICES
DEPENDENCIES = {"jsonschema": "jsonschema", "lief": "lief", "pytest": "pytest", "ruff": "Ruff"}


def locked_version(package):
    lock = tomllib.loads((REFERENCE / "uv.lock").read_text(encoding="utf-8"))
    return next(p["version"] for p in lock["package"] if p["name"] == package)


@pytest.mark.parametrize(("package", "title"), DEPENDENCIES.items())
def test_notices_name_locked_version(package, title):
    notices = NOTICES.read_text(encoding="utf-8")
    found = re.findall(rf"^{re.escape(title)} (\S+)$", notices, flags=re.MULTILINE)
    assert found == [locked_version(package)], f"{title} в THIRD_PARTY_NOTICES: {found}"
