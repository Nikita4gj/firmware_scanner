#include <binoriq/version.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

TEST(VersionTest, IsNotEmpty)
{
    EXPECT_THAT(binoriq::version(), ::testing::Not(::testing::IsEmpty()));
}
