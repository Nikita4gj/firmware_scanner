#include <binoriq/report/escape.hpp>

#include <nlohmann/json.hpp>
#include <gtest/gtest.h>
#include <gmock/gmock.h>

#include <string_view>
#include <stdexcept>
#include <cstddef>
#include <fstream>
#include <ostream>
#include <utility>
#include <string>
#include <vector>
#include <tuple>

namespace {
    using binoriq::report::MATCH_LIMIT;
    using binoriq::report::MAX_UNIT_LENGTH;
    using binoriq::report::escape;
    using binoriq::report::escape_truncated;
    using binoriq::report::symbol_set_match;

    constexpr std::size_t MATCH_TEST_LIMIT = 128;

    //* input_hex из escape_vectors.json -> байты
    std::string hex_bytes(const std::string& hex)
    {
        std::string bytes;

        for(std::size_t i = 0; i + 1 < hex.size(); i += 2)
            bytes.push_back(static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16)));

        return bytes;
    }

    struct VectorParam
    {
        std::string name;         //* Как в escape_vectors.json
        std::string input_hex;
        std::string expected;

        friend void PrintTo(const VectorParam& param, std::ostream* os)
        {
            *os << "{ name: " << param.name << ", expected: " << param.expected << " }";
        }
    };

    //* Векторы и причина, если их не удалось прочитать
    struct VectorLoad
    {
        std::vector<VectorParam> params;
        std::string              error;
    };

    //* Векторы правила 3 — общий эталон C++ и Python (checks/escape_vectors.json)
    VectorLoad load_vectors()
    {
        std::ifstream in(BINORIQ_ESCAPE_VECTORS);

        if(!in.good())
            return { .params = {}, .error = "файл не открылся" };

        try
        {
            const nlohmann::json doc = nlohmann::json::parse(in);

            std::vector<VectorParam> params;

            params.reserve(doc.size());

            //* at, а не []: у константного json [] на отсутствующем ключе — UB,
            //* а at бросает out_of_range, наследника json::exception
            for(const auto& entry : doc)
                params.emplace_back(VectorParam{
                                    .name      = entry.at("name"),
                                    .input_hex = entry.at("input_hex"),
                                    .expected  = entry.at("expected") });

            if(params.empty())
                return { .params = {}, .error = "в файле нет векторов" };

            return { .params = std::move(params), .error = {} };
        }
        catch(const nlohmann::json::exception& e)
        {
            return { .params = {}, .error = e.what() };
        }
    }

    //* Файл читается один раз, все случаи suite'а Vectors живут на нём
    const VectorLoad& vectors()
    {
        static const VectorLoad load = load_vectors();

        return load;
    }

    //* unit, повторённый count раз. unit — готовая строка: символ как есть,
    //* либо запись "\xff" либо "\xd0\xb6" со своим назначением по месту вызова
    std::string repeated(std::string_view unit, std::size_t count)
    {
        std::string out;

        out.reserve(count * unit.size());

        for(std::size_t i = 0; i < count; ++i)
            out += unit;

        return out;
    }

    //* Векторы общего эталона — случаи suite'а Vectors со своим именем из файла

    class EscapeVectorTest : public ::testing::TestWithParam<VectorParam> {};
}

TEST_P(EscapeVectorTest, MatchesExpected)
{
    const auto& vector_param = GetParam();

    const std::string got = escape(hex_bytes(vector_param.input_hex));

    EXPECT_EQ(got, vector_param.expected) << "Ошибка в векторе: " << vector_param.name;
}

INSTANTIATE_TEST_SUITE_P(Vectors, EscapeVectorTest,
                         ::testing::ValuesIn(vectors().params),
                         [](const ::testing::TestParamInfo<VectorParam>& param_info)
                         {
                             return param_info.param.name;
                         });

TEST(EscapeTest, VectorFileLoads)
{
    ASSERT_THAT(vectors().params, ::testing::Not(::testing::IsEmpty()))
        << BINORIQ_ESCAPE_VECTORS << ": " << vectors().error << ", тесты-векторы работают впустую";
}

//* Правило 5: match считают в кодовых точках и режут по целым единицам

