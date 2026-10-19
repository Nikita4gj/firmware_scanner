#include <otsos/utility/Fd.hpp>

#include <gtest/gtest.h>

#include <unistd.h>
#include <fcntl.h>

#include <utility>
#include <cerrno>

namespace {
    void open_dev_null(int& out_fd)
    {
        out_fd = ::open("/dev/null", O_RDWR | O_CLOEXEC);
        ASSERT_GE(out_fd, 0);
    }
}

TEST(Fd, DefaultConstructedHoldsNoDescriptor)
{
    otsos::utility::Fd fd;

    EXPECT_EQ(fd.get(), -1);
}

TEST(Fd, ConstructedFromDescriptorHoldsIt)
{
    int dev_null_fd;
    ASSERT_NO_FATAL_FAILURE(open_dev_null(dev_null_fd));

    otsos::utility::Fd fd(dev_null_fd);

    EXPECT_EQ(fd.get(), dev_null_fd);
}

TEST(Fd, ReleaseReturnsDescriptorAndGivesUpOwnership)
{
    int dev_null_fd;
    ASSERT_NO_FATAL_FAILURE(open_dev_null(dev_null_fd));

    {
        otsos::utility::Fd fd(dev_null_fd);

        EXPECT_EQ(fd.release(), dev_null_fd);
        EXPECT_EQ(fd.get(), -1);
    }

    EXPECT_GE(fcntl(dev_null_fd, F_GETFD), 0); 

    ::close(dev_null_fd);
}

TEST(Fd, CloseClosesDescriptor)
{
    int dev_null_fd;
    ASSERT_NO_FATAL_FAILURE(open_dev_null(dev_null_fd));

    otsos::utility::Fd fd(dev_null_fd);

    fd.close();

    EXPECT_EQ(fd.get(), -1);

    int temp_res = fcntl(dev_null_fd, F_GETFD);
    int temp_err = errno;

    EXPECT_LT(temp_res, 0);
    EXPECT_EQ(temp_err, EBADF);
}

TEST(FdDeathTest, CloseAssertsOnDoubleClose)
{
    int dev_null_fd;
    ASSERT_NO_FATAL_FAILURE(open_dev_null(dev_null_fd));

    ::close(dev_null_fd);

    EXPECT_DEBUG_DEATH({ otsos::utility::Fd fd(dev_null_fd); fd.close(); }, "");
}

TEST(Fd, DestructorClosesDescriptor)
{
    int dev_null_fd;
    ASSERT_NO_FATAL_FAILURE(open_dev_null(dev_null_fd));

    {
        otsos::utility::Fd fd(dev_null_fd);
    }

    int temp_res = fcntl(dev_null_fd, F_GETFD);
    int temp_err = errno;

    EXPECT_LT(temp_res, 0);
    EXPECT_EQ(temp_err, EBADF);
}

TEST(Fd, MoveConstructorTransfersOwnership)
{
    int dev_null_fd;
    ASSERT_NO_FATAL_FAILURE(open_dev_null(dev_null_fd));

    otsos::utility::Fd first(dev_null_fd);
    otsos::utility::Fd second(std::move(first));

    EXPECT_EQ(first.get(), -1);
    EXPECT_EQ(second.get(), dev_null_fd);
}

TEST(Fd, SelfMoveAssignmentKeepsDescriptor)
{
    int dev_null_fd;
    ASSERT_NO_FATAL_FAILURE(open_dev_null(dev_null_fd));

    otsos::utility::Fd fd(dev_null_fd);
    otsos::utility::Fd& alias = fd;

    fd = std::move(alias);

    EXPECT_EQ(fd.get(), dev_null_fd);
    EXPECT_GE(fcntl(dev_null_fd, F_GETFD), 0);
}

TEST(Fd, MoveAssignmentClosesOldDescriptorAndTakesNew)
{
    int first_dev_null_fd;
    int second_dev_null_fd;

    ASSERT_NO_FATAL_FAILURE(open_dev_null(first_dev_null_fd));
    ASSERT_NO_FATAL_FAILURE(open_dev_null(second_dev_null_fd));

    otsos::utility::Fd first (first_dev_null_fd);
    otsos::utility::Fd second(second_dev_null_fd);

    first = std::move(second);

    EXPECT_EQ(first.get(), second_dev_null_fd);

    int temp_res = fcntl(first_dev_null_fd, F_GETFD);
    int temp_err = errno;

    EXPECT_LT(temp_res, 0);
    EXPECT_EQ(temp_err, EBADF);
}
