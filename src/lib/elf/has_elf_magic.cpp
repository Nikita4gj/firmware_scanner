#include <binoriq/utility/file.hpp>
#include <binoriq/utility/Fd.hpp>
#include <binoriq/elf/has_elf_magic.hpp>

#include <fcntl.h>
#include <unistd.h>

#include <system_error>
#include <filesystem>
#include <cstring>
#include <cstddef>
#include <cstdint>
#include <cerrno>
#include <vector>

namespace {
    namespace fs = std::filesystem;

    constexpr std::uint8_t ELF_MAGIC[] = {
        0x7F,
        'E',
        'L',
        'F'
    };
}

namespace binoriq::elf {
    bool has_elf_magic(const fs::path& path_to_file, std::error_code& ec)
    {
        ec.clear();

        //* O_NONBLOCK — как в эталоне elf.py: если на месте файла окажется канал,
        //* open и чтение не зависнут. O_NOFOLLOW — ссылки не читаются никогда
        //* (правило 4.8), даже если файл подменили ссылкой уже после обхода
        constexpr int flags = O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW;

        std::error_code open_ec;

        const auto fd = binoriq::utility::open_file(path_to_file, flags, open_ec);

        if(!fd)
        {
            ec = open_ec;
            return false;
        }

        std::vector<std::uint8_t> head(sizeof(ELF_MAGIC));
        std::size_t               read_bytes = 0;

        //* Читать надо именно read(2), как в эталоне: позиции у файла не спрашивается,
        //* а pread на канале даёт ESPIO вместо EAGAIN, и паритет с elf.py не сошёлся бы
        while(read_bytes < sizeof(ELF_MAGIC))
        {
            const ssize_t res = ::read(fd.get(), head.data() + read_bytes,
                                       sizeof(ELF_MAGIC) - read_bytes);

            if(res == 0)
                return false;   //* Файл кончился раньше 4 байт — не ELF и не ошибка

            if(res < 0)
            {
                const int err = errno;

                if(err == EINTR)
                    continue;

                if(err == EAGAIN)
                    return false;   //* Канал без данных, как BlockingIOError в эталоне

                ec = std::error_code(err, std::generic_category());
                return false;
            }

            read_bytes += static_cast<std::size_t>(res);
        }

        return ::memcmp(head.data(), ELF_MAGIC, sizeof(ELF_MAGIC)) == 0;
    }
}
