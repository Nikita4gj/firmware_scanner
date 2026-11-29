# Сигнатуры

Данные для обоих слоёв, общие для C++ и эталона на Python. Каталог задаёт
`BINORIQ_SIGNATURES_DIR`; без переменной берётся `signatures/` из исходников.
В каталоге два файла:

```
signatures/
├── l2.json   строки версий
└── l3.json   SONAME и наборы экспортируемых имён
```

Схемы файлов разные, смешивать их нельзя. Оба корня несут `format_version: 2`;
загрузчик отказывается от другой версии, а не падает на незнакомом поле.

## `l2.json`

Правило 9 в [`docs/output-schema/rules.md`](../docs/output-schema/rules.md).
Список `signatures`: `id`, `component`, `confidence`, `anchor` и `pattern`.
Шаблон имеет ровно одну захватывающую группу — версию. `anchor` — точная
строка внутри каждого совпадения: если её нет в файле, регулярка не
запускается. Схема не знает про примеры: они лежат в
`docs/output-schema/checks/l2_vectors.json`.

## `l3.json`

Правило 10 в [`docs/output-schema/rules.md`](../docs/output-schema/rules.md).
Список `libraries` с полями `component`, `sonames`, `symbol_sets`. Строку
версии L3 не ищет: номер ABI из SONAME даёт диапазон `min..max`, а набор имён —
уверенность по `confidence_thresholds`. Точной версии L3 не выдаёт. Примеры
SONAME лежат в `docs/output-schema/checks/l3_vectors.json`.

Оба файла проверяет `docs/output-schema/checks/check_rules.py`.