TEST(EscapeTruncatedTest, CutsAtLimit)
{
    const auto match = escape_truncated(std::string(MATCH_TEST_LIMIT + 100, 'a'), MATCH_TEST_LIMIT);

    ASSERT_TRUE(match.truncated) << "обрезка не отмечена";
    EXPECT_THAT(match.text, ::testing::AllOf(
            ::testing::SizeIs(MATCH_TEST_LIMIT),
            ::testing::Each  ('a')
        ));
}

TEST(EscapeTruncatedTest, ExactLimitFits)
{
    //* MATCH_TEST_LIMIT / 4 байт 0xff дают столько же записей \xff по 4 символа
    constexpr std::size_t RECORD_COUNT = MATCH_TEST_LIMIT / 4;
    const auto match = escape_truncated(
                    std::string(RECORD_COUNT, '\xff'), MATCH_TEST_LIMIT);

    ASSERT_FALSE(match.truncated) << "обрезало, хотя всё влезает";
    EXPECT_EQ(match.text, repeated("\\xff", RECORD_COUNT));
}

TEST(EscapeTruncatedTest, DefaultLimitIsMatchLimit)
{
    const auto match = escape_truncated(std::string(MATCH_LIMIT * 2, 'a'));

    ASSERT_TRUE(match.truncated) << "обрезка не отмечена";
    EXPECT_THAT(match.text, ::testing::AllOf(
            ::testing::SizeIs(MATCH_LIMIT),
            ::testing::Each  ('a')
        ));
}

TEST(EscapeTruncatedTest, CutsWholeRecord)
{
    constexpr std::size_t RECORD_COUNT = MATCH_TEST_LIMIT / 4;

    //* На одну запись больше, чем влезает: последняя \xff добавляется целиком или никак
    const auto match = escape_truncated(std::string(RECORD_COUNT + 1, '\xff'), MATCH_TEST_LIMIT);

    ASSERT_TRUE(match.truncated) << "обрезка не отмечена";
    EXPECT_EQ(match.text, repeated("\\xff", RECORD_COUNT));
}

TEST(EscapeTruncatedTest, CountsCodepointsNotBytes)
{
    constexpr std::size_t LETTER_COUNT = MATCH_TEST_LIMIT * 2u / 3u;

    //* Кириллическая «ж» занимает 2 байта на кодовую точку. Байтов больше предела,
    //* а кодовых точек меньше: обрезки нет, если считаются точки, а не байты
    const auto match = escape_truncated(repeated("ж", LETTER_COUNT), MATCH_TEST_LIMIT);

    ASSERT_FALSE(match.truncated) << "обрезало, хотя всё влезает";
    EXPECT_EQ(match.text, repeated("ж", LETTER_COUNT));
}

//* Ошибки вызывающего ловятся и в release: пустая строка нарушила бы minLength 1 в схеме

TEST(EscapeTest, ThrowsOnEmptyInput)
{
    EXPECT_THROW({ std::ignore = escape(""); }, std::logic_error);
}

TEST(EscapeTruncatedTest, ThrowsOnEmptyInput)
{
    EXPECT_THROW({ std::ignore = escape_truncated(""); }, std::logic_error);
}

//* Предел меньше самой длинной единицы: первая единица могла бы не влезть,
//* и match остался бы пустым

TEST(EscapeTruncatedTest, ThrowsOnLimitBelowLongestUnit)
{
    EXPECT_THROW({ std::ignore = escape_truncated("a", MAX_UNIT_LENGTH - 1); },
                 std::logic_error);
}

//* Ровно MAX_UNIT_LENGTH: U+2028 (три записи \xNN) влезает целиком, дальше обрезка

TEST(EscapeTruncatedTest, FitsLongestUnitAtMinimalLimit)
{
    const auto match = escape_truncated("\xe2\x80\xa8" "x", MAX_UNIT_LENGTH);

    ASSERT_TRUE(match.truncated) << "обрезка не отмечена";
    EXPECT_EQ(match.text, "\\xe2\\x80\\xa8");
}

TEST(EscapeTruncatedTest, CutsBeforeLineSeparator)
{
    //* MATCH_TEST_LIMIT - 11 символов, дальше U+2028: он занимает целиком 12 символов и уже не влезает
    const std::string raw = std::string(MATCH_TEST_LIMIT - 11, 'a') + "\xe2\x80\xa8" + "x";

    const auto match = escape_truncated(raw, MATCH_TEST_LIMIT);

    ASSERT_TRUE(match.truncated) << "обрезка не отмечена";
    EXPECT_THAT(match.text, ::testing::AllOf(
            ::testing::SizeIs(MATCH_TEST_LIMIT - 11),
            ::testing::Each  ('a')
        ));
}

