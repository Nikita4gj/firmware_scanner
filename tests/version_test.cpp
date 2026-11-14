#include <binoriq/version.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace {
    using binoriq::version;
}

TEST(VersionTest, IsNotEmpty)
{
    EXPECT_THAT(version(), ::testing::Not(::testing::IsEmpty()));
}
