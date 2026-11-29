# Перенос эталона на C++: выжимка

Этот файл — карта Python-эталона для того, кто переносит его поведение в C++. Он не заменяет контракт: правила, схема и векторы лежат в [`docs/output-schema/`](../docs/output-schema/). Здесь — как именно правила реализованы в Python, в каком порядке читать код и что нельзя потерять при переносе.

Главное правило: **Python — эталон**. Если C++ и Python расходятся, по умолчанию прав Python, а C++ чиним. Исключение — ошибка в самом эталоне: тогда сначала исправляем Python, потом C++.

Если совсем коротко:

- один проход: обход → чтение → L2 → L3 → сборка JSON;
- пути и имена — байты, а не текст в UTF-8;
- у каждой находки своя уверенность; у компонента — максимум, а `layer` — слой первого доказательства;
- L3 привязывается к компоненту L2 того же файла и библиотеки, иначе к диапазону SONAME, иначе к `имя@?`;
- в выводе сортировка идёт по уже экранированным строкам, а не по сырым байтам;
- L3 есть только в Python; `parse_failed` и `needed` пока не выдаются.

Если C++ уже умеет L1/L2, сразу переходите к разделу 4.

## 1. Что где лежит

| Что | Где | Зачем C++ |
|---|---|---|
| Исходники эталона | `reference/src/binoriq_ref/` | переносить алгоритмы |
| Тесты эталона | `reference/tests/` | готовые сценарии и ожидаемые значения |
| Схема вывода | `docs/output-schema/schema.json` | форма JSON |
| Правила | `docs/output-schema/rules.md` | что именно считать |
| Правила кодом | `docs/output-schema/checks/rules.py` | те же правила, но исполняемые |
| Общие векторы | `docs/output-schema/checks/*_vectors.json` | вход и ожидаемый результат для обеих реализаций |
| Сигнатуры L2 | `signatures/l2.json` | данные, не код |
| Сигнатуры L3 | `signatures/l3.json` | данные, не код |
| Деревья для сверки | `testdata/make_trees.py`, `testdata/compare.py` | побайтовое сравнение C++ и Python |

Модули и их аналоги в C++:

| Python | Строк | C++ |
|---|---:|---|
| `cli.py` | 122 | `src/lib/cli/run.cpp`, `check_root` в `report/report_path.cpp` |
| `scan.py` | 122 | `src/lib/scan/scan.cpp` |
| `walk.py` | 116 | `src/lib/walk/list_files.cpp` |
| `files.py` | 35 | `read_limited` в `src/lib/utility/file.cpp` |
| `elf.py` | 275 | `src/lib/elf/elf_magic.cpp`, `src/lib/elf/ElfFile.cpp` |
| `opkg.py` | 141 | `src/lib/detect/l1/opkg.cpp` |
| `signatures.py` | 100 | `src/lib/detect/l2/signatures.cpp` |
| `symbols.py` | 169 | `src/lib/detect/l3/symbols.cpp` (L3 в C++ ещё не перенесён) |
| `report.py` | 381 | `src/lib/report/*.cpp` |

## 2. Общая схема

```
binoriq-ref <каталог>
  └─ cli.run()
      └─ cli.main()
          ├─ проверить аргументы и root
          ├─ загрузить сигнатуры L2 и L3
          ├─ scan(root)
          │   ├─ walk.list_files(root)
          │   ├─ для каждого файла:
          │   │   ├─ elf.has_elf_magic()
          │   │   ├─ files.read_limited()
          │   │   ├─ signatures.find()              → L2
          │   │   └─ elf.read_dynamic() → symbols.find() → L3
          │   └─ для каждой базы opkg:
          │       └─ opkg.read_status() → parse_status() → L1
          ├─ report.build(root, result)
          │   ├─ file_errors()
          │   ├─ components()                       → слияние L1/L2/L3
          │   └─ dump()                             → канонический JSON
          └─ stdout, stderr, код 0/1/2/3
```

Ключевые структуры, которые удобно завести и в C++:

| Структура | Поля |
|---|---|
| `WalkResult` | `files: list[bytes]`, `errors: list[WalkError]` |
| `WalkError` | `path: bytes`, `code: str`, `detail: str` (detail только для stderr) |
| `Package` | `name`, `version`, `offset`, `record: bytes` |
| `Signature` (L2) | `id`, `name`, `confidence`, скомпилированный шаблон |
| `Hit` (L2) | `signature`, `version`, `offset`, `match: bytes` |
| `Dynamic` (L3) | `soname`, `soname_offset`, `exports: set[bytes]` |
| `SonameSignature` | `id`, `name`, `confidence`, шаблон, `versions` |
| `SymbolSet` | `id`, `name`, `symbols: set[bytes]`, `levels` |
| `Hit` (L3) | `signature_id`, `name`, `kind`, `confidence`, `version_range`, `offset`, `match`, `symbols` |
| `ScanResult` | `files`, `elf`, `packages`, `hits`, `l3_hits`, `errors`, `stats` |

## 3. Модули

### 3.1. `scan.py` — оркестрация

`scan(root, signatures=None, l3_signatures=None)` — один проход по дереву:

1. Если сигнатуры не переданы, загрузить L2 (`signatures.load`) и L3 (`symbols.load`).
2. `walk.list_files(root)`. Ошибка корня летит наружу — это код 2.
3. Ошибки обхода скопировать в общий аккумулятор.
4. Для каждого файла из `walked.files` (уже по возрастанию сырых байтов):
   - `has_elf_magic(os.path.join(root, rel))`; `OSError` — ошибка на путь;
   - если это ELF:
     - добавить путь в `elf`;
     - `read_limited` с пределом L2 (512 МиБ);
     - `OSError` — ошибка на путь, `TooLargeError` — `too_large`;
     - иначе `l2.find(data, signatures)` и `elf.read_dynamic(data)` → `l3.find(...)`;
     - `read_dynamic` вернул `None` — у файла нет находок L3, это не ошибка;
   - если путь — база opkg (`is_status`):
     - `read_status` → `parse_status`;
     - ошибки чтения и `too_large` — так же, как у ELF;
     - найденные пакеты — в `packages` вместе с путём базы.
5. `stats`:
   - `files_seen = len(walked.files)`;
   - `elf_files = len(elf)`;
   - `files_with_errors =` число уникальных путей в ошибках, включая каталоги.
6. Вернуть `ScanResult` с `files`, `elf`, `packages`, `hits`, `l3_hits`, `errors`, `stats`.

Ключевое: ELF читается один раз, и L2 с L3 видят одни и те же байты. База opkg читается отдельно.

### 3.2. `walk.py` — обход дерева

Вход — корень байтами. Пути внутри дерева тоже байты, не `str`: имя файла в прошивке может быть не в UTF-8.

Алгоритм:

1. Стек пар `(полный_путь, путь_от_корня)`. У корня путь от корня пустой.
2. `os.scandir(full)`.
3. Для каждой записи:
   - символическая ссылка — пропустить, не открывать и не обходить;
   - каталог (`follow_symlinks=False`) — положить в стек;
   - обычный файл (`follow_symlinks=False`) — добавить в `files`;
   - остальное (канал, сокет, устройство) — молча пропустить.
4. Ошибка открытия или чтения вложенного каталога — запись в `errors`, обход продолжается. Что успели прочитать до сбоя, остаётся.
5. Ошибка самого корня — исключение наружу: CLI превращает её в код 2. Путь `.` в `file_errors` запрещён схемой, поэтому корень не становится обычной ошибкой.

Коды ошибок:

- `PermissionError` (EACCES и EPERM) → `permission_denied`;
- любая другая `OSError` → `read_failed`;
- текст для stderr — только `exc.strerror`, без номера и пути.

Внутренний порядок:

- `files` сортируются по сырым байтам;
- ошибки — по `(path, code)`, тоже по сырым байтам;
- несколько текстов на одну пару `(path, code)` склеиваются через `; ` по алфавиту.