TEST(EscapeTruncatedTest, WithoutCutMatchesEscape)
{
    //* limit, при котором обрезки не случилось, не меняет строку
    //* Предел с запасом ×4: даже если каждый байт станет \xNN, строка влезает целиком
    const std::string raw = "usr/share\x7fж\xff\x1b\\<.t";

    const auto match = escape_truncated(raw, raw.size() * 4);

    ASSERT_FALSE(match.truncated) << "обрезало, хотя запаса хватает";
    EXPECT_EQ(match.text, escape(raw));
}

//* Правило 5 для symbol_set: имена целиком, без повторов, по возрастанию байтов

TEST(SymbolSetMatchTest, DedupsAndSortsByteOrder)
{
    const auto match = symbol_set_match(
        { "lib/x", "lib-old", "z", "\xd0\xb0", "lib-old" });

    ASSERT_TRUE(match.has_value()) << "symbol_set_match вернул nullopt";

    ASSERT_FALSE(match->truncated) << "обрезало, хотя всё влезает";
    EXPECT_EQ(match->text, "lib-old\nlib/x\nz\n\xd0\xb0");
}

TEST(SymbolSetMatchTest, CutsByWholeNames)
{
    //* Шесть имён по MATCH_TEST_LIMIT / 6 символов: пять с разделителями влезают, шестое уже нет
    constexpr std::size_t LETTER_COUNT = MATCH_TEST_LIMIT / 6u;

    const std::vector<std::string> names = { std::string(LETTER_COUNT, 'a'), std::string(LETTER_COUNT, 'b'),
                                             std::string(LETTER_COUNT, 'c'), std::string(LETTER_COUNT, 'd'),
                                             std::string(LETTER_COUNT, 'e'), std::string(LETTER_COUNT, 'f') };

    const std::string expected = std::string(LETTER_COUNT, 'a') + "\n" + std::string(LETTER_COUNT, 'b')
                               + "\n" + std::string(LETTER_COUNT, 'c') + "\n" + std::string(LETTER_COUNT, 'd')
                               + "\n" + std::string(LETTER_COUNT, 'e');

    const auto match = symbol_set_match(names, MATCH_TEST_LIMIT);

    ASSERT_TRUE(match.has_value()) << "symbol_set_match вернул nullopt";

    ASSERT_TRUE(match->truncated) << "обрезка не отмечена";
    EXPECT_EQ(match->text, expected);
}

TEST(SymbolSetMatchTest, FirstNameCutByUnits)
{
    //* Влезает лишь часть первого имени: режется по единицам, как обычный match
    const std::string raw(MATCH_TEST_LIMIT + 20, '\xff');

    const auto match = symbol_set_match({ raw }, MATCH_TEST_LIMIT);
    ASSERT_TRUE(match.has_value()) << "symbol_set_match вернул nullopt";

    const auto match_direct = escape_truncated(raw, MATCH_TEST_LIMIT);

    ASSERT_TRUE(match->truncated) << "обрезка не отмечена";
    EXPECT_EQ(match, match_direct);
}

TEST(SymbolSetMatchTest, WithoutNames)
{
    const auto match = symbol_set_match({});

    EXPECT_FALSE(match.has_value()) << "вернул match, хотя имён нет";
}

TEST(SymbolSetMatchTest, EmptyNames)
{
    const auto match = symbol_set_match({"", "", ""});

    EXPECT_FALSE(match.has_value()) << "вернул match, хотя все имена пустые";
}

TEST(SymbolSetMatchTest, ThrowsOnLimitBelowLongestUnitWithoutNames)
{
    EXPECT_THROW({ std::ignore = symbol_set_match({}, MAX_UNIT_LENGTH - 1); },
                 std::logic_error);
}

TEST(SymbolSetMatchTest, HalfEmptyNames)
{
    const auto match = symbol_set_match(
                            {"lib2.so", "", "lib1.so", ""},
                            MATCH_TEST_LIMIT);

    ASSERT_TRUE(match.has_value()) << "symbol_set_match вернул nullopt";

    ASSERT_FALSE(match->truncated) << "обрезало, хотя всё влезает";
    EXPECT_EQ(match->text, "lib1.so\nlib2.so");
}
