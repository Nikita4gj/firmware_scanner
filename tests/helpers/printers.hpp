#pragma once

#include <binoriq/elf/ElfFile.hpp>
#include <binoriq/walk/Walk.hpp>

#include <ostream>

//* gtest ищет PrintTo через ADL, поэтому каждая функция лежит в пространстве имён своего типа
namespace binoriq::elf {
    void PrintTo(const ElfFile::Symbol& symbol, std::ostream* os);
}

namespace binoriq::walk {
    void PrintTo(const WalkError& error, std::ostream* os);
}
