#include <binoriq/utility/append_move.hpp>

#include <gtest/gtest.h>
#include <gmock/gmock.h>

#include <memory>
#include <vector>

namespace {
    using binoriq::utility::append_move;
}

TEST(AppendMoveTest, AppendsToEmptyDest)
{
    std::vector<int> dest{};
    std::vector<int> src {1, 2, 3, 4, 5};

    auto expected = src;

    append_move(dest, std::move(src));

    EXPECT_THAT(dest, ::testing::ElementsAreArray(expected));
    EXPECT_THAT(src, ::testing::IsEmpty());
}

TEST(AppendMoveTest, AppendsToNonEmptyDest)
{
    std::vector<int> dest{1, 2, 3};
    std::vector<int> src {4, 5, 6};

    auto expected = dest;

    expected.insert(expected.end(), src.begin(), src.end());

    append_move(dest, std::move(src));

    EXPECT_THAT(dest, ::testing::ElementsAreArray(expected));
    EXPECT_THAT(src, ::testing::IsEmpty());
}

TEST(AppendMoveTest, HandlesEmptySrc)
{
    std::vector<int> dest{1, 2, 3};
    std::vector<int> src {};

    const auto begin = dest.cbegin();

    auto expected = dest;

    append_move(dest, std::move(src));

    EXPECT_EQ(begin, dest.cbegin());
    EXPECT_THAT(dest, ::testing::ElementsAreArray(expected));
    EXPECT_THAT(src, ::testing::IsEmpty());
}

TEST(AppendMoveTest, HandlesBothEmpty)
{
    std::vector<int> dest{};
    std::vector<int> src {};

    auto expected = std::vector<int>{};

    append_move(dest, std::move(src));

    EXPECT_THAT(dest, ::testing::ElementsAreArray(expected));
    EXPECT_THAT(src, ::testing::IsEmpty());
}

TEST(AppendMoveTest, HandlesSelfAppend)
{
    std::vector<int> dest{1, 2, 3};

    auto expected = dest;

    append_move(dest, std::move(dest));

    EXPECT_THAT(dest, ::testing::ElementsAreArray(expected));
}

TEST(AppendMoveTest, TransfersMoveOnlyTypes)
{
    std::vector<std::unique_ptr<int>> dest{};

    dest.reserve(3);
    dest.emplace_back(std::make_unique<int>(1));
    dest.emplace_back(std::make_unique<int>(2));
    dest.emplace_back(std::make_unique<int>(3));

    std::vector<std::unique_ptr<int>> src{};

    src.reserve(3);
    src.emplace_back(std::make_unique<int>(4));
    src.emplace_back(std::make_unique<int>(5));
    src.emplace_back(std::make_unique<int>(6));

    using PtrMatcher = ::testing::Matcher<const std::unique_ptr<int>&>;

    std::vector<PtrMatcher> expected{};
    expected.emplace_back(::testing::Pointee(1));
    expected.emplace_back(::testing::Pointee(2));
    expected.emplace_back(::testing::Pointee(3));
    expected.emplace_back(::testing::Pointee(4));
    expected.emplace_back(::testing::Pointee(5));
    expected.emplace_back(::testing::Pointee(6));

    append_move(dest, std::move(src));

    EXPECT_THAT(dest, ::testing::ElementsAreArray(expected));
    EXPECT_THAT(src, ::testing::IsEmpty());
}
