#include <binoriq/layers/l1/OpkgParser.hpp>
#include <binoriq/layers/Observation.hpp>
#include <binoriq/layers/l1/Package.hpp>
#include <binoriq/layers/l1/IParser.hpp>
#include <binoriq/layers/Layer.hpp>

#include <gtest/gtest.h>

#include <string_view>
#include <filesystem>
#include <cstdint>
#include <variant>

//* Парсер базы opkg собирает Observation для установленных пакетов (третье
//* слово Status == installed). Имена тестов называют исход:
//* Accepts — Observation и PackageRecord извлечены, битые записи пропущены;
//* Rejects — пустой список наблюдений, статус не installed или запись битая

namespace {
    namespace fs = std::filesystem;

    using binoriq::layers::l1::PackageRecord;
    using binoriq::layers::l1::OpkgParser;
    using binoriq::layers::l1::Manager;
    using binoriq::layers::l1::IParser;

    using binoriq::layers::Observations;
    using binoriq::layers::Observation;
    using binoriq::layers::Layer;
}

TEST(OpkgParserDbPathTest, ReturnsOpkgDatabasePath)
{
    const OpkgParser parser;
    const IParser&   base = parser;

    EXPECT_EQ(base.db_path(), "usr/lib/opkg/status");
}

//* Фильтрация пакетов opkg по третьему слову поля Status == installed

TEST(OpkgParserParseTest, AcceptsInstalledPackage)
{
    const std::string_view data =
        "\n\nPackage: busybox\nVersion: 1:1.36.1-1\nStatus: install ok installed\n\n";
    const fs::path source = "usr/lib/opkg/status";

    const Observations observations = OpkgParser{}.parse(data, source);

    ASSERT_EQ(observations.size(), 1);

    const Observation& observation = observations.front();

    EXPECT_EQ(observation.layer, Layer::l1);
    EXPECT_EQ(observation.path, source);

    ASSERT_TRUE(observation.offset.has_value());

    EXPECT_EQ(observation.offset.value(), std::uint64_t{2});

    ASSERT_TRUE(std::holds_alternative<PackageRecord>(observation.payload));

    const PackageRecord& package = std::get<PackageRecord>(observation.payload);

    EXPECT_EQ(package.manager, Manager::opkg);
    EXPECT_EQ(package.name, "busybox");

    ASSERT_TRUE(package.version.has_value());

    EXPECT_EQ(package.version.value(), "1.36.1");
    EXPECT_EQ(package.record,
              "Package: busybox\nVersion: 1:1.36.1-1\nStatus: install ok installed");
}

//* want = deinstall при state = installed: файлы пакета ещё лежат в образе

TEST(OpkgParserParseTest, AcceptsDeinstallWithInstalledState)
{
    const std::string_view data =
        "Package: busybox\nVersion: 1.36.1\nStatus: deinstall ok installed\n\n";

    const Observations observations = OpkgParser{}.parse(data, "usr/lib/opkg/status");

    ASSERT_EQ(observations.size(), 1);

    ASSERT_TRUE(std::holds_alternative<PackageRecord>(observations.front().payload));

    EXPECT_EQ(std::get<PackageRecord>(observations.front().payload).name, "busybox");
}

TEST(OpkgParserParseTest, RejectsDeinstalledPackage)
{
    const std::string_view data =
        "Package: busybox\nVersion: 1.36.1\nStatus: deinstall ok config-files\n\n";

    const Observations observations = OpkgParser{}.parse(data, "usr/lib/opkg/status");

    EXPECT_TRUE(observations.empty());
}

TEST(OpkgParserParseTest, RejectsHalfInstalledState)
{
    const std::string_view data =
        "Package: busybox\nVersion: 1.36.1\nStatus: install ok half-installed\n\n";

    const Observations observations = OpkgParser{}.parse(data, "usr/lib/opkg/status");

    EXPECT_TRUE(observations.empty());
}

//* В статусе меньше трёх слов: состояние пакета не определено, запись бракуется

TEST(OpkgParserParseTest, RejectsEmptyStatus)
{
    const std::string_view data = "Package: none\nStatus:\n\n";

    const Observations observations = OpkgParser{}.parse(data, "usr/lib/opkg/status");

    EXPECT_TRUE(observations.empty());
}

