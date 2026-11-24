#pragma once

#include <binoriq/layers/l1/types.hpp>

#include <string_view>

namespace binoriq::layers::l1 {
    //* Извлекает чистую версию апстрима из строки версии пакета.
    //* Отсекает эпоху (всё до первого ':') и ревизию сборщика (всё после последнего '-').
    //* Возвращает: версию апстрима (например, "1:2.80-16" -> "2.80", "3.0.5-r3" -> "3.0.5"),
    //* либо nullopt, если version пустая или после отрезания эпохи и ревизии ничего не осталось ("-16", "1:").
    [[nodiscard]] Version extract_upstream_version(std::string_view version);
}
