#include <binoriq/report/escape.hpp>
#include <binoriq/report/dump.hpp>
#include <binoriq/version.hpp>

#include <nlohmann/json.hpp>
#include <gtest/gtest.h>

#include <variant>
#include <string>
#include <tuple>

namespace {
    using binoriq::report::Component;
    using binoriq::report::Confidence;
    using binoriq::report::Document;
    using binoriq::report::ReportErrors;
    using binoriq::report::Evidence;
    using binoriq::report::FileError;
    using binoriq::report::Match;
    using binoriq::report::MatchKind;
    using binoriq::report::Layer;
    using binoriq::report::Stats;
    using binoriq::report::Status;
    using binoriq::report::VersionRange;
    using binoriq::report::symbol_set_match;
    using binoriq::report::dump;

    using binoriq::version;
}

//* Пример ok.json без linkage: linkage до M5 не выводится (rules.md, правило 5)

TEST(DumpTest, VersionComponent)
{
    const Document document{
        .input           = "testdata/openwrt-min/rootfs",
        .status          = Status::ok,
        .stats           = { .files_seen = 612, .elf_files = 41, .files_with_errors = 0 },
        .components      = {
            Component{
                .name          = "openssl",
                .version       = "1.1.1k",
                .layer         = Layer::l2,
                .confidence    = Confidence::high,
                .evidence      = {
                    Evidence{
                        .layer        = Layer::l2,
                        .kind         = MatchKind::version_string,
                        .path         = "usr/lib/libssl.so.1.1",
                        .offset       = 238880,
                        .match        = { .text = "OpenSSL 1.1.1k  25 Mar 2021", .truncated = false },
                        .signature_id = "openssl-version",
                    },
                },
            },
        },
        .file_errors     = {},
    };

    EXPECT_EQ(dump(document), R"json({"components":[{"confidence":"high","evidence":[{"kind":"version_string","layer":"L2","match":"OpenSSL 1.1.1k  25 Mar 2021","offset":238880,"path":"usr/lib/libssl.so.1.1","signature_id":"openssl-version"}],"id":"openssl@1.1.1k","layer":"L2","name":"openssl","version":"1.1.1k","version_range":null}],"file_errors":[],"input":{"path":"testdata/openwrt-min/rootfs"},"scanner":{"name":"binoriq","version":")json" + std::string(version()) + R"json("},"schema_version":"0.2.1","stats":{"elf_files":41,"files_seen":612,"files_with_errors":0},"status":"ok"}
)json");
}

//* Пример partial.json: диапазон вместо версии, symbol_set без offset,
//* file_errors по готовым путям, match_truncated нет — обрезки не было

TEST(DumpTest, RangeComponentAndFileErrors)
{
    const Document document{
        .input           = "/tmp/fw/rootfs",
        .status          = Status::partial,
        .stats           = { .files_seen = 80, .elf_files = 3, .files_with_errors = 2 },
        .components      = {
            Component{
                .name          = "libpng",
                .version       = VersionRange{ .min = "1.6.34", .max = "1.6.37" },
                .layer         = Layer::l3,
                .confidence    = Confidence::low,
                .evidence      = {
                    Evidence{
                        .layer  = Layer::l3,
                        .kind   = MatchKind::symbol_set,
                        .path   = "usr/lib/libpng16.so.16",
                        .offset = std::nullopt,
                        .match  = symbol_set_match(
                                      { "png_set_IHDR", "png_read_info", "png_create_read_struct" }).value(),
                        .signature_id = std::nullopt,
                    },
                    Evidence{
                        .layer  = Layer::l3,
                        .kind   = MatchKind::soname,
                        .path   = "usr/lib/libpng16.so.16",
                        .offset = 12345,
                        .match  = Match{ .text = "libpng16.so.16", .truncated = false },
                        .signature_id = std::nullopt,
                    },
                },
            },
        },
        .file_errors     = {
            FileError{ .path = "bin/broken", .code = ReportErrors::parse_failed },
            FileError{ .path = "etc/shadow", .code = ReportErrors::permission_denied },
        },
    };

    EXPECT_EQ(dump(document), R"json({"components":[{"confidence":"low","evidence":[{"kind":"symbol_set","layer":"L3","match":"png_create_read_struct\npng_read_info\npng_set_IHDR","offset":null,"path":"usr/lib/libpng16.so.16"},{"kind":"soname","layer":"L3","match":"libpng16.so.16","offset":12345,"path":"usr/lib/libpng16.so.16"}],"id":"libpng@1.6.34..1.6.37","layer":"L3","name":"libpng","version":null,"version_range":{"max":"1.6.37","min":"1.6.34"}}],"file_errors":[{"code":"parse_failed","message":"cannot parse file","path":"bin/broken"},{"code":"permission_denied","message":"permission denied","path":"etc/shadow"}],"input":{"path":"/tmp/fw/rootfs"},"scanner":{"name":"binoriq","version":")json" + std::string(version()) + R"json("},"schema_version":"0.2.1","stats":{"elf_files":3,"files_seen":80,"files_with_errors":2},"status":"partial"}
)json");
}

//* Версия неизвестна (name@?): version и version_range оба null