TEST(OpkgParserParseTest, RejectsStatusWithOneWord)
{
    const std::string_view data = "Package: one\nStatus: install\n\n";

    const Observations observations = OpkgParser{}.parse(data, "usr/lib/opkg/status");

    EXPECT_TRUE(observations.empty());
}

TEST(OpkgParserParseTest, RejectsStatusWithTwoWords)
{
    const std::string_view data = "Package: two\nStatus: install ok\n\n";

    const Observations observations = OpkgParser{}.parse(data, "usr/lib/opkg/status");

    EXPECT_TRUE(observations.empty());
}

//* Смотрится строго третье слово, как у sscanf в libopkg

TEST(OpkgParserParseTest, AcceptsStatusWithTrailingWordsAfterInstalled)
{
    const std::string_view data =
        "Package: busybox\nVersion: 1.36.1\nStatus: install ok installed extra-flag\n\n";

    const Observations observations = OpkgParser{}.parse(data, "usr/lib/opkg/status");

    ASSERT_EQ(observations.size(), 1);

    ASSERT_TRUE(std::holds_alternative<PackageRecord>(observations.front().payload));

    EXPECT_EQ(std::get<PackageRecord>(observations.front().payload).name, "busybox");
}

TEST(OpkgParserParseTest, RejectsStatusWithInstalledAsFourthWord)
{
    const std::string_view data =
        "Package: broken\nVersion: 2.0\nStatus: install ok half-installed installed\n\n";

    const Observations observations = OpkgParser{}.parse(data, "usr/lib/opkg/status");

    EXPECT_TRUE(observations.empty());
}

TEST(OpkgParserParseTest, AcceptsPackageWithoutVersion)
{
    const std::string_view data = "Package: busybox\nStatus: install ok installed\n\n";

    const Observations observations = OpkgParser{}.parse(data, "usr/lib/opkg/status");

    ASSERT_EQ(observations.size(), 1);

    ASSERT_TRUE(std::holds_alternative<PackageRecord>(observations.front().payload));

    EXPECT_FALSE(std::get<PackageRecord>(observations.front().payload).version.has_value());
}

TEST(OpkgParserParseTest, RejectsRecordWithoutPackageField)
{
    const std::string_view data = "Version: 1.36.1\nStatus: install ok installed\n\n";

    const Observations observations = OpkgParser{}.parse(data, "usr/lib/opkg/status");

    EXPECT_TRUE(observations.empty());
}

TEST(OpkgParserParseTest, AcceptsArbitraryFieldOrder)
{
    const std::string_view data =
        "Status: install ok installed\nVersion: 1:1.36.1-1\nPackage: busybox\n\n";

    const Observations observations = OpkgParser{}.parse(data, "usr/lib/opkg/status");

    ASSERT_EQ(observations.size(), 1);
    ASSERT_TRUE(std::holds_alternative<PackageRecord>(observations.front().payload));

    const PackageRecord& package = std::get<PackageRecord>(observations.front().payload);

    EXPECT_EQ(package.name, "busybox");

    ASSERT_TRUE(package.version.has_value());

    EXPECT_EQ(package.version.value(), "1.36.1");
}

//* Битая запись в середине не мешает соседним: возвращаются первая и третья
//* с их байтовыми смещениями

TEST(OpkgParserParseTest, AcceptsValidBlocksAroundCorrupted)
{
    const std::string_view data =
        "Package: one\nVersion: 1.0\nStatus: install ok installed\n\n"
        "Package: bad\nPackage: bad2\nStatus: install ok installed\n\n"
        "Package: three\nVersion: 3.0\nStatus: install ok installed\n\n";

    const Observations observations = OpkgParser{}.parse(data, "usr/lib/opkg/status");

    ASSERT_EQ(observations.size(), 2);
    ASSERT_TRUE(std::holds_alternative<PackageRecord>(observations[0].payload));
    ASSERT_TRUE(std::holds_alternative<PackageRecord>(observations[1].payload));

    EXPECT_EQ(std::get<PackageRecord>(observations[0].payload).name, "one");
    EXPECT_EQ(std::get<PackageRecord>(observations[1].payload).name, "three");

    ASSERT_TRUE(observations[0].offset.has_value());
    ASSERT_TRUE(observations[1].offset.has_value());

    EXPECT_EQ(observations[0].offset.value(), std::uint64_t{0});
    EXPECT_EQ(observations[1].offset.value(), std::uint64_t{data.find("Package: three")});
}
