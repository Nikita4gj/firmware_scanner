#include <helpers/test_dir.hpp>

#include <gtest/gtest.h>

#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

#include <system_error>
#include <string_view>
#include <filesystem>
#include <algorithm>
#include <fstream>
#include <cstdlib>
#include <format>
#include <ranges>
#include <cerrno>
#include <string>
#include <ios>

namespace {
    namespace fs = std::filesystem;

    //* Каталог для временных файлов (TMPDIR или /tmp). При ошибке ADD_FAILURE и пустой путь
    fs::path temp_root()
    {
        std::error_code ec;
        fs::path root = fs::temp_directory_path(ec);

        if(ec)
        {
            ADD_FAILURE() << "Не найден каталог для временных файлов (TMPDIR или /tmp): " << ec.message();
            return {};
        }

        return root;
    }

    //* Уникальный каталог <temp_root>/binoriq_<tag>-XXXXXX. При ошибке ADD_FAILURE и пустой путь
    fs::path create_temp_dir(std::string_view tag)
    {
        const fs::path root = temp_root();

        if(root.empty())
            return {};

        //* Шаблон для mkdtemp: "binoriq_<tag>-XXXXXX". Хвост из 6 X обязателен,
        //* поэтому его добавляет функция, а не вызывающий код.
        //* tag берётся через std::string, так как string_view не обязан заканчиваться нулём
        std::string buffer = (root / ("binoriq_" + std::string(tag) + "-XXXXXX")).string();

        if(::mkdtemp(buffer.data()) == nullptr)
        {
            const int err = errno;
            ADD_FAILURE() << "Не удалось создать временную директорию: "
                          << std::error_code(err, std::generic_category()).message();
            return {};
        }

        return fs::path(buffer);
    }

    //* "Suite.Name" текущего теста. В именах параметризованных тестов есть '/',
    //* в имени каталога он стал бы разделителем пути
    std::string current_test_tag()
    {
        const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();

        std::string tag = std::string(info->test_suite_name()) + "." + info->name();
        std::ranges::replace(tag, '/', '_');

        return tag;
    }
}

namespace binoriq::test {
    bool check_pref(const fs::path& path, const fs::path& pref)
    {
        const auto norm_path = fs::weakly_canonical(path);
        const auto norm_pref = fs::weakly_canonical(pref);

        const auto rel = norm_path.lexically_relative(norm_pref);

        return !rel.empty() && *rel.begin() != ".." && *rel.begin() != ".";
    }

    TempDir::TempDir(std::string_view tag) : path_{create_temp_dir(tag)} {}

    TempDir::~TempDir()
    {
        if(path_.empty())
            return;

        std::error_code ec;
        fs::remove_all(path_, ec);

        if(ec)
        {
            ADD_FAILURE() << std::format("Временная директория {0} не удалена: {1}\n"
                                         "Удалить вручную: chmod -R u+rwx {0} && rm -r {0}",
                                         path_.string(), ec.message());
        }
    }

    const fs::path& TempDir::path() const noexcept
    {
        return path_;
    }

    //* path_to_root присваивается в теле конструктора, а не в списке инициализации:
    //* поле объявлено раньше temp_dir_, и в списке temp_dir_ был бы ещё не создан.
    TempDirTest::TempDirTest() : temp_dir_{current_test_tag()}
    {
        path_to_root = temp_dir_.path();
    }

    void TempDirTest::SetUp()
    {
        ASSERT_FALSE(path_to_root.empty()) << "Временный каталог не создан, причина выше";
    }

    void TempDirPermsTest::SetUp()
    {
        TempDirTest::SetUp();

        if(HasFatalFailure())
            return;

        if(::geteuid() == 0)
            GTEST_SKIP() << "Запущено от root: root обходит проверку прав (CAP_DAC_OVERRIDE)";
    }

    void TempDirPermsTest::TearDown()
    {
        for(const auto& path : changed_perms_ | std::views::reverse)
        {
            std::error_code ec;
            fs::permissions(path, fs::perms::owner_all, fs::perm_options::replace, ec);
            EXPECT_FALSE(ec) << "Не удалось вернуть права " << path << ": " << ec.message();
        }
    }

    void TempDirPermsTest::set_perms(const fs::path& path, fs::perms perms)
    {
        std::error_code ec;

        //* check_pref не пропускает сам каталог, его проверяет equivalent
        ASSERT_TRUE(check_pref(path, path_to_root) || fs::equivalent(path, path_to_root, ec))
            << path << " лежит вне временного каталога " << path_to_root;

        fs::permissions(path, perms, fs::perm_options::replace, ec);
        ASSERT_FALSE(ec) << "Не удалось изменить права " << path << ": " << ec.message();

        changed_perms_.emplace_back(path);
    }

    void create_dir(const fs::path& path_to_dir)
    {
        std::error_code ec;

        if(fs::exists(path_to_dir, ec))
            return;

        ASSERT_FALSE(ec) << "Не удалось проверить каталог " << path_to_dir << ": " << ec.message();

        fs::create_directories(path_to_dir, ec);
        ASSERT_FALSE(ec) << "Не удалось создать каталог " << path_to_dir << ": " << ec.message();
    }

    void create_fifo(const fs::path& path_to_fifo)
    {
        constexpr mode_t fifo_mode = 0600;

        const int res = ::mkfifo(path_to_fifo.c_str(), fifo_mode);
        const int err = errno;

        ASSERT_EQ(res, 0) << "Ошибка при создании FIFO " << path_to_fifo << ": "
                          << std::error_code(err, std::generic_category()).message();
    }

    //* mknod с S_IFSOCK создаёт только запись в каталоге, без сокета за ней:
    //* то же, что остаётся после bind и close. Прав root не нужно (man 2 mknod)
    void create_socket_file(const fs::path& path_to_socket)
    {
        constexpr mode_t socket_mode = 0600;

        const int res = ::mknod(path_to_socket.c_str(), S_IFSOCK | socket_mode, 0);
        const int err = errno;

        ASSERT_EQ(res, 0) << "Ошибка при создании файла сокета " << path_to_socket << ": "
                          << std::error_code(err, std::generic_category()).message();
    }

    void create_file(const fs::path& path_to_file, std::span<const std::byte> content)
    {
        ASSERT_NO_FATAL_FAILURE(create_dir(path_to_file.parent_path()));

        std::ofstream file(path_to_file, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(file.is_open()) << "Не удалось открыть на запись " << path_to_file;

        if(!content.empty())
        {
            file.write(reinterpret_cast<const char*>(content.data()),
                       static_cast<std::streamsize>(content.size()));
        }

        //* До close данные могут лежать в буфере потока: ошибка записи видна только после сброса
        file.close();
        ASSERT_TRUE(file.good()) << "Не удалось записать " << path_to_file;
    }

    void create_copy(const fs::path& from, const fs::path& to)
    {
        std::error_code ec;

        const bool from_exists = fs::exists(from, ec);
        ASSERT_FALSE(ec) << "Не удалось проверить " << from << ": " << ec.message();
        ASSERT_TRUE(from_exists) << "Нет исходного файла " << from;

        const bool dir_exists = fs::exists(to.parent_path(), ec);
        ASSERT_FALSE(ec) << "Не удалось проверить " << to.parent_path() << ": " << ec.message();
        ASSERT_TRUE(dir_exists) << "Нет каталога " << to.parent_path();

        fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
        ASSERT_FALSE(ec) << "Не удалось скопировать " << from << " в " << to << ": " << ec.message();
    }
}
