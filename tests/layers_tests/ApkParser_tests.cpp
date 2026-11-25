#include <binoriq/layers/l1/ApkParser.hpp>
#include <binoriq/layers/Observation.hpp>
#include <binoriq/layers/l1/Package.hpp>
#include <binoriq/layers/l1/IParser.hpp>
#include <binoriq/layers/Layer.hpp>

#include <gtest/gtest.h>

#include <string_view>
#include <filesystem>
#include <cstdint>
#include <variant>

//* Парсер базы Alpine APK собирает Observation из всех валидных записей с P:.
//* Имена тестов называют исход:
//* Accepts — Observation и PackageRecord извлечены, битые записи пропущены;
//* Rejects — пустой список наблюдений на битой записи без поля P:

namespace {
    namespace fs = std::filesystem;

    using binoriq::layers::l1::PackageRecord;
    using binoriq::layers::l1::ApkParser;
    using binoriq::layers::l1::Manager;
    using binoriq::layers::l1::IParser;

    using binoriq::layers::Observations;
    using binoriq::layers::Observation;
    using binoriq::layers::Layer;
}

TEST(ApkParserDbPathTest, ReturnsApkDatabasePath)
{
    const ApkParser parser;
    const IParser&  base = parser;

    EXPECT_EQ(base.db_path(), "lib/apk/db/installed");
}

TEST(ApkParserParseTest, AcceptsApkRecord)
{
    const std::string_view data = "P:musl\nV:1.2.5-r1\n\n";
    const fs::path source = "lib/apk/db/installed";

    const Observations observations = ApkParser{}.parse(data, source);

    ASSERT_EQ(observations.size(), 1);

    const Observation& observation = observations.front();

    EXPECT_EQ(observation.layer, Layer::l1);
    EXPECT_EQ(observation.path, source);

    ASSERT_TRUE(observation.offset.has_value());

    EXPECT_EQ(observation.offset.value(), std::uint64_t{0});

    ASSERT_TRUE(std::holds_alternative<PackageRecord>(observation.payload));

    const PackageRecord& package = std::get<PackageRecord>(observation.payload);

    EXPECT_EQ(package.manager, Manager::apk);
    EXPECT_EQ(package.name, "musl");

    ASSERT_TRUE(package.version.has_value());

    EXPECT_EQ(package.version.value(), "1.2.5");
    EXPECT_EQ(package.record, "P:musl\nV:1.2.5-r1");
}

TEST(ApkParserParseTest, AcceptsPackageWithoutVersion)
{
    const std::string_view data = "P:custom-app\n\n";

    const Observations observations = ApkParser{}.parse(data, "lib/apk/db/installed");

    ASSERT_EQ(observations.size(), 1);

    ASSERT_TRUE(std::holds_alternative<PackageRecord>(observations.front().payload));

    EXPECT_FALSE(std::get<PackageRecord>(observations.front().payload).version.has_value());
}

TEST(ApkParserParseTest, RejectsRecordWithoutPackageField)
{
    const std::string_view data = "V:1.0\n\n";

    const Observations observations = ApkParser{}.parse(data, "lib/apk/db/installed");

    EXPECT_TRUE(observations.empty());
}

TEST(ApkParserParseTest, AcceptsArbitraryFieldOrder)
{
    const std::string_view data = "V:1.2.5-r1\nP:musl\n\n";

    const Observations observations = ApkParser{}.parse(data, "lib/apk/db/installed");

    ASSERT_EQ(observations.size(), 1);

    ASSERT_TRUE(std::holds_alternative<PackageRecord>(observations.front().payload));

    const PackageRecord& package = std::get<PackageRecord>(observations.front().payload);

    EXPECT_EQ(package.name, "musl");

    ASSERT_TRUE(package.version.has_value());

    EXPECT_EQ(package.version.value(), "1.2.5");
}

//* Битая запись в середине не мешает соседним: возвращаются первая и третья
//* с их байтовыми смещениями

TEST(ApkParserParseTest, AcceptsValidBlocksAroundCorrupted)
{
    const std::string_view data =
        "P:one\nV:1.0\n\n"
        "P:bad\nP:bad2\n\n"
        "P:three\nV:3.0\n\n";

    const Observations observations = ApkParser{}.parse(data, "lib/apk/db/installed");

    ASSERT_EQ(observations.size(), 2);

    ASSERT_TRUE(std::holds_alternative<PackageRecord>(observations[0].payload));
    ASSERT_TRUE(std::holds_alternative<PackageRecord>(observations[1].payload));

    EXPECT_EQ(std::get<PackageRecord>(observations[0].payload).name, "one");
    EXPECT_EQ(std::get<PackageRecord>(observations[1].payload).name, "three");

    ASSERT_TRUE(observations[0].offset.has_value());
    ASSERT_TRUE(observations[1].offset.has_value());

    EXPECT_EQ(observations[0].offset.value(), std::uint64_t{0});
    EXPECT_EQ(observations[1].offset.value(), std::uint64_t{data.find("P:three")});
}
