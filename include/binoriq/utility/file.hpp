#pragma once

#include <binoriq/utility/Fd.hpp>

#include <sys/types.h>
#include <sys/stat.h>

#include <system_error>
#include <filesystem>
#include <optional>
#include <cstdint>
#include <cstddef>
#include <vector>

//* Обёртки над вызовами POSIX для работы с файлом. Ошибки ОС кладутся в ec в generic_category
namespace binoriq::utility {
    using FileBuffer = std::vector<std::uint8_t>;

    //* Открывает файл с флагами open(2). При ошибке Fd пустой, errno в ec
    [[nodiscard]] Fd open_file(const std::filesystem::path& path_to_file, int flags, std::error_code& ec);

    //* Открытый обычный файл и его размер по fstat
    struct RegularFile
    {
        Fd          fd;
        std::size_t size;
    };

    //* Открывает обычный файл на чтение. Ссылку в последнем компоненте пути не
    //* открывает (O_NOFOLLOW), канала без писателя не ждёт (O_NONBLOCK). Тип и
    //* размер берутся у открытого дескриптора, поэтому относятся к тому же файлу.
    //* Объект: обычный файл, fd открыт.
    //* nullopt и чистый ec: не обычный файл (канал, сокет, устройство).
    //* nullopt и ошибка в ec: errno от open или fstat; is_a_directory для каталога;
    //* too_many_symbolic_link_levels для ссылки в последнем компоненте пути
    [[nodiscard]] std::optional<RegularFile> open_regular_file(const std::filesystem::path& path_to_file,
                                                               std::error_code& ec);

    //* struct stat открытого файла по fstat. При ошибке структура обнулена, а в ec
    //* bad_file_descriptor для пустого Fd или errno от fstat
    [[nodiscard]] struct stat get_file_stat(const Fd& fd, std::error_code& ec);

    //* Читает nbytes байт с позиции pos файла в file_buffer, начиная с индекса pos.
    //* Всегда возвращает позицию после прочитанного, в том числе при ошибке. Если ничего не прочитано, это pos.
    //* Ошибки в ec: bad_file_descriptor для пустого Fd; invalid_argument при pos < 0;
    //* buffer_too_small, если pos + nbytes не помещается в file_buffer; file_too_short, если файл
    //* кончился раньше; errno от pread в generic_category
    [[nodiscard]] off_t read_from_file(const Fd& fd, FileBuffer& file_buffer, off_t pos, std::size_t nbytes, std::error_code& ec);

    //* Читает обычный файл целиком: open_regular_file, проверка размера, read_from_file.
    //* Объект: буфер с содержимым, у пустого файла пустой.
    //* nullopt и чистый ec: не обычный файл (канал, сокет, устройство).
    //* nullopt и ошибка в ec: всё, что дают open_regular_file и read_from_file;
    //* file_too_large, если файл больше max_size — проверяется до выделения памяти
    [[nodiscard]] std::optional<FileBuffer> read_regular_file(const std::filesystem::path& path_to_file,
                                                              std::size_t max_size, std::error_code& ec);
}
