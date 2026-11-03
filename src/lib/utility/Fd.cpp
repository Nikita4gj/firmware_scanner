#include <binoriq/utility/Fd.hpp>

#include <unistd.h>

#include <cassert>
#include <cerrno>

namespace binoriq::utility {
    Fd::Fd() noexcept : fd_{-1} {}

    Fd::Fd(int fd) noexcept : fd_{fd} {}

    Fd::Fd(Fd&& other) noexcept : fd_{-1}
    {
        fd_ = other.fd_;
        other.fd_ = -1;
    }

    Fd& Fd::operator=(Fd&& other) noexcept
    {
        if(this != &other)
        {
            close();
            fd_ = other.fd_;
            other.fd_ = -1;
        }
        return *this;
    }

    Fd::~Fd()
    {
        close();
    }

    int Fd::get() const noexcept
    {
        return fd_;
    }

    int Fd::release() noexcept
    {
        const int temp = fd_;
        fd_ = -1;
        return temp;
    }

    void Fd::close() noexcept
    {
        if(*this)
        {
            [[maybe_unused]] const int res = ::close(fd_);
            assert(res == 0 || errno != EBADF);

            fd_ = -1;
        }
    }

    Fd::operator bool() const noexcept
    {
        return fd_ >= 0;
    }
}