#include <binoriq/layers/l1/Block.hpp>
#include <binoriq/layers/l1/types.hpp>

#include <gtest/gtest.h>

#include <string_view>
#include <optional>
#include <cstddef>

//* Блок записи базы пакетов: next_block извлекает записи с LF и CRLF и
//* возвращает смещение от начала файла; Block::extract_fields достаёт значения
//* по префиксам ключей. Имена тестов называют исход:
//* Accepts — Block или FieldValues<N> с извлечёнными данными;
//* Rejects — std::nullopt: записей нет, курсор за концом файла или повтор ключа

namespace {
    using binoriq::layers::l1::FieldValues;
    using binoriq::layers::l1::next_block;
    using binoriq::layers::l1::Block;
    using binoriq::layers::l1::Keys;
}

//* Извлечение блоков записей: LF, CRLF, смещения, пустые строки-разделители
//* Курсор встаёт на перевод строки перед разделителем, а не за него

TEST(NextBlockTest, AcceptsSingleBlockLf)
{
    const std::string_view file = "Package: busybox\nVersion: 1.36.1\n\n";

    std::size_t cursor = 0;

    const std::optional<Block> block = next_block(file, cursor);

    ASSERT_TRUE(block.has_value());

    EXPECT_EQ(block->payload, "Package: busybox\nVersion: 1.36.1");
    EXPECT_EQ(block->offset, std::size_t{0});
    EXPECT_EQ(cursor, file.find("\n\n"));
}

TEST(NextBlockTest, AcceptsMultipleBlocksSequentially)
{
    const std::string_view file = "Package: a\nVersion: 1.0\n\nPackage: b\nVersion: 2.0\n\n";

    std::size_t cursor = 0;

    const std::optional<Block> first = next_block(file, cursor);

    ASSERT_TRUE(first.has_value());

    EXPECT_EQ(first->payload, "Package: a\nVersion: 1.0");
    EXPECT_EQ(first->offset, std::size_t{0});
    EXPECT_EQ(cursor, file.find("\n\n"));

    const std::optional<Block> second = next_block(file, cursor);

    ASSERT_TRUE(second.has_value());

    EXPECT_EQ(second->payload, "Package: b\nVersion: 2.0");
    EXPECT_EQ(second->offset, file.find("Package: b"));
    EXPECT_EQ(cursor, file.rfind("\n\n"));
}

//* Запись без завершающего разделителя дочитывается до конца файла,
//* курсор уходит в npos, следующий вызов ничего не находит

TEST(NextBlockTest, AcceptsBlockAtEofWithoutTrailingDelimiter)
{
    const std::string_view file = "Package: busybox\nVersion: 1.36.1";

    std::size_t cursor = 0;

    const std::optional<Block> block = next_block(file, cursor);

    ASSERT_TRUE(block.has_value());

    EXPECT_EQ(block->payload, file);
    EXPECT_EQ(block->offset, std::size_t{0});
    EXPECT_EQ(cursor, std::string_view::npos);

    const std::optional<Block> after_eof = next_block(file, cursor);

    EXPECT_FALSE(after_eof.has_value());
}

TEST(NextBlockTest, AcceptsBlocksSeparatedByMultipleEmptyLines)
{
    const std::string_view file = "Package: a\nVersion: 1.0\n\n\n\nPackage: b\nVersion: 2.0\n\n";

    std::size_t cursor = 0;

    const std::optional<Block> first = next_block(file, cursor);

    ASSERT_TRUE(first.has_value());

    EXPECT_EQ(first->payload, "Package: a\nVersion: 1.0");

    const std::optional<Block> second = next_block(file, cursor);

    ASSERT_TRUE(second.has_value());

    EXPECT_EQ(second->payload, "Package: b\nVersion: 2.0");
    EXPECT_EQ(second->offset, file.find("Package: b"));
}

//* Пустой файл и файл из одних переводов строк записей не содержат

TEST(NextBlockTest, RejectsEmptyFile)
{
    const std::string_view file = "";

    std::size_t cursor = 0;

    const std::optional<Block> block = next_block(file, cursor);

    EXPECT_FALSE(block.has_value());
    EXPECT_EQ(cursor, std::size_t{0});
}

TEST(NextBlockTest, RejectsOnlyNewlines)
{
    const std::string_view file = "\n\n\n";

    std::size_t cursor = 0;

    const std::optional<Block> block = next_block(file, cursor);

    EXPECT_FALSE(block.has_value());
    EXPECT_EQ(cursor, std::size_t{0});
}

//* Курсор на конце файла и за его пределами не двигается: функция только
//* сообщает, что записей больше нет

TEST(NextBlockTest, RejectsCursorAtEof)
{
    const std::string_view file = "Package: a\nVersion: 1.0\n\n";

    std::size_t cursor = file.size();

    const std::optional<Block> block = next_block(file, cursor);

    EXPECT_FALSE(block.has_value());
    EXPECT_EQ(cursor, file.size());
}

TEST(NextBlockTest, RejectsCursorPastEof)
{
    const std::string_view file = "Package: a\nVersion: 1.0\n\n";

    std::size_t cursor = file.size() + 10;

    const std::optional<Block> block = next_block(file, cursor);

    EXPECT_FALSE(block.has_value());
    EXPECT_EQ(cursor, file.size() + 10);
}

