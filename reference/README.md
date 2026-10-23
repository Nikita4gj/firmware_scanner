# reference — эталонное ядро на Python

То же, что C++-ядро, только медленно и понятно. Если реализации расходятся, по умолчанию прав эталон. Правила, по которым пишутся обе, — в [`docs/output-schema/rules.md`](../docs/output-schema/rules.md).

```bash
cd reference
uv sync          # окружение в reference/.venv
uv run pytest    # тесты
uv run ruff check . && uv run ruff format --check .
```

## Что есть

| Модуль | Что делает | В C++ |
|---|---|---|
| `walk.py` | обход дерева: обычные файлы и ошибки каталогов (раздел 4) | `src/lib/walk/list_files.cpp` |
| `elf.py` | ELF по первым 4 байтам | `src/lib/elf/ElfFile.cpp` |
| `scan.py` | обход + ELF + счётчики `stats` (раздел 7) | пока нет |

## Тесты

Лежат в `tests/test_<модуль>.py`, каждый тест — один пункт правил. Общие функции — в `tests/helpers.py`, фикстура `set_perms` для тестов прав — в `tests/conftest.py`: права меняются только через неё, как через `set_perms` в C++. Тесты прав под root пропускаются: root обходит проверку прав.

## CI

Workflow `reference` (`.github/workflows/reference.yml`) запускается на PR и на `main`, только если менялись `reference/`, `THIRD_PARTY_NOTICES` или сам workflow. На Linux, не от root, он делает то же, что команды выше: `uv sync --locked`, `pytest`, `ruff check` и `ruff format --check`. `--locked` роняет сборку, если `uv.lock` не совпадает с `pyproject.toml`: после правки зависимостей нужно запустить `uv lock` и закоммитить `uv.lock`. Тест `test_notices.py` сверяет версии pytest и ruff в `THIRD_PARTY_NOTICES` с `uv.lock`: обновили `uv.lock` — поправьте и `THIRD_PARTY_NOTICES`.

Сравнения вывода двух реализаций на `testdata/` пока нет: для него нужны CLI и `testdata/`.
