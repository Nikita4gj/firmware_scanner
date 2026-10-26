#include <otsos/elf/ElfFile.hpp>
#include <otsos/utility/Fd.hpp>

#include <unistd.h>
#include <fcntl.h>

#include <system_error>
#include <filesystem>
#include <cstring>
#include <cerrno>

namespace {
    namespace fs = std::filesystem;

    constexpr std::byte ELF_MAGIC[] = {
        std::byte{0x7F}, 
        std::byte{'E'}, 
        std::byte{'L'}, 
        std::byte{'F'}
    };

    bool check_valid_elf(const fs::path& path_to_elf, std::error_code& ec)
    {
        const int raw_fd   = ::open(path_to_elf.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
        const int open_err = errno;

        otsos::utility::Fd fd(raw_fd);

        if(!fd) [[unlikely]]
        {
            ec = std::error_code(open_err, std::generic_category());
            return false;
        }

        std::byte buffer[4];

        size_t read_bytes = 0;

        while(read_bytes < sizeof(buffer))
        {
            ssize_t res = ::read(fd.get(), buffer + read_bytes, sizeof(buffer) - read_bytes);

            if(res == 0)
                return false;

            if(res < 0)
            {
                if(errno == EINTR)
                    continue;
                else if(errno == EAGAIN)
                    return false;

                ec = std::error_code(errno , std::generic_category());
                return false;
            }

            read_bytes += static_cast<size_t>(res);
        }

        return std::memcmp(buffer, ELF_MAGIC, sizeof(buffer)) == 0;
    }
}

namespace otsos::elf {
    ElfFile::ElfFile(fs::path path_to_elf, [[maybe_unused]] SecretToken token) noexcept
            : path_to_elf_(std::move(path_to_elf)) {}

    std::optional<ElfFile> ElfFile::create(fs::path path_to_elf, std::error_code& ec)
    {
        ec.clear();

        std::optional<ElfFile> elf;
        if(check_valid_elf(path_to_elf, ec))
            elf.emplace(std::move(path_to_elf), SecretToken{});

        return elf;
    }

    const fs::path& ElfFile::path() const noexcept
    {
        return path_to_elf_;
    }
}
