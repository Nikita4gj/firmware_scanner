#include <binoriq/layers/l1/Block.hpp>

#include <string_view>
#include <optional>
#include <cstddef>

namespace {
    //* Конец записи — перевод строки, за которым сразу идёт пустая строка: \n\n в файле
    //* с LF или \n\r\n в файле с CRLF. Возвращает позицию этого перевода строки или npos,
    //* если пустой строки до конца файла нет
    std::size_t find_record_end(std::string_view file, std::size_t from)
    {
        for(std::size_t pos = file.find('\n', from); pos != std::string_view::npos; pos = file.find('\n', pos + 1))
        {
            //* pos < size(), поэтому substr(pos + 1) не выходит за конец и не бросает
            const std::string_view after = file.substr(pos + 1);

            if(after.starts_with('\n') || after.starts_with("\r\n"))
                return pos;
        }

        return std::string_view::npos;
    }
}

namespace binoriq::layers::l1 {
    std::optional<Block> next_block(std::string_view file, std::size_t& cursor)
    {
        if(cursor >= file.size())
            return std::nullopt;

        const std::size_t block_start = file.find_first_not_of("\n\r", cursor);

        if(block_start == std::string_view::npos)
            return std::nullopt;

        const std::size_t block_end = find_record_end(file, block_start);

        std::string_view block = (block_end == std::string_view::npos)
            ? file.substr(block_start, file.find_last_not_of("\n\r") - block_start + 1)
            : file.substr(block_start, block_end - block_start);

        //* В файле с CRLF перед разделителем остаётся \r последней строки записи
        if(block.ends_with('\r'))
            block.remove_suffix(1);

        cursor = block_end;

        return Block{ .payload = block, .offset = block_start };
    }
}
