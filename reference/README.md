# reference — эталонное ядро на Python

То же, что C++-ядро, только медленно и понятно. Если реализации расходятся, по умолчанию прав эталон. Правила, по которым пишутся обе, — в [`docs/output-schema/rules.md`](../docs/output-schema/rules.md). Как переносить поведение в C++ — в [`PORTING_TO_CPP.md`](PORTING_TO_CPP.md).

```bash
cd reference
uv sync          # окружение в reference/.venv
uv run pytest    # тесты
uv run ruff check . && uv run ruff format --check .
uv run binoriq-ref <каталог>   # то же, что binoriq_cli <каталог>; или python -m binoriq_ref
```

## Что есть

| Модуль | Что делает | В C++ |
|---|---|---|
| `walk.py` | обход дерева: обычные файлы и ошибки каталогов с текстом ОС для stderr (разделы 4 и 6) | `src/lib/walk/list_files.cpp` |
| `elf.py` | ELF по первым 4 байтам (раздел 7) и разбор ELF через LIEF 1.0.0: NEEDED, SONAME, экспорты и импорты с версиями, ошибки `parse_failed` и `too_large`; для L3 - SONAME со смещением и экспорты (раздел 10.2) | `src/lib/elf/elf_magic.cpp`, `src/lib/elf/ElfFile.cpp` |
| `files.py` | чтение файла целиком с пределом размера, для L1 и разбора ELF (L2 и L3) (разделы 8.2, 9.3 и 10.2) | `read_limited` в `src/lib/utility/file.cpp` |
| `opkg.py` | L1: разбор базы opkg `usr/lib/opkg/status`, только установленные пакеты, имя и версия как у opkg (раздел 8) | `src/lib/detect/l1/opkg.cpp` |
| `signatures.py` | L2: загрузка `signatures/l2.json`, якоря и поиск строк версий в ELF (раздел 9) | `src/lib/detect/l2/signatures.cpp` |
| `symbols.py` | L3: SONAME и наборы экспортируемых имён, диапазон по номеру ABI, уверенность по порогу (раздел 10) | `src/lib/detect/l3/symbols.cpp` |
| `scan.py` | обход + ELF + счётчики `stats` + базы opkg + поиск L2 и L3 (разделы 7, 8, 9 и 10) | `src/lib/scan/scan.cpp` |
| `report.py` | документ по схеме 0.2.1 и его запись: экранирование, обрезка `match`, порядок, `message`, компоненты L1, L2 и L3 и их слияние, JSON, строки подробностей для stderr (разделы 1, 2, 3, 5, 6, 8, 9 и 10) | `src/lib/report/escape.cpp`, `document.cpp`, `report_path.cpp` |
| `cli.py` | `binoriq-ref <каталог>`: проверка корня, JSON в stdout, коды возврата 0/1/2/3, отказ от root, подробности ошибок в stderr (разделы 4 и 6, коды — `README_schema.md`) | `src/lib/cli/run.cpp`, `check_root` в `report/report_path.cpp` |

## Разбор ELF

`parse_elf` повторяет `ElfFile::create` из C++ шаг в шаг: открытие без ссылок, `fstat` (каталог — ошибка, не обычный файл — не ELF), магия, предел 512 МиБ, чтение ровно `st_size` байт, разбор Python-пакетом `lief` той же версии 1.0.0 с теми же настройками и те же три проверки после разбора (класс не `NONE`, сегментов столько, сколько в `e_phnum`, у DYNAMIC есть записи). Версия `lief` закреплена в `pyproject.toml` точно, а не снизу: другая версия LIEF может разобрать файл иначе.

Имена отдаются байтами, ровно как в файле: LIEF в Python отдаёт `str` для правильного UTF-8 и `bytes` для остального, эталон приводит всё к `bytes`. Нет SONAME или версии символа — `None` (в C++ `NO_SONAME` и `NO_VERSION`). В вывод разбор попадает через L3 (правило 10); ошибка `parse_failed` пока не выводится. Тестовые библиотеки и как их пересобрать — в `tests/data/README.md`.