Важно: порядок в выводе **другой** — по уже экранированным строкам. Его наводит `report.py` в самом конце. Сырой `0xFF` идёт после `a`, а готовый `\xff` — раньше, потому что `\` (0x5C) меньше `a` (0x61).

### 3.3. `files.py` — чтение с пределом

`read_limited(path, limit)`:

1. `os.open` с флагами `O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW`.
2. `fstat`: если размер больше `limit` — `TooLargeError` до чтения.
3. Читать циклом до EOF, считая общий размер. Если после очередной порции больше `limit` — `TooLargeError`.
4. `OSError` летит наружу, вызывающий пишет ошибку на путь.

Пределы:

- база opkg — 16 МиБ;
- ELF — 512 МиБ.

`O_NONBLOCK` нужен, чтобы `open` не завис на канале. `O_NOFOLLOW` — чтобы файл не подменили ссылкой уже после обхода.

### 3.4. `elf.py` — ELF и LIEF

Две разные операции:

- `has_elf_magic(path)` — только первые 4 байта, дешёвая проверка для обхода;
- `parse_elf(path)` / `parse_data(path, data)` — полный разбор через LIEF.

`has_elf_magic`:

- открыть с теми же флагами;
- прочитать 4 байта;
- файл короче 4 байт или `BlockingIOError` → `False`, это не ошибка;
- иначе сравнить с `7F 45 4C 46`.

`_read_elf_file(path)` — как `read_elf_file` в `ElfFile.cpp`:

1. `open`, `fstat`.
2. Каталог → `IsADirectoryError` (на Linux `open` каталога проходит, поэтому проверка по `fstat`).
3. Не обычный файл → `None` (это не ELF и не ошибка).
4. Размер меньше 4 → `None`.
5. Прочитать 4 байта; не магия → `None`.
6. **После** проверки магии: размер больше 512 МиБ → `TooLargeError`. Большой файл без магии — просто не ELF.
7. Прочитать ровно `st_size` байт через `pread`; если файл вырос, хвост не читается.

`parse_data`:

1. `lief.ELF.parse(data, config)`.
2. Настройки LIEF как в C++: `parse_relocations=False`, `parse_dyn_symbols=True`, `parse_symtab_symbols=False`, `parse_symbol_versions=True`, `parse_notes=False`, `parse_overlay=False`. Логи LIEF выключены.
3. Проверки после разбора, как в `ElfFile.cpp`:
   - `binary is None` → `ParseFailedError`;
   - класс `NONE` → `ParseFailedError`;
   - число сегментов не равно `e_phnum` → `ParseFailedError`;
   - есть `DYNAMIC`, но нет `dynamic_entries` → `ParseFailedError`.
4. SONAME: взять `DT_SONAME`; имя привести к `bytes`.
5. Смещение SONAME:
   - взять `DT_STRTAB`;
   - `virtual_address_to_offset(strtab.value)` → `base`;
   - если `base` не int, `base >= len(data)` или `entry.value >= len(data) - base` → смещения нет;
   - `offset = base + entry.value`;
   - если байты по смещению не равны имени — смещения нет.
6. Экспорты и импорты: обойти `dynamic_symbols`; `sym.exported` → exports, `sym.imported` → imports. Имя и версия символа — байтами.

`read_dynamic(data)` — то, что нужно L3:

- `parse_data(b"", data)`;
- `ParseFailedError` → `None` (для L3 это не ошибка, а «доказательств нет»);
- SONAME берётся, только если `soname_offset` не `None`;
- экспорты — непустые имена, `frozenset`;
- возвращает `Dynamic(soname, soname_offset, exports)`.

`DT_NEEDED` и импорты в вывод пока не идут. Вид `needed` в схеме зарезервирован.

### 3.5. `opkg.py` — L1

База — файл `usr/lib/opkg/status` в любом месте дерева: путь равен этому или заканчивается на `/usr/lib/opkg/status`.

Разбор записи:

1. Запись — подряд идущие непустые строки, разделитель — пустая строка. Пустая строка — из символов ` \t\n\v\f\r`. Последняя строка без `\n` тоже считается.
2. Поля: `Package`, `Version`, `Status`, `ABIVersion`. Строки продолжения (начинаются с пробела) полями не считаются.
3. Поле встретилось дважды → запись пропускается.
4. Нет `Package`, `Version` или `Status` → пропускается.
5. `Status` делится на слова; нужно минимум три, третье должно быть `installed`. «Ставили, но не доставили» — не компонент.
6. `ABIVersion`: если непустой и имя пакета длиннее и заканчивается на него — суффикс отрезается. `libubus20250102` + ABI `20250102` → `libubus`.
7. `Version`: эпоха до первого `:` отрезается, ревизия после последнего `-` отрезается.
8. Имя — `[A-Za-z0-9+._-]+`, версия — `[A-Za-z0-9+._~-]+`. Не подошло → запись пропускается.
9. Имя пакета переводится в нижний регистр.

`Package`:

- `name` — нижний регистр, без ABI-суффикса;
- `version` — без эпохи и ревизии;
- `offset` — первый байт записи;
- `record` — байты от начала записи до конца последней из строк `Package` и `Version`.

Плохая запись пропускается молча. Ошибка — только сам файл: не прочитался или больше 16 МиБ.

### 3.6. `signatures.py` — L2

Файл: `signatures/l2.json` в корне репозитория или `BINORIQ_SIGNATURES_DIR/l2.json`.

Загрузка:

- корень — ровно поля `format_version` (2) и `signatures`;
- у правила ровно поля `id`, `component`, `confidence`, `anchor`, `pattern`;
- шаблон компилируется над байтами, ровно одна захватывающая группа;
- `anchor` переводится из `\xNN` и `\\` в байты; пустой якорь запрещён;
- `id` уникальны;
- ошибка загрузки → `SignatureError` → CLI код 3.

Поиск `find(data, signatures)`:

- если якоря нет в файле, регулярка этой сигнатуры не запускается;
- для каждой такой сигнатуры — все непересекающиеся совпадения слева направо (`finditer`);
- версия — группа 1;
- версия должна быть непустой и подходить под `[A-Za-z0-9+._~-]+`;
- из совпадений одной сигнатуры с одной и той же версией в одном файле остаётся первое;
- `Hit`: сигнатура, версия, `offset` первого байта совпадения целиком, `match` — всё совпадение.

Шаблоны — не произвольный regex, а подмножество, одинаково понимаемое Python `re`, RE2 и PCRE2. Проверка — `check_pattern` в `docs/output-schema/checks/rules.py`. В C++ можно использовать любой из трёх движков, но только на этом подмножестве. Автомат по якорям (Ахо-Корасик) — только фильтр: он даёт сигнатуры, чей якорь есть в файле, вывод от этого не меняется.

### 3.7. `symbols.py` — L3

Файл: `<каталог сигнатур>/l3.json`.

Корень — ровно поля `format_version` (2) и `libraries`. Библиотека — ровно поля `component`, `sonames`, `symbol_sets`, хотя бы один список не пуст.

SONAME-сигнатура:

- `id`, `pattern`, `confidence`, `versions`;
- шаблон — то же подмножество, ровно одна группа (номер ABI);
- `versions`: номер ABI → `(min, max)`;
- `confidence`: `high`, `medium`, `low`.

Набор имён:

- `id`, `symbols`, `confidence_thresholds`;
- `symbols` — имена C, по возрастанию, без повторов;
- `confidence_thresholds` — пороги для `high`, `medium`, `low`, хотя бы один;
- порог — целое от 1 до числа имён;
- чем выше уверенность, тем выше порог: `high > medium > low`.

Поиск `find(dynamic, signatures)`:

1. Если SONAME есть, для каждой SONAME-сигнатуры (по возрастанию `id`) — `fullmatch` по всему SONAME.
2. Группа шаблона — номер ABI. Если номер есть в `versions`, у находки диапазон, иначе диапазона нет.
3. `Hit`: `kind="soname"`, `confidence` из сигнатуры, `offset=dynamic.soname_offset`, `match=SONAME`.
4. Потом наборы имён (по возрастанию `id`): найденные — пересечение `symbols` с `exports`, отсортированное.
5. Уверенность — первая ступень в порядке `high → medium → low`, чей порог не больше числа найденных. Ни один порог не выполнен — находки нет.
6. `Hit`: `kind="symbol_set"`, `confidence` из ступени, `offset=None`, `match=b""`, `symbols=найденные имена`.

### 3.8. `report.py` — контракт и сборка JSON

Это самый важный для совместимости модуль. Здесь нельзя «примерно так»: порядок, экранирование и обрезка должны совпадать байт в байт.

#### Экранирование

Сырые байты декодируются как UTF-8 с `surrogateescape`. Каждый байт, не сложившийся в UTF-8, становится символом `U+DC80..U+DCFF`; исходный байт — код минус `0xDC00`.

Единица вывода:

- surrogate-байт → `\xNN` одного исходного байта;
- обратный слэш, C0-управляющие `0x00..0x1F`, DEL `0x7F`, а также `U+0085`, `U+2028`, `U+2029` → `\xNN` для каждого байта их UTF-8;
- остальное — символ как есть.

`escape(raw)` — просто склейка единиц.

`escape_truncated(raw, 512)`:

- добавлять целые единицы, пока суммарная длина в символах не превысит 512;
- если следующая единица не влезает — остановиться и вернуть `truncated=True`;
- `\xNN` и разделитель строки целиком никогда не режутся пополам.

`symbol_set_match(names, 512)`:

- пустые имена пропустить;
- каждое имя экранировать;
- уникальные готовые строки отсортировать;
- склеить через `\n`;
- добавлять целые имена, пока влезает;
- если не влезает первое имя — обрезать его по единицам, как обычный `match`;
- если не влезает очередное имя — остановиться, `truncated=True`.

Важно: сортировка идёт по **готовым экранированным** строкам, а не по сырым байтам.

`match_truncated` пишется только со значением `true`. Если не обрезано — поля нет.

#### Доказательства

| Слой | `kind` | `offset` | `match` |
|---|---|---|---|
| L1 | `opkg_record` | начало записи | запись от начала до конца последней из `Package`/`Version` |
| L2 | `version_string` | начало совпадения | всё совпадение |
| L3 SONAME | `soname` | `soname_offset` | SONAME |
| L3 набор имён | `symbol_set` | `null` | найденные имена через `\n` |

У L2 и L3 есть `signature_id`. У L1 его нет.

Ключ порядка доказательств:

```text
(layer, path, (offset is not None, offset or 0), kind, match,
 signature_id or "", match_truncated or False)
