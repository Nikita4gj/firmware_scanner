#pragma once

#include <string_view>
#include <filesystem>
#include <cstddef>
#include <span>

namespace otsos::test {
    bool check_pref(const std::filesystem::path& path, const std::filesystem::path& pref);

    void create_dir        (const std::filesystem::path& path_to_dir);
    void create_fifo       (const std::filesystem::path& path_to_fifo);
    void create_socket_file(const std::filesystem::path& path_to_socket);
    void create_file       (const std::filesystem::path& path_to_file, std::span<const std::byte> content = {});

    //* Временный каталог <TMPDIR или /tmp>/otsos_<tag>-XXXXXX, живёт столько же, сколько объект.
    //* Не удалось создать: ADD_FAILURE и пустой path(), проверка через ASSERT на стороне теста.
    //* Не удалось удалить: ADD_FAILURE с командой для ручного удаления
    class TempDir
    {
        public:
            explicit TempDir(std::string_view tag);
            ~TempDir();

            TempDir           (const TempDir&) = delete;
            TempDir& operator=(const TempDir&) = delete;

            TempDir           (TempDir&&)      = delete;
            TempDir& operator=(TempDir&&)      = delete;

            const std::filesystem::path& path() const noexcept;

        private:
            const std::filesystem::path path_;
    };
}
