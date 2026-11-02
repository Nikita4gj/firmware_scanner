#include <otsos/version.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

TEST(VersionTest, IsNotEmpty)
{
    EXPECT_THAT(otsos::version(), ::testing::Not(::testing::IsEmpty()));
}