```

- `offset: null` раньше любого числа;
- отсутствующий `signature_id` раньше любого;
- отсутствующий `match_truncated` равен `false` и раньше `true`;
- сравнение строк — побайтово в UTF-8.

#### `file_errors`

- уникальность по `(экранированный path, code)`;
- `message` — фиксированный текст для `code`:

| `code` | `message` |
|---|---|
| `read_failed` | `cannot read file` |
| `permission_denied` | `permission denied` |
| `parse_failed` | `cannot parse file` |
| `unsupported_format` | `unsupported file format` |
| `too_large` | `file is too large` |
| `timeout` | `processing timed out` |

- сортировка по `(path, code, message)`.

Сейчас реально выдаются только `read_failed`, `permission_denied` и `too_large`. `parse_failed` не выдаётся: если LIEF не разобрал ELF, у файла просто нет находок L3. `unsupported_format` и `timeout` тоже не выдаются.

#### Слияние слоёв

Каждая находка даёт цель:

- L1: `(name, version, None)`, уверенность всегда `high`;
- L2: `(name, version, None)`, уверенность из сигнатуры;
- L3: цель определяется отдельно (см. ниже), уверенность из SONAME-сигнатуры или из порога набора.

`id` компонента:

```text
name@version        если version есть
name@min..max       если есть диапазон
name@?              если версии нет
```

L3-находки группируются по `(путь, name)`. Для группы цель выбирается так:

1. Если L2 в этом же файле нашёл версию этой же библиотеки — цели L2 `name@version`, по одной на каждую версию. L3 их подтверждает.
2. Иначе — цели по диапазонам из SONAME-находок группы, по одной на диапазон.
3. Иначе — `name@?`.

Важная деталь текущего поведения: каждой выбранной цели добавляются **все** находки группы L3. Если у группы несколько диапазонов, доказательства попадут в каждый диапазон. C++ должен повторить это поведение, пока правило не изменено.

Слияние по `id`:

```text
для каждой находки:
    key = id(цель)
    если key новый:
        best = "low"
        evidence_by_key = {}
    если ранг(confidence) > ранг(best):
        best = confidence
    evidence_by_key[evidence_key(evidence)] = evidence

