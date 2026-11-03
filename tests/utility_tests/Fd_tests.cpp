#include <binoriq/utility/Fd.hpp>

#include <gtest/gtest.h>

#include <unistd.h>
#include <fcntl.h>

#include <system_error>
#include <utility>
#include <cerrno>

namespace {
    void open_dev_null(int& out_fd)
    {
        out_fd = ::open("/dev/null", O_RDWR | O_CLOEXEC);
        const int err = errno;

        ASSERT_GE(out_fd, 0) << std::error_code(err, std::generic_category()).message();
    }
}

TEST(FdTest, DefaultConstructedHoldsNoDescriptor)
{
    binoriq::utility::Fd fd;

    EXPECT_EQ(fd.get(), -1);
}

TEST(FdTest, ConstructedFromDescriptorHoldsIt)
{
    int dev_null_fd;
    ASSERT_NO_FATAL_FAILURE(open_dev_null(dev_null_fd));

    binoriq::utility::Fd fd(dev_null_fd);

    EXPECT_EQ(fd.get(), dev_null_fd);
}

TEST(FdTest, ReleaseReturnsDescriptorAndGivesUpOwnership)
{
    int dev_null_fd;
    ASSERT_NO_FATAL_FAILURE(open_dev_null(dev_null_fd));

    {
        binoriq::utility::Fd fd(dev_null_fd);

        EXPECT_EQ(fd.release(), dev_null_fd);
        EXPECT_EQ(fd.get(), -1);
    }

    EXPECT_GE(fcntl(dev_null_fd, F_GETFD), 0) << "Дескриптор " << dev_null_fd << " уже закрыт";

    ::close(dev_null_fd);
}

TEST(FdTest, CloseClosesDescriptor)
{
    int dev_null_fd;
    ASSERT_NO_FATAL_FAILURE(open_dev_null(dev_null_fd));

    binoriq::utility::Fd fd(dev_null_fd);

    fd.close();

    EXPECT_EQ(fd.get(), -1);

    const int res = fcntl(dev_null_fd, F_GETFD);
    const int err = errno;

    EXPECT_LT(res, 0) << "Дескриптор " << dev_null_fd << " всё ещё открыт";
    EXPECT_EQ(err, EBADF) << std::error_code(err, std::generic_category()).message();
}

TEST(FdDeathTest, CloseAssertsOnDoubleClose)
{
    int dev_null_fd;
    ASSERT_NO_FATAL_FAILURE(open_dev_null(dev_null_fd));

    ::close(dev_null_fd);

    EXPECT_DEBUG_DEATH({ binoriq::utility::Fd fd(dev_null_fd); fd.close(); }, "");
}

TEST(FdTest, DestructorClosesDescriptor)
{
    int dev_null_fd;
    ASSERT_NO_FATAL_FAILURE(open_dev_null(dev_null_fd));

    {
        binoriq::utility::Fd fd(dev_null_fd);
    }

    const int res = fcntl(dev_null_fd, F_GETFD);
    const int err = errno;

    EXPECT_LT(res, 0) << "Дескриптор " << dev_null_fd << " всё ещё открыт";
    EXPECT_EQ(err, EBADF) << std::error_code(err, std::generic_category()).message();
}

TEST(FdTest, MoveConstructorTransfersOwnership)
{
    int dev_null_fd;
    ASSERT_NO_FATAL_FAILURE(open_dev_null(dev_null_fd));

    binoriq::utility::Fd first(dev_null_fd);
    binoriq::utility::Fd second(std::move(first));

    EXPECT_EQ(first.get(), -1);
    EXPECT_EQ(second.get(), dev_null_fd);
}

TEST(FdTest, SelfMoveAssignmentKeepsDescriptor)
{
    int dev_null_fd;
    ASSERT_NO_FATAL_FAILURE(open_dev_null(dev_null_fd));

    binoriq::utility::Fd fd(dev_null_fd);
    binoriq::utility::Fd& alias = fd;

    fd = std::move(alias);

    EXPECT_EQ(fd.get(), dev_null_fd);
    EXPECT_GE(fcntl(dev_null_fd, F_GETFD), 0) << "Дескриптор " << dev_null_fd << " уже закрыт";
}

TEST(FdTest, MoveAssignmentClosesOldDescriptorAndTakesNew)
{
    int first_dev_null_fd;
    int second_dev_null_fd;

    ASSERT_NO_FATAL_FAILURE(open_dev_null(first_dev_null_fd));
    ASSERT_NO_FATAL_FAILURE(open_dev_null(second_dev_null_fd));

    binoriq::utility::Fd first (first_dev_null_fd);
    binoriq::utility::Fd second(second_dev_null_fd);

    first = std::move(second);

    EXPECT_EQ(first.get(), second_dev_null_fd);

    const int res = fcntl(first_dev_null_fd, F_GETFD);
    const int err = errno;

    EXPECT_LT(res, 0) << "Дескриптор " << first_dev_null_fd << " всё ещё открыт";
    EXPECT_EQ(err, EBADF) << std::error_code(err, std::generic_category()).message();
}
