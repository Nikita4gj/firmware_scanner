#include <gtest/gtest.h>

#include <otsos/version.hpp>

TEST(Version, IsNotEmpty) 
{
    EXPECT_FALSE(otsos::version().empty());
}