TEST(DumpTest, UnknownVersionComponent)
{
    const Document document{
        .input           = "fw",
        .status          = Status::ok,
        .stats           = { .files_seen = 1, .elf_files = 1, .files_with_errors = 0 },
        .components      = {
            Component{
                .name          = "zlib",
                .version       = std::monostate{},
                .layer         = Layer::l3,
                .confidence    = Confidence::low,
                .evidence      = {
                    Evidence{
                        .layer  = Layer::l3,
                        .kind   = MatchKind::soname,
                        .path   = "usr/lib/libz.so.1",
                        .offset = 4096,
                        .match  = Match{ .text = "libz.so.1", .truncated = false },
                        .signature_id = std::nullopt,
                    },
                },
            },
        },
        .file_errors     = {},
    };

    EXPECT_EQ(dump(document), R"json({"components":[{"confidence":"low","evidence":[{"kind":"soname","layer":"L3","match":"libz.so.1","offset":4096,"path":"usr/lib/libz.so.1"}],"id":"zlib@?","layer":"L3","name":"zlib","version":null,"version_range":null}],"file_errors":[],"input":{"path":"fw"},"scanner":{"name":"binoriq","version":")json" + std::string(version()) + R"json("},"schema_version":"0.2.1","stats":{"elf_files":1,"files_seen":1,"files_with_errors":0},"status":"ok"}
)json");
}

//* Правило 1: не-ASCII пишется как есть, не через \uXXXX

TEST(DumpTest, NonAsciiAsIs)
{
    const Document document{
        .input           = "прошивка",
        .status          = Status::ok,
        .stats           = { .files_seen = 0, .elf_files = 0, .files_with_errors = 0 },
        .components      = {},
        .file_errors     = {},
    };

    EXPECT_EQ(dump(document), R"json({"components":[],"file_errors":[],"input":{"path":"прошивка"},"scanner":{"name":"binoriq","version":")json" + std::string(version()) + R"json("},"schema_version":"0.2.1","stats":{"elf_files":0,"files_seen":0,"files_with_errors":0},"status":"ok"}
)json");
}

//* Невалидный UTF-8 в модели, строка без экранирования по правилу 3: dump
//* бросает json::type_error, байты не заменяются на U+FFFD

TEST(DumpTest, ThrowsOnUnescapedBytes)
{
    const Document document{
        .input           = "fw\xff",
        .status          = Status::ok,
        .stats           = { .files_seen = 0, .elf_files = 0, .files_with_errors = 0 },
        .components      = {},
        .file_errors     = {},
    };

    EXPECT_THROW({ std::ignore = dump(document); }, nlohmann::json::type_error);
}

//* Пустой документ: stats нули, массивы пустые, ключи по алфавиту

TEST(DumpTest, EmptyDocument)
{
    const Document document{
        .input           = "testdata/openwrt-min/rootfs",
        .status          = Status::ok,
        .stats           = { .files_seen = 0, .elf_files = 0, .files_with_errors = 0 },
        .components      = {},
        .file_errors     = {},
    };

    EXPECT_EQ(dump(document), R"json({"components":[],"file_errors":[],"input":{"path":"testdata/openwrt-min/rootfs"},"scanner":{"name":"binoriq","version":")json" + std::string(version()) + R"json("},"schema_version":"0.2.1","stats":{"elf_files":0,"files_seen":0,"files_with_errors":0},"status":"ok"}
)json");
}

//* match_truncated true пишется единственной записью (правило 5). Экранированный
//* match в сыром JSON несёт удвоенный backslash: правило 3, раздел «В сыром
//* JSON обратный слэш удваивается»

TEST(DumpTest, TruncatedAndEscapedMatch)
{
    const Document document{
        .input           = "fw",
        .status          = Status::ok,
        .stats           = { .files_seen = 1, .elf_files = 0, .files_with_errors = 0 },
        .components      = {
            Component{
                .name          = "lib",
                .version       = "1",
                .layer         = Layer::l1,
                .confidence    = Confidence::low,
                .evidence      = {
                    Evidence{
                        .layer  = Layer::l1,
                        .kind   = MatchKind::opkg_record,
                        //* E2 82 41 -> "\xe2\x82A": правило 3, таблица rules.md
                        .path   = "bin/" "\\xff" "-bad",
                        .offset = 0,
                        .match  = { .text = "\\xe2" "\\x82" "A", .truncated = true },
                        .signature_id = std::nullopt,
                    },
                },
            },
        },
        .file_errors     = {},
    };

    EXPECT_EQ(dump(document), R"json({"components":[{"confidence":"low","evidence":[{"kind":"opkg_record","layer":"L1","match":"\\xe2\\x82A","match_truncated":true,"offset":0,"path":"bin/\\xff-bad"}],"id":"lib@1","layer":"L1","name":"lib","version":"1","version_range":null}],"file_errors":[],"input":{"path":"fw"},"scanner":{"name":"binoriq","version":")json" + std::string(version()) + R"json("},"schema_version":"0.2.1","stats":{"elf_files":0,"files_seen":1,"files_with_errors":0},"status":"ok"}
)json");
}