TEST(NextBlockTest, RejectsCursorAtNpos)
{
    const std::string_view file = "Package: a\nVersion: 1.0\n\n";

    std::size_t cursor = std::string_view::npos;

    const std::optional<Block> block = next_block(file, cursor);

    EXPECT_FALSE(block.has_value());
    EXPECT_EQ(cursor, std::string_view::npos);
}

TEST(NextBlockTest, AcceptsCrlfDelimiters)
{
    const std::string_view file = "Package: a\r\nVersion: 1.0\r\n\r\nPackage: b\r\nVersion: 2.0\r\n";

    std::size_t cursor = 0;

    const std::optional<Block> first = next_block(file, cursor);

    ASSERT_TRUE(first.has_value());

    EXPECT_EQ(first->payload, "Package: a\r\nVersion: 1.0");
    EXPECT_EQ(first->offset, std::size_t{0});

    const std::optional<Block> second = next_block(file, cursor);

    ASSERT_TRUE(second.has_value());

    EXPECT_EQ(second->payload, "Package: b\r\nVersion: 2.0");
    EXPECT_EQ(second->offset, file.find("Package: b"));
    EXPECT_EQ(cursor, std::string_view::npos);
}

TEST(NextBlockTest, AcceptsLeadingNewlinesBeforeFirstBlock)
{
    const std::string_view file = "\n\n\n\nPackage: busybox\nVersion: 1.36.1\n\n";

    std::size_t cursor = 0;

    const std::optional<Block> block = next_block(file, cursor);

    ASSERT_TRUE(block.has_value());

    EXPECT_EQ(block->payload, "Package: busybox\nVersion: 1.36.1");
    EXPECT_EQ(block->offset, std::size_t{4});
}

//* Извлечение значений полей по префиксам ключей, отсев строк-продолжений и битых записей

TEST(BlockExtractFieldsTest, AcceptsKnownFields)
{
    const Block block{
        .payload = "Package: busybox\nVersion: 1.36.1\nStatus: install ok installed",
        .offset  = 0
    };
    const Keys<2> keys{ "Package:", "Version:" };

    const std::optional<FieldValues<2>> fields = block.extract_fields(keys);

    ASSERT_TRUE(fields.has_value());

    EXPECT_EQ((*fields)[0], "busybox");
    EXPECT_EQ((*fields)[1], "1.36.1");
}

//* Строка-продолжение поля (Description) начинается с отступа и ключом не считается

TEST(BlockExtractFieldsTest, AcceptsIgnoringUnmatchedAndIndentedLines)
{
    const Block block{
        .payload = "Description: text\n Package: fake\nPackage: real\n",
        .offset  = 0
    };
    const Keys<1> keys{ "Package:" };

    const std::optional<FieldValues<1>> fields = block.extract_fields(keys);

    ASSERT_TRUE(fields.has_value());

    EXPECT_EQ((*fields)[0], "real");
}

TEST(BlockExtractFieldsTest, RejectsDuplicateKeys)
{
    const Block block{
        .payload = "Package: a\nVersion: 1.0\nVersion: 2.0\n",
        .offset  = 0
    };
    const Keys<2> keys{ "Package:", "Version:" };

    const std::optional<FieldValues<2>> fields = block.extract_fields(keys);

    EXPECT_FALSE(fields.has_value());
}

TEST(BlockExtractFieldsTest, AcceptsEmptyFieldValue)
{
    const Block block{
        .payload = "Description:\nPackage: foo\n",
        .offset  = 0
    };
    const Keys<2> keys{ "Description:", "Package:" };

    const std::optional<FieldValues<2>> fields = block.extract_fields(keys);

    ASSERT_TRUE(fields.has_value());

    EXPECT_FALSE((*fields)[0].has_value());
    EXPECT_EQ((*fields)[1], "foo");
}

TEST(BlockExtractFieldsTest, AcceptsFieldsWithoutSpacesAfterColon)
{
    const Block block{
        .payload = "Package:busybox\nVersion:1.36.1\n",
        .offset  = 0
    };
    const Keys<2> keys{ "Package:", "Version:" };

    const std::optional<FieldValues<2>> fields = block.extract_fields(keys);

    ASSERT_TRUE(fields.has_value());

    EXPECT_EQ((*fields)[0], "busybox");
    EXPECT_EQ((*fields)[1], "1.36.1");
}

TEST(BlockExtractFieldsTest, AcceptsEmptyBlock)
{
    const Block block{
        .payload = "",
        .offset  = 0
    };
    const Keys<2> keys{ "Package:", "Version:" };

    const std::optional<FieldValues<2>> fields = block.extract_fields(keys);

    ASSERT_TRUE(fields.has_value());

    EXPECT_FALSE((*fields)[0].has_value());
    EXPECT_FALSE((*fields)[1].has_value());
}

//* Пробелы, табы и \r вокруг значения обрезаются, значение остаётся срезом буфера:
//* сравнивается как string_view, а не как путь

TEST(BlockExtractFieldsTest, AcceptsWhitespaceAroundFieldValue)
{
    const Block block{
        .payload = "Package: \t  busybox \t \r\nVersion: \t 1.36.1   \n",
        .offset  = 0
    };
    const Keys<2> keys{ "Package:", "Version:" };

    const std::optional<FieldValues<2>> fields = block.extract_fields(keys);

    ASSERT_TRUE(fields.has_value());

    EXPECT_EQ((*fields)[0], "busybox");
    EXPECT_EQ((*fields)[1], "1.36.1");
}
