#include <binoriq/report/ReportErrors.hpp>
#include <binoriq/report/Document.hpp>
#include <binoriq/report/escape.hpp>
#include <helpers/printers.hpp>

#include <gtest/gtest.h>

#include <optional>
#include <variant>

//* operator== у записей модели сравнивает все поля: любое отличие делает
//* записи неравными

namespace {
    using binoriq::report::confidence_text;
    using binoriq::report::ReportErrors;
    using binoriq::report::VersionRange;
    using binoriq::report::status_text;
    using binoriq::report::Confidence;
    using binoriq::report::layer_text;
    using binoriq::report::Component;
    using binoriq::report::FileError;
    using binoriq::report::MatchKind;
    using binoriq::report::kind_text;
    using binoriq::report::Document;
    using binoriq::report::Evidence;
    using binoriq::report::Status;
    using binoriq::report::Layer;
    using binoriq::report::Match;
    using binoriq::report::Stats;

    Evidence evidence()
    {
        return { .layer        = Layer::l2,
                 .kind         = MatchKind::version_string,
                 .path         = "usr/lib/libssl.so.1.1",
                 .offset       = 238880,
                 .match        = Match{ .text = "OpenSSL 1.1.1k", .truncated = false },
                 .signature_id = "openssl-version" };
    }

    Component component()
    {
        return { .name          = "openssl",
                 .version       = "1.1.1k",
                 .layer         = Layer::l2,
                 .confidence    = Confidence::high,
                 .evidence      = { evidence() } };
    }

    Stats stats()
    {
        return { .files_seen = 2, .elf_files = 1, .files_with_errors = 0 };
    }

    Document document()
    {
        return { .input           = "fw",
                 .status          = Status::ok,
                 .stats           = stats(),
                 .components      = { component() },
                 .file_errors     = {} };
    }
}

TEST(DocumentEqualityTest, SameRecordsAreEqual)
{
    EXPECT_EQ(evidence(), evidence());
    EXPECT_EQ(component(), component());
    EXPECT_EQ(document(), document());
    EXPECT_EQ(stats(), stats());
}

TEST(DocumentEqualityTest, AnyFieldDifferenceBreaksEquality)
{
    Evidence changed = evidence();
    changed.offset = std::nullopt;
    EXPECT_NE(evidence(), changed);

    changed = evidence();
    changed.match.truncated = true;
    EXPECT_NE(evidence(), changed);

    changed = evidence();
    changed.signature_id = std::nullopt;
    EXPECT_NE(evidence(), changed);

    Component second = component();
    second.version = VersionRange{ .min = "1.1.1", .max = "1.1.1k" };
    EXPECT_NE(component(), second);

    second = component();
    second.evidence.clear();
    EXPECT_NE(component(), second);

    Document different = document();
    different.stats.files_with_errors = 1;
    EXPECT_NE(document(), different);

    different = document();
    different.file_errors.emplace_back(FileError{ .path = "bin/broken", .code = ReportErrors::parse_failed });
    EXPECT_NE(document(), different);
}

//* id собирается из name и version (схема, описание component.id)

TEST(ComponentIdTest, VersionGivesNameAtVersion)
{
    EXPECT_EQ(component().id(), "openssl@1.1.1k");
}

TEST(ComponentIdTest, RangeGivesNameAtMinMax)
{
    Component ranged = component();
    ranged.version   = VersionRange{ .min = "1.1.1", .max = "1.1.1k" };

    EXPECT_EQ(ranged.id(), "openssl@1.1.1..1.1.1k");
}

TEST(ComponentIdTest, UnknownVersionGivesNameAtQuestion)
{
    Component unknown = component();
    unknown.version   = std::monostate{};

    EXPECT_EQ(unknown.id(), "openssl@?");
}

TEST(KindTextTest, ReturnsSchemaNameForEachKind)
{
    EXPECT_EQ(kind_text(MatchKind::opkg_record),    "opkg_record");
    EXPECT_EQ(kind_text(MatchKind::apk_record),     "apk_record");
    EXPECT_EQ(kind_text(MatchKind::version_string), "version_string");
    EXPECT_EQ(kind_text(MatchKind::soname),         "soname");
    EXPECT_EQ(kind_text(MatchKind::needed),         "needed");
    EXPECT_EQ(kind_text(MatchKind::symbol_set),     "symbol_set");
}

TEST(KindTextTest, ReturnsEmptyForUnknownValue)
{
    EXPECT_EQ(kind_text(static_cast<MatchKind>(-1)), "");
}

TEST(LayerTextTest, ReturnsSchemaNameForEachLayer)
{
    EXPECT_EQ(layer_text(Layer::l1), "L1");
    EXPECT_EQ(layer_text(Layer::l2), "L2");
    EXPECT_EQ(layer_text(Layer::l3), "L3");
    EXPECT_EQ(layer_text(Layer::l4), "L4");
}

TEST(LayerTextTest, ReturnsEmptyForUnknownValue)
{
    EXPECT_EQ(layer_text(static_cast<Layer>(-1)), "");
}

TEST(StatusTextTest, ReturnsSchemaNameForEachStatus)
{
    EXPECT_EQ(status_text(Status::ok),      "ok");
    EXPECT_EQ(status_text(Status::partial), "partial");
}

TEST(StatusTextTest, ReturnsEmptyForUnknownValue)
{
    EXPECT_EQ(status_text(static_cast<Status>(-1)), "");
}

TEST(ConfidenceTextTest, ReturnsSchemaNameForEachConfidence)
{
    EXPECT_EQ(confidence_text(Confidence::high),   "high");
    EXPECT_EQ(confidence_text(Confidence::medium), "medium");
    EXPECT_EQ(confidence_text(Confidence::low),    "low");
}

TEST(ConfidenceTextTest, ReturnsEmptyForUnknownValue)
{
    EXPECT_EQ(confidence_text(static_cast<Confidence>(-1)), "");
}
