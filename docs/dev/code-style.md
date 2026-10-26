# Оформление кода

## Порядок объявлений в классе

Класс состоит из трёх секций, всегда в этом порядке:

1. `private` с типами и методами для внутреннего использования;
2. `public` с интерфейсом класса;
3. `private`, где лежат только поля.

Первая секция стоит выше `public` не ради вкуса. Если тип встречается в объявлении члена класса (в параметре, результате, поле или `using`), он должен быть объявлен выше по тексту. Весь класс видят только тела методов, аргументы по умолчанию и инициализаторы полей ([class.mem], «complete-class context»). Например, `ElfFile::SecretToken` нужен в объявлении конструктора, поэтому он объявлен до `public`. Если внутренних типов и методов нет, первой секции нет, как у `Fd`.

### Зоны

Внутри секции объявления сгруппированы в зоны, у каждой зоны есть подпись. Зоны идут в таком порядке:

| Подпись | Что в зоне |
|---|---|
| `//* Типы` | вложенные структуры, затем псевдонимы `using` |
| `//* Константы` | `static constexpr` |
| `//* Создание и копирование` | конструкторы, копирование и перемещение, деструктор, фабрики вроде `create` |
| `//* Доступ` | методы, которые только возвращают данные объекта |
| `//* Методы` | остальные методы |
| `//* Поля` | поля, только в последней секции `private` |

Структуры стоят выше псевдонимов, потому что псевдоним может на них ссылаться: `using exports_t = std::vector<Symbol>`. Если зона пустая, её подпись не пишется.

Подпись стоит на отдельной строке, за ней идёт пустая строка. Комментарий к конкретному объявлению пишется вплотную над ним. Так подпись зоны не путается с пояснением:

```cpp
class ElfFile
{
    private:
        //* Типы

        struct SecretToken { explicit SecretToken() = default; };

    public:
        //* Типы

        struct Symbol
        {
            std::string name;
            std::string version_name;
        };

        using exports_t = std::vector<Symbol>;

        //* Константы

        //* Начинается с '\0': имя из таблицы строк ELF обрывается на первом '\0'
        static constexpr std::string_view NO_SONAME{"\0no soname", 10};

        //* Создание и копирование

        explicit ElfFile(std::filesystem::path path_to_elf, SecretToken token) noexcept;

        [[nodiscard]] static std::optional<ElfFile> create(std::filesystem::path path_to_elf, std::error_code& ec);

        //* Доступ

        [[nodiscard]] const exports_t& exports() const noexcept;

    private:
        //* Поля

        exports_t exports_;
};
```

### Откуда этот порядок

Порядок зон близок к [Declaration Order](https://google.github.io/styleguide/cppguide.html#Declaration_Order) из Google C++ Style Guide. Главное отличие в том, что внутренние типы вынесены в отдельную секцию над `public`. Подписи зон сделаны по образцу описаний классов в стандарте, например [vector.overview](https://eel.is/c++draft/vector.overview), где объявления сгруппированы по назначению: `// types`, `// construct/copy/destroy`, `// element access`.

## Порядок include

Все заголовки подключаются в угловых скобках, в том числе свои: `<otsos/...>`, в тестах `<helpers/...>`. Группы разделены пустой строкой и идут в таком порядке:

1. свои: `otsos/`, в тестах ещё `helpers/`;
2. сторонние библиотеки: `LIEF/`, `gtest/`;
3. POSIX: `sys/...`, `unistd.h`, `fcntl.h`;
4. стандартная библиотека.

Внутри группы строки идут по убыванию длины пути в скобках, при равной длине порядок любой. Подключается то, что используется в файле, а не общий заголовок библиотеки: вместо `<LIEF/LIEF.hpp>` нужные `<LIEF/ELF/...>`. Так файл собирается быстрее: у `ElfFile.cpp` разбор заголовков занял 1,0 с вместо 1,75 с.

```cpp
#include <otsos/elf/ElfErrors.hpp>
#include <otsos/elf/ElfFile.hpp>
#include <otsos/utility/Fd.hpp>

#include <LIEF/ELF/Parser.hpp>
#include <LIEF/logging.hpp>

#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>

#include <system_error>
#include <filesystem>
#include <cstring>
#include <vector>
```

## Форматирование

- Отступ 4 пробела, тело пространства имён тоже с отступом.
- Фигурная скобка `namespace` стоит на той же строке. У классов, функций, `if`, циклов и `switch` она на следующей строке.
- `if(`, `while(`, `for(`, `switch(` пишутся без пробела перед скобкой.
- Однотипные объявления выровнены столбцами: имена методов и `const noexcept`, знак `=` в соседних `using`, типы и имена полей.
- В конце строк нет пробелов, файл заканчивается переводом строки.
- Агрегаты заполняются назначенными инициализаторами: `{ .files = {}, .errors = std::move(errors) }`.

## Именование

| Что | Как | Пример |
|---|---|---|
| классы, структуры, `enum class` | PascalCase | `ElfFile`, `WalkResult`, `ElfErrors` |
| функции, методы, переменные, параметры, значения enum | snake_case | `list_files`, `path_to_root`, `parse_failed` |
| закрытые поля | snake_case с `_` на конце | `path_to_elf_`, `fd_` |
| открытые поля структур, защищённые поля фикстур | snake_case без `_` | `WalkError::path`, `path_to_root` |
| константы в пространстве имён, `static constexpr`-члены класса | UPPER_SNAKE | `MAX_FILE_SIZE`, `ElfFile::NO_SONAME`, `ROOT_CASES` |
| псевдонимы-члены класса | snake_case с `_t` | `ElfFile::exports_t` |
| псевдонимы на уровне пространства имён | PascalCase | `walk::Files`, `walk::Errors` |
| пространства имён | `otsos::<модуль>` | `otsos::elf`, `otsos::walk` |

Константы внутри функций и значения enum пишутся в snake_case, как переменные: `flags`, `ElfErrors::parse_failed`. Префикс `k` из Google Style Guide не используется.

Файл называется так же, как его главная сущность, и по тем же правилам: файл с классом или типами в PascalCase (`ElfFile.hpp`, `Walk.hpp`), файл со свободными функциями в snake_case (`list_files.hpp`, `report_path.hpp`). Файл тестов повторяет имя файла кода: `ElfFile_tests.cpp`.

Вспомогательные функции и константы `.cpp` лежат в безымянном пространстве имён. Длинные пространства имён сокращаются псевдонимами: `namespace fs = std::filesystem;`, `namespace lief = LIEF::ELF;`. Псевдоним не должен совпадать с нашим пространством имён: внутри `otsos::elf` запись `elf::` нашла бы `otsos::elf`, а не псевдоним.

В коде библиотеки `using namespace` не используется: по имени должно быть видно, откуда оно. В тестах `using namespace` допустим для своих пространств имён внутри безымянного: `using namespace otsos::test;`, `using enum std::errc;`.