для каждого key:
    evidence = отсортировать evidence_by_key по evidence_key
    layer = evidence[0].layer
    confidence = best
```

Ранги: `low=0`, `medium=1`, `high=2`.

То есть:

- `confidence` компонента — максимум по всем находкам, независимо от слоя;
- `layer` компонента — слой первого доказательства, потому что ключ сортировки начинается с `layer`, а `"L1" < "L2" < "L3"`.

Примеры:

| Находки | `layer` | `confidence` |
|---|---|---|
| L1 high + L2 medium | L1 | high |
| L2 medium + L3 SONAME high | L2 | high |
| L2 low + L3 набор имён high | L2 | high |
| только L3 SONAME medium | L3 | medium |
| только L3 набор имён low | L3 | low |

`layer` не выбирается по тому, кто дал максимальную уверенность. Это два независимых поля: `layer` отвечает «откуда компонент взялся», `confidence` — «насколько мы уверены в версии».

#### Сборка и запись JSON

`build`:

```json
{
  "schema_version": "0.2.1",
  "scanner": {"name": "binoriq", "version": "0.1.0"},
  "input": {"path": "..."},
  "status": "ok" | "partial",
  "stats": {"files_seen": 0, "elf_files": 0, "files_with_errors": 0},
  "components": [],
  "file_errors": []
}
```

- `input.path` — корень как передали, без нормализации, только экранирован;
- `status: "partial"` тогда и только тогда, когда `file_errors` не пуст;
- `components` — по возрастанию `id`;
- `evidence` — по `evidence_key`.

`dump`:

- `json.dumps(sort_keys=True, separators=(",", ":"), ensure_ascii=False)`;
- один перевод строки в конце;
- UTF-8.

В C++ то же даёт `j.dump(-1, ' ', false) + "\n"`.

### 3.9. `cli.py` — границы процесса

1. Аргументы приходят байтами (`os.fsencode`), потому что путь может быть не в UTF-8.
2. Ровно один аргумент, иначе stderr и код 2.
3. `geteuid() == 0` → stderr и код 2.
4. Загрузить L2 и L3. `SignatureError` → stderr `cannot load signatures: ...`, код 3.
5. `check_root`:
   - `stat` идёт по ссылке: ссылка в самом корне проходится;
   - корень должен быть каталогом и открываться через `scandir`.
6. `scan`; `OSError` → код 2.
7. Подробности ошибок — в stderr до JSON.
8. `build` + `dump`, запись в stdout мимо буфера. Ошибка записи → код 3.
9. Код 0, если `status == "ok"`, иначе 1.
10. Любое необработанное исключение → traceback в stderr, код 3.

stdout — только JSON при кодах 0 и 1. stderr не входит в контракт и с C++ не сравнивается.

## 4. Если C++ уже умеет L1/L2

Для L3 нужно добавить:

1. Загрузку `signatures/l3.json` с теми же проверками, что `check_l3_file`.
2. Из разбора ELF — `soname`, `soname_offset`, `exports` (см. `elf.read_dynamic`).
3. `symbols.find`: SONAME `fullmatch`, диапазон по ABI, пересечение экспортов, выбор уверенности по порогам.
4. Доказательства `kind: "soname"` и `kind: "symbol_set"`.
5. Привязку L3 к компонентам L2 того же файла и библиотеки, иначе к диапазону, иначе к `name@?`.
6. Слияние по `id` с правилами `layer`/`confidence` из раздела 3.7.
7. Тесты на `l3_vectors.json` и `elf_vectors.json`.

Пока L3 в C++ нет, `parse_failed` не выводится и `needed` не выводится. Не добавляйте их «заодно»: C++ начнёт расходиться с эталоном.

## 5. Порядок переноса

1. `files.py` + `walk.py` — чтение и обход.
2. `elf.py` — магия, чтение, LIEF, `Dynamic`.
3. `opkg.py` — L1.
4. `signatures.py` — L2.
5. `report.py` — экранирование, обрезка, порядок, `file_errors`.
6. `report.py` — слияние компонентов L1/L2.
7. `symbols.py` + L3 в `report.py`.
8. `cli.py` — коды возврата и границы.

После каждого шага — прогон общих векторов и `testdata/`.

## 6. Грабли

- **Байты, а не UTF-8.** Пути, имена символов, SONAME и `match` — байты. Строки в JSON — уже экранированный результат.
- **Два разных порядка.** Внутри — сырые байты. В выводе — готовые экранированные строки. Это не одно и то же.
- **`match` считается в символах, не в байтах.** В C++ нельзя брать `std::string::size()`.
- **`\xNN` не режется.** Обрезка только по целым единицам.
- **`match_truncated` только `true`.** Отсутствие поля — это `false`.
- **Пустой `match` запрещён.**
- **`offset: null` раньше чисел.** В C++ это делает `std::optional`.
- **`signature_id` отсутствует у L1.** Отсутствие раньше любого значения.
- **Сортировка массивов — по готовым значениям.** Не по внутренним структурам.
- **LIEF закреплён на 1.0.0.** Другая версия может разобрать файл иначе.
- **LIEF-настройки и пост-проверки должны совпадать с C++.** Иначе один файл даст разные `Dynamic`.
- **SONAME смещение проверяется по байтам.** LIEF может взять строку из `.dynstr`; тогда для L3 SONAME нет.
- **`parse_failed` не выдаётся.** Не разобрался ELF — нет находок L3, но это не ошибка.
- **`needed` не выдаётся.** Вид в схеме зарезервирован.
- **L1 всегда `high`.** Это не эвристика, а база установленных пакетов.
- **`layer` — не слой максимальной уверенности.** Это слой первого доказательства.
- **stderr не сравнивается.** Его формат — для людей.
- **От root ядро не работает.** Код 2.

## 7. Как проверить перенос

```bash
cd reference
uv sync --locked
uv run pytest -q
uv run ruff check .
uv run ruff format --check .
cd ..
python3 docs/output-schema/checks/check_rules.py
```

Ожидаемо: 471 тест, чисто, 206 проверок контракта.

Деревья и сравнение:

```bash
python3 testdata/make_trees.py /tmp/trees
reference/.venv/bin/python testdata/compare.py \
    --skip l3_ \
    --cpp build/default/bin/Release/binoriq_cli \
    --ref "reference/.venv/bin/python -m binoriq_ref" /tmp/trees
```

Когда L3 в C++ будет готов, `--skip l3_` убирается: деревья `l3_*` тоже должны совпасть побайтово.

## 8. Что читать дальше

1. [`reference/README.md`](README.md) — карта модулей и соответствие C++.
2. [`docs/output-schema/rules.md`](../docs/output-schema/rules.md) — полные правила.
3. [`docs/output-schema/checks/rules.py`](../docs/output-schema/checks/rules.py) — те же правила кодом.
4. [`reference/tests/`](tests/) — сценарии по каждому пункту правил.
5. [`docs/output-schema/checks/*_vectors.json`](../docs/output-schema/checks/) — общие входы и ожидаемые результаты.
