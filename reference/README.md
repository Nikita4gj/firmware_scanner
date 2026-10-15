# reference — эталонное ядро на Python

То же, что C++-ядро, только медленно и понятно. CI гоняет обе реализации на `testdata/` и сравнивает вывод побайтово; если расходятся, по умолчанию прав эталон.

```bash
cd reference
uv sync          # окружение в reference/.venv
uv run pytest    # тесты
uv run ruff check . && uv run ruff format --check .
```
