# Вывод ядра: схема 0.2.1

Это договор между ядром и платформой. Ядро получает распакованный каталог прошивки и печатает в stdout один JSON: что нашло, где именно и что не смогло прочитать. Платформа читает этот JSON и проверяет его по схеме.

| Что | Где |
|---|---|
| Схема (JSON Schema 2020-12) | [`schema.json`](schema.json) |
| Правила записи: как писать JSON, порядок, экранирование, ошибки, счётчики | [`rules.md`](rules.md) |
| Примеры | [`examples/ok.json`](examples/ok.json), [`examples/partial.json`](examples/partial.json) |
| Правила кодом (Python, только stdlib) | [`checks/rules.py`](checks/rules.py) |
| Общие векторы экранирования для обеих реализаций | [`checks/escape_vectors.json`](checks/escape_vectors.json) |
| Общие векторы разбора базы opkg (L1) | [`checks/opkg_vectors.json`](checks/opkg_vectors.json) |
| Общие векторы поиска строк версий (L2) | [`checks/l2_vectors.json`](checks/l2_vectors.json) |
| Общие векторы L3: SONAME, наборы имён и разбор ELF | [`checks/l3_vectors.json`](checks/l3_vectors.json), [`checks/elf_vectors.json`](checks/elf_vectors.json) |
| Сигнатуры L2 и L3 | [`signatures/l2.json`](../../signatures/l2.json), [`signatures/l3.json`](../../signatures/l3.json) |
| Проверка схемы, примеров и правил | [`checks/check_rules.py`](checks/check_rules.py) |
| Что платформа просит в версии 0.3.0 и зачем | [`next-0.3.0.md`](next-0.3.0.md) |

Примеры отформатированы для чтения. Настоящий вывод ядра записан одной строкой ([правило 1](rules.md#1-запись-json)).

## Что в выводе

```
schema_version   "0.2.1"
scanner          { name: "binoriq", version }
input            { path }                     каталог, который передали ядру
status           "ok" | "partial"
stats            { files_seen, elf_files, files_with_errors }
components[]     найденные компоненты, по id
file_errors[]    ошибки по файлам и каталогам, по path, затем code
```

### Доказательство

У каждого компонента есть хотя бы одно доказательство: где он найден и как.

| Поле | Что это |
|---|---|
| `layer` | какой слой нашёл: `L1`, `L2` или `L3` |
| `kind` | что нашёл: `opkg_record` или `apk_record` (L1), `version_string` (L2), `soname`, `needed` или `symbol_set` (L3; `needed` пока не выводится) |
| `path` | путь внутри входного каталога: через `/`, без ведущего `/`, без частей `.` и `..` |
| `offset` | первый байт находки в исходном файле, или `null`, если одного места нет (у `symbol_set`) |
| `match` | найденный фрагмент, от 1 до 512 символов |
| `match_truncated` | есть только со значением `true`, если `match` обрезан |
| `signature_id` | необязательное: сигнатура из `signatures/l2.json` (L2) или `signatures/l3.json` (L3) |

Все строки, взятые из прошивки (`path`, `input.path`, `match`), записываются одной функцией экранирования. Байты не из UTF-8, обратный слэш, управляющие символы и разделители строк превращаются в `\xNN`, остальное остаётся как есть ([правило 3](rules.md#3-экранирование-строк-из-прошивки)).

### Ошибка по файлу или каталогу

`{path, code, message}`. Решения принимаются по `code`. `message` однозначно определяется `code` ([правило 6](rules.md#6-поле-message)), подробности ядро пишет в stderr.

| `code` | `message` |
|---|---|
| `read_failed` | `cannot read file` |
| `permission_denied` | `permission denied` |
| `parse_failed` | `cannot parse file` |
| `unsupported_format` | `unsupported file format` |
| `too_large` | `file is too large` |
| `timeout` | `processing timed out` |

## Как запускать

```
BINORIQ_SIGNATURES_DIR=/opt/binoriq/signatures binoriq_cli <каталог>
```

- Ровно один аргумент: распакованный каталог. Путь передаётся байтами как есть, нормализовать его не нужно, в `input.path` он попадает экранированным по правилу 3. Другое число аргументов даёт код 2.
- Не от root: при `geteuid() == 0` ядро выходит с кодом 2 ([правило 4.7](rules.md#4-обход-и-ошибки)).
- `BINORIQ_SIGNATURES_DIR` - каталог с сигнатурами той же версии ядра: `signatures/l2.json` (L2) и `signatures/l3.json` (L3). Без переменной ядро ищет `signatures/` по пути к исходникам на машине, где его собрали. В образе платформы этого пути нет, поэтому переменная обязательна, а иначе код 3 (`cannot load signatures`). Сигнатуры - часть ядра, их поставляют вместе с бинарником.
- stdout - только JSON по схеме, при кодах 0 и 1. stderr - для людей: подробности ошибок по файлам (правило 6) и причина кодов 2 и 3. Его не парсят: формат не входит в договор.
- Эталон на Python вызывается так же: `binoriq-ref <каталог>`, вывод в stdout побайтово тот же.

## Коды возврата

| Код | `status` | Значение |
|---|---|---|
| 0 | `ok` | всё разобрано, `file_errors` пуст |
| 1 | `partial` | часть файлов или каталогов не разобралась, они в `file_errors`; найденные компоненты при этом верны |
| 2 | нет | кривой вход: каталога нет, это не каталог, он не читается, плохие аргументы или запуск от root |
| 3 | нет | внутренняя ошибка ядра |

При кодах 0 и 1 в stdout ровно один JSON по этой схеме. При кодах 2 и 3 JSON не гарантируется, причина пишется в stderr. Схема сама проверяет, что `status` равен `ok` тогда и только тогда, когда `file_errors` пуст.

От root тот же вход даёт другой вывод, поэтому ядро от root не запускается: CLI следит за этим сам и выходит с кодом 2 ([правило 4](rules.md#4-обход-и-ошибки)).

## Что изменилось с 0.1.0

Новых полей нет. Версия 0.2.0 строже и точно говорит, как записывать то, что уже было.

| Где | Изменение | Правило |
|---|---|---|
| шаблон пути | `.`, `./x`, `a/./b`, `a//b`, `a/` теперь отклоняются | 4 |
| `components`, `evidence`, `file_errors` | полные дубли отклоняются (`uniqueItems`) | 2 |
| `match` | не может быть пустым | 5 |
| `match_truncated` | только `true`, `false` не принимается | 5 |
| `linkage` | значения `unknown` больше нет: неизвестно, значит поля нет | 5 |
| `message` | фиксированный текст для каждого `code` | 6 |
| строки из прошивки | одно правило экранирования для `path`, `input.path` и `match` | 3 |
| примеры | доказательства в `ok.json` по порядку, тексты ошибок в `partial.json` по таблице | 2, 6 |

## Как проверить

```bash
pip install jsonschema
python3 docs/output-schema/checks/check_rules.py
```
