#pragma once

#include <sys/types.h>

#include <string_view>
#include <iosfwd>
#include <span>

//* Запуск ядра: путь, как его передали в командной строке, к одному JSON в поток
namespace binoriq::cli {
    //* Один непустой аргумент: распакованный каталог прошивки (docs/output-schema/rules.md,
    //* правило 4). JSON ядро печатает в out, причину отказа в err. args: argv без
    //* имени программы. Возврат: 0 при status ok, 1 при partial, 2 при кривом входе
    //* или запуске от root, 3 при внутренней ошибке ядра (исключение, причина в err).
    //* При 2 и 3 JSON не гарантируется. Root определяется по действующему uid
    //* процесса (::geteuid()): от него же идут проверки прав на файлы
    [[nodiscard]] int run(std::span<const std::string_view> args, std::ostream& out, std::ostream& err);
}

//* Внутреннее устройство cli: в коде ядра не вызывается
namespace binoriq::cli::detail {
    //* То же, что run, но проверка root смотрит на переданный euid (0 означает
    //* root, правило 4.7). Файлы при этом читаются от настоящего euid процесса,
    //* поэтому значение, отличное от ::geteuid(), годится только для тестов
    //* ветки отказа под root
    [[nodiscard]] int run(std::span<const std::string_view> args, std::ostream& out, std::ostream& err,
                          uid_t euid);
}
