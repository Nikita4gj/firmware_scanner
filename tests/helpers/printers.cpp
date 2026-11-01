#include <helpers/printers.hpp>

#include <gtest/gtest.h>

#include <ostream>

namespace otsos::elf {
    //* PrintToString берёт строку в кавычки и экранирует её: у NO_VERSION первый байт '\0',
    //* и без экранирования он бы молча пропал из вывода
    void PrintTo(const ElfFile::Symbol& symbol, std::ostream* os)
    {
        *os << "{ name: " << ::testing::PrintToString(symbol.name)
            << ", version: " << ::testing::PrintToString(symbol.version_name) << " }";
    }
}

namespace otsos::walk {
    void PrintTo(const WalkError& error, std::ostream* os)
    {
        *os << "{ path: " << error.path << ", error: " << error.ec.message() << " }";
    }
}