## Сигнатуры

Сигнатуры L2 эталон берёт из `signatures/l2.json` в корне репозитория, L3 - из `signatures/l3.json`; другой каталог задаётся переменной `BINORIQ_SIGNATURES_DIR` (в нём должны быть оба уровня). Схемы файлов у слоёв разные: у L2 — шаблон строки версии, у L3 — SONAME и наборы имён, строку версии L3 не ищет. Если сигнатуры не загрузились, CLI выходит с кодом 3: это сбой ядра, а не плохой вход.

## L3

`symbols.py` повторяет `detect/l3/symbols.cpp` по правилу 10. Сигнатуры лежат данными в `signatures/l3.json`; C++ L3 ещё не перенесён, поэтому сейчас их читает только эталон. Сначала проверяются SONAME-шаблоны: группа шаблона — номер ABI, по таблице `versions` он даёт диапазон версии. Затем наборы имён: экспорты `.dynsym` пересекаются с `symbols`, уверенность — наибольшая, чей `confidence_thresholds` не больше числа найденных имён. Находки L3 сливаются с компонентами L2 по `id` (L3 подтверждает версию) или дают компонент `имя@мин..макс` / `имя@?`. `DT_NEEDED` и версии символов пока не используются.

## stderr

Правило 6: в `file_errors` текст ошибки фиксирован по `code`, а подробности ядро пишет в stderr. Формат эталона — по строке на каждую запись `file_errors`, в том же порядке:

```
binoriq-ref: etc/secret: permission_denied: Permission denied
```

Путь и текст ОС записаны по правилу 3, как строки JSON: строка всегда одна (имя с переводом строки не подделает чужую строку лога) и всегда в UTF-8. Текст ОС — `strerror` без номера и пути. Если на одну запись пришло несколько текстов, они идут через `; ` по алфавиту. Подробности пишутся до JSON и только если stderr доступен: сбой записи в stderr не меняет ни stdout, ни код возврата. stderr с C++ не сравнивается.

## Тесты

Лежат в `tests/test_<модуль>.py`, каждый тест — один пункт правил. Общие функции — в `tests/helpers.py`, фикстура `set_perms` для тестов прав — в `tests/conftest.py`: права меняются только через неё, как через `set_perms` в C++. Тесты прав под root пропускаются: root обходит проверку прав. `test_report.py` сверяет функции правил с `docs/output-schema/checks/rules.py` на общих векторах `escape_vectors.json` и на случайных байтах, а готовые документы — с `schema.json` через `jsonschema`. `test_opkg.py` сверяет разбор базы opkg с общими векторами `opkg_vectors.json`, `test_signatures.py` — поиск L2 с `l2_vectors.json` и каждую сигнатуру с её примерами, `test_symbols.py` — L3 с `l3_vectors.json` и `elf_vectors.json`; на тех же векторах будет проверяться C++, когда L3 перенесут.

## CI

Workflow `reference` (`.github/workflows/reference.yml`) запускается на PR и на `main`, только если менялись `reference/`, `docs/output-schema/` (тесты читают оттуда схему, правила кодом и векторы), `signatures/`, `THIRD_PARTY_NOTICES` или сам workflow. На Linux, не от root, он делает то же, что команды выше: `uv sync --locked`, `pytest`, `docs/output-schema/checks/check_rules.py`, `ruff check` и `ruff format --check`. Тесты CLI от root пропускаются: CLI от root выходит с кодом 2 (правило 4.7). `--locked` роняет сборку, если `uv.lock` не совпадает с `pyproject.toml`: после правки зависимостей нужно запустить `uv lock` и закоммитить `uv.lock`. Тест `test_notices.py` сверяет версии jsonschema, lief, pytest и ruff в `THIRD_PARTY_NOTICES` с `uv.lock`: обновили `uv.lock` — поправьте и `THIRD_PARTY_NOTICES`.

Вывод двух реализаций сравнивает побайтово `testdata/compare.py`; пока C++ не догнал эталон по L3, он запускается вручную с `--skip l3_`, как — в [`testdata/README.md`](../testdata/README.md).
