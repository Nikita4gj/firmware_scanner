#include <binoriq/utility/FileErrors.hpp>
#include <binoriq/utility/file.hpp>

#include <unistd.h>
#include <fcntl.h>

#include <system_error>
#include <filesystem>
#include <cstdint>
#include <cstddef>
#include <cerrno>
#include <vector>
#include <limits>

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

    off_t read_from_file(const Fd& fd, std::vector<uint8_t>& file_buf, off_t pos, size_t nbytes, std::error_code& ec)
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

        if(std::numeric_limits<size_t>::max() - static_cast<size_t>(pos) < nbytes ||
           static_cast<size_t>(pos) + nbytes > file_buf.size())
        {
            ec = FileErrors::buffer_too_small;
            return pos;
        }

        size_t read_bytes = 0;

        while(read_bytes < nbytes)
        {
            const ssize_t res = ::pread(fd.get(), file_buf.data() + pos + read_bytes,
                                        nbytes - read_bytes, pos + static_cast<off_t>(read_bytes));

            if(res == 0)
            {
                ec = FileErrors::file_too_short;
                break;
            }

            if(res < 0)
            {
                const int err = errno;
                if(err == EINTR)
                    continue;

                ec = std::error_code(err, std::generic_category());
                break;
            }

            read_bytes += static_cast<size_t>(res);
        }

        return pos + static_cast<off_t>(read_bytes);
    }
}
