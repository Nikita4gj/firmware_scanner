#pragma once

#include <otsos/elf/ElfFile.hpp>

#include <ostream>

//* gtest ищет PrintTo через ADL, поэтому каждая функция лежит в пространстве имён своего типа
namespace otsos::elf {
    void PrintTo(const ElfFile::Symbol& symbol, std::ostream* os);
}
