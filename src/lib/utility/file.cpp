#include <binoriq/utility/FileErrors.hpp>
#include <binoriq/utility/file.hpp>

#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>

#include <system_error>
#include <filesystem>
#include <optional>
#include <cstddef>
#include <utility>
#include <cerrno>
#include <limits>
#include <tuple>

namespace {
    namespace fs = std::filesystem;
}

namespace binoriq::utility {
    Fd open_file(const fs::path& path_to_file, int flags, std::error_code& ec)
    {
        ec.clear();

        const int raw_fd   = ::open(path_to_file.c_str(), flags);
        const int open_err = errno;

        Fd fd(raw_fd);

        if(!fd)
            ec = std::error_code(open_err, std::generic_category());

        return fd;
    }

    std::optional<RegularFile> open_regular_file(const fs::path& path_to_file, std::error_code& ec)
    {
        ec.clear();

        //* O_NONBLOCK: open канала без писателя не ждёт.
        //* O_NOFOLLOW: ссылки не читаются никогда (правило 4.8), даже если файл
        //* подменили ссылкой уже после обхода
        constexpr int flags = O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW;

        Fd fd = open_file(path_to_file, flags, ec);

        if(!fd)
            return std::nullopt;

        const struct stat file_stat = get_file_stat(fd, ec);

        if(ec)
            return std::nullopt;

        if(S_ISDIR(file_stat.st_mode))
        {
            ec = std::make_error_code(std::errc::is_a_directory);
            return std::nullopt;
        }

        //* Канал, сокет, устройство: не ошибка, а не тот тип
        if(!S_ISREG(file_stat.st_mode))
            return std::nullopt;

        return RegularFile{ .fd = std::move(fd), .size = static_cast<std::size_t>(file_stat.st_size) };
    }

    struct stat get_file_stat(const Fd& fd, std::error_code& ec)
    {
        ec.clear();

        if(!fd)
        {
            ec = std::make_error_code(std::errc::bad_file_descriptor);
            return {};
        }

        struct stat file_info {};

        if(::fstat(fd.get(), &file_info) != 0)
        {
            const int err = errno;
            ec = std::error_code(err, std::generic_category());
            return {};
        }

        return file_info;
    }

    off_t read_from_file(const Fd& fd, FileBuffer& file_buffer, off_t pos, std::size_t nbytes, std::error_code& ec)
    {
        ec.clear();

        if(!fd)
        {
            ec = std::make_error_code(std::errc::bad_file_descriptor);
            return pos;
        }

        if(pos < 0)
        {
            ec = std::make_error_code(std::errc::invalid_argument);
            return pos;
        }

        if(std::numeric_limits<std::size_t>::max() - static_cast<std::size_t>(pos) < nbytes ||
           static_cast<std::size_t>(pos) + nbytes > file_buffer.size())
        {
            ec = FileErrors::buffer_too_small;
            return pos;
        }

        std::size_t read_bytes = 0;

        while(read_bytes < nbytes)
        {
            const ssize_t result = ::pread(fd.get(), file_buffer.data() + pos + read_bytes,
                                           nbytes - read_bytes, pos + static_cast<off_t>(read_bytes));

            if(result == 0)
            {
                ec = FileErrors::file_too_short;
                break;
            }

            if(result < 0)
            {
                const int err = errno;
                if(err == EINTR)
                    continue;

                ec = std::error_code(err, std::generic_category());
                break;
            }

            read_bytes += static_cast<std::size_t>(result);
        }

        return pos + static_cast<off_t>(read_bytes);
    }

    std::optional<FileBuffer> read_regular_file(const fs::path& path_to_file, std::size_t max_size, std::error_code& ec)
    {
        ec.clear();

        const auto file = open_regular_file(path_to_file, ec);

        //* ec как у open_regular_file: чистый у не обычного файла, иначе ошибка
        if(!file.has_value())
            return std::nullopt;

        //* Предел проверяется до выделения памяти
        if(file->size > max_size)
        {
            ec = FileErrors::file_too_large;
            return std::nullopt;
        }

        FileBuffer file_buffer(file->size);

        std::ignore = read_from_file(file->fd, file_buffer, 0, file_buffer.size(), ec);

        if(ec)
            return std::nullopt;

        return file_buffer;
    }
}
