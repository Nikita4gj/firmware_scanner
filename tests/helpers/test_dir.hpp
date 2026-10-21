#pragma once

#include <gtest/gtest.h>

#include <string_view>
#include <filesystem>
#include <cstddef>
#include <vector>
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

    //* Фикстура с временным каталогом в path_to_root, каталог назван по имени теста
    class TempDirTest : public ::testing::Test
    {
        protected:
            std::filesystem::path path_to_root;

            TempDirTest();

            void SetUp() override;

        private:
            TempDir temp_dir_;
    };

    //* Для тестов прав: root обходит проверку прав (CAP_DAC_OVERRIDE), под ним тесты пропускаются.
    //* Права, изменённые через set_perms, TearDown возвращает в обратном порядке
    //* до удаления каталога: без w и x у каталога его содержимое не удалить
    class TempDirPermsTest : public TempDirTest
    {
        protected:
            void SetUp() override;
            void TearDown() override;

            void set_perms(const std::filesystem::path& path, std::filesystem::perms perms);

        private:
            std::vector<std::filesystem::path> changed_perms_;
    };
}
