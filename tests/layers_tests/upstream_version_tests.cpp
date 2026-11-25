#include <binoriq/layers/l1/upstream_version.hpp>

#include <gtest/gtest.h>

#include <string_view>
#include <optional>
#include <ostream>
#include <string>
#include <array>

//* extract_upstream_version возвращает чистую версию апстрима или nullopt:
//* - StripsEpochAndRevision / HandlesComplexDelimiters — Version с очищенной версией;
//* - RejectsInvalidAndEmpty — std::nullopt, вход пуст или от версии ничего не осталось

namespace {
    using binoriq::layers::l1::extract_upstream_version;
    using binoriq::layers::l1::Version;

    struct VersionCase
    {
        std::string_view name;
        std::string_view raw;
        Version          expected;

        friend void PrintTo(const VersionCase& item, std::ostream* out)
        {
            *out << item.name << ": \"" << item.raw << "\" -> ";

            if(item.expected.has_value())
                *out << '"' << item.expected.value() << '"';
            else
                *out << "std::nullopt";
        }
    };

    std::string case_name(const ::testing::TestParamInfo<VersionCase>& info)
    {
        return std::string(info.param.name);
    }

    class ExtractUpstreamVersionTest : public ::testing::TestWithParam<VersionCase> {};

    const std::array STRIPS_EPOCH_AND_REVISION_CASES{
        VersionCase{ .name = "EpochAndRevision",     .raw = "1:2.80-16", .expected = "2.80"   },
        VersionCase{ .name = "NumericRevision",      .raw = "1.36.1-1",  .expected = "1.36.1" },
        VersionCase{ .name = "ApkRevision",          .raw = "3.0.5-r3",  .expected = "3.0.5"  },
        VersionCase{ .name = "EpochOnly",            .raw = "2:1.0",     .expected = "1.0"    },
        VersionCase{ .name = "PlainVersion",         .raw = "1.36.1",    .expected = "1.36.1" },
    };

    const std::array HANDLES_COMPLEX_DELIMITERS_CASES{
        VersionCase{ .name = "HyphenInUpstreamVersion", .raw = "2.0-rc1-1", .expected = "2.0-rc1" },
        VersionCase{ .name = "HyphenBeforeEpochColon",  .raw = "a-b:1.0",   .expected = "1.0"     },
        VersionCase{ .name = "MultipleColonsInVersion", .raw = "1:2:3-4",   .expected = "2:3"     },
        VersionCase{ .name = "TrailingHyphen",          .raw = "1.0-",      .expected = "1.0"     },
    };

    const std::array REJECTS_INVALID_AND_EMPTY_CASES{
        VersionCase{ .name = "Empty",                          .raw = "",     .expected = std::nullopt },
        VersionCase{ .name = "ColonOnly",                      .raw = ":",    .expected = std::nullopt },
        VersionCase{ .name = "HyphenOnly",                     .raw = "-",    .expected = std::nullopt },
        VersionCase{ .name = "ColonAndHyphenOnly",             .raw = ":-",   .expected = std::nullopt },
        VersionCase{ .name = "RevisionOnly",                   .raw = "-16",  .expected = std::nullopt },
        VersionCase{ .name = "EpochWithoutVersion",            .raw = "1.0:", .expected = std::nullopt },
        VersionCase{ .name = "EpochAndRevisionWithoutVersion", .raw = "1:-1", .expected = std::nullopt },
    };
}

TEST_P(ExtractUpstreamVersionTest, MatchesExpected)
{
    const VersionCase& item = GetParam();

    const Version version = extract_upstream_version(item.raw);

    EXPECT_EQ(version, item.expected);
}

INSTANTIATE_TEST_SUITE_P(StripsEpochAndRevision, ExtractUpstreamVersionTest,
    ::testing::ValuesIn(STRIPS_EPOCH_AND_REVISION_CASES), case_name);

INSTANTIATE_TEST_SUITE_P(HandlesComplexDelimiters, ExtractUpstreamVersionTest,
    ::testing::ValuesIn(HANDLES_COMPLEX_DELIMITERS_CASES), case_name);

INSTANTIATE_TEST_SUITE_P(RejectsInvalidAndEmpty, ExtractUpstreamVersionTest,
    ::testing::ValuesIn(REJECTS_INVALID_AND_EMPTY_CASES), case_name);
