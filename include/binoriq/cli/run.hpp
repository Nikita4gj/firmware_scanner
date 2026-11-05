#pragma once

#include <iosfwd>
#include <span>
#include <string_view>

//* Запуск ядра: путь, как его передали в командной строке, к одному JSON в поток
namespace binoriq::cli {
    //* Один аргумент — распакованный каталог прошивки (docs/output-schema/rules.md,
    //* правило 4): JSON ядро печатает в out, причина отказа — в err. args — argv без
    //* имени программы. Возврат: 0 — status ok, 1 — partial, 2 — кривой вход или
    //* запуск от root, JSON в этих случаях не гарантируется
    [[nodiscard]] int run(std::span<const std::string_view> args, std::ostream& out, std::ostream& err);
}
