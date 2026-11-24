#pragma once

#include <binoriq/layers/l1/types.hpp>

#include <string>

namespace binoriq::layers::l1 {
    //* Пакетный менеджер, из базы которого взята запись. В report::MatchKind его
    //* переводит build: слой о схеме вывода не знает
    enum class Manager : int
    {
        opkg = 1,
        apk  = 2
    };

    //* Данные пакета, извлечённые из базы пакетного менеджера.
    struct PackageRecord
    {
        Manager     manager;
        std::string name;
        Version     version;
        std::string record;
    };
}
