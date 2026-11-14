#include <binoriq/walk/list_files.hpp>
#include <helpers/printers.hpp>
#include <helpers/test_dir.hpp>
#include <binoriq/walk/Walk.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <unistd.h>

#include <system_error>
#include <string_view>
#include <filesystem>
#include <functional>
#include <algorithm>
#include <ostream>
#include <string>
#include <vector>

namespace {
    namespace fs = std::filesystem;

    using namespace binoriq::test;

    using binoriq::walk::WalkResult;
    using binoriq::walk::WalkError;
    using binoriq::walk::Errors;
    using binoriq::walk::Files;
    using binoriq::walk::list_files;

    using std::errc;

    struct LockedDir
    {
        fs::path  path;                                 //* Директория, относительно base
        fs::perms perms = fs::perms::none;              //* Права, которые ей выставить
    };

    struct FolderParam
    {
        std::string_view test_name;                     //* Имя теста

        fs::path path_to_root;                          //* Путь к корню, относительно base
        std::vector<LockedDir> locked_dirs;             //* Директории, которые надо закрыть, относительно base

        void (*build)(const FolderParam* const self);   //* Функция, которая строит корень и особые объекты случая.
                                                        //* locked_dirs и expected_files фикстура создаёт после неё

        Files  expected_files;                          //* Ожидаемый вывод файлов
        Errors expected_errors;                         //* Ожидаемые ошибки

        void set_up(const fs::path& base)
        {
            auto base_add = [&base](fs::path& path){ path = base / path; };

            base_add(path_to_root);

            //* Вложенные каталоги закрываются раньше родителя: в закрытый родитель уже не войти
            std::ranges::sort(locked_dirs, [](const auto& l, const auto& r)
                              { return std::greater()(l.string().size(), r.string().size()); },
                              &LockedDir::path);

            std::ranges::for_each(locked_dirs,     base_add, &LockedDir::path);
            std::ranges::for_each(expected_files,  base_add);
            std::ranges::for_each(expected_errors, base_add, &WalkError::path);

            ASSERT_NO_FATAL_FAILURE(build(this));

            //* Общая часть всех случаев. Идёт после build, потому что build может сделать
            //* корень ссылкой, а create_file создал бы его обычным каталогом
            ASSERT_NO_FATAL_FAILURE(std::ranges::for_each(locked_dirs, create_dir, &LockedDir::path));
            ASSERT_NO_FATAL_FAILURE(std::ranges::for_each(expected_files, [](const fs::path& path) { create_file(path); }));
        }

        friend void PrintTo(const FolderParam& param, std::ostream* os)
        {
            *os << "{ path: " << param.path_to_root
                << ", test_name: " << param.test_name << " }";
        }
    };

    std::string case_name(const ::testing::TestParamInfo<FolderParam>& info)
    {
        return std::string(info.param.test_name);
    }

    class ListFilesTest : public TempDirPermsTest, public ::testing::WithParamInterface<FolderParam>
    {
        protected:
            //* Методы

            void SetUp() override
            {
                TempDirPermsTest::SetUp();

                if(HasFatalFailure())
                    return;

                if(!folder_params_.locked_dirs.empty() && ::geteuid() == 0)
                    GTEST_SKIP() << "Запущено от root: root обходит проверку прав (CAP_DAC_OVERRIDE)";

                ASSERT_NO_FATAL_FAILURE(folder_params_.set_up(path_to_root));

                for(const auto& dir : folder_params_.locked_dirs)
                    ASSERT_NO_FATAL_FAILURE(set_perms(dir.path, dir.perms));

                //* Дальше path_to_root — корень обхода внутри временного каталога
                path_to_root = folder_params_.path_to_root;
            }

            //* Порядок обхода не задан: сравнивается состав без учёта порядка
            void check_output(const WalkResult& result)
            {
                EXPECT_THAT(result.files,  ::testing::UnorderedElementsAreArray(folder_params_.expected_files));
                EXPECT_THAT(result.errors, ::testing::UnorderedElementsAreArray(folder_params_.expected_errors));
            }

        private:
            //* Поля

            FolderParam folder_params_ = GetParam();
    };
}

TEST_P(ListFilesTest, MatchesExpected)
{
    const auto result = list_files(path_to_root);

    check_output(result);
}

//* Корень обхода
const std::vector<FolderParam> ROOT_CASES{
    {
        "Missing",
        "rootfs",
        {},
        +[](const FolderParam* const) {},
        {},
        { {"rootfs", std::make_error_code(errc::no_such_file_or_directory)} }
    },
    {
        "IsFile",
        "rootfs",
        {},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_file(self->path_to_root));
        },
        {},
        { {"rootfs", std::make_error_code(errc::not_a_directory)} }
    },
    {
        "TrailingSlash",
        "rootfs/",
        {},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));
        },
        {"rootfs/etc/banner", "rootfs/etc/openwrt_release"},
        {}
    },
    {
        "SymlinkToDir",
        "rootfs",
        {},
        +[](const FolderParam* const self)
        {
            const fs::path real_root = self->path_to_root.parent_path() / "squashfs-root";
            ASSERT_NO_FATAL_FAILURE(create_dir(real_root));

            ASSERT_NO_THROW(fs::create_symlink(real_root, self->path_to_root));
        },
        {"rootfs/etc/banner", "rootfs/usr/lib/os-release"},
        {}
    }
};

//* Обычные файлы и каталоги
const std::vector<FolderParam> REGULAR_CASES{
    {
        "EmptyRoot",
        "rootfs",
        {},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));
        },
        {},
        {}
    },
    {
        "EmptySubdirs",
        "rootfs",
        {},
        +[](const FolderParam* const self)
        {
            const std::vector<fs::path> dirs{self->path_to_root / "proc",
                                             self->path_to_root / "tmp",
                                             self->path_to_root / "usr/lib/opkg/info"};

            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));
            ASSERT_NO_FATAL_FAILURE(std::ranges::for_each(dirs, create_dir));
        },
        {},
        {}
    },
    {
        "NestedFiles",
        "rootfs",
        {},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));
        },
        {"rootfs/bin/busybox", "rootfs/etc/config/network", "rootfs/lib/libc.so", "rootfs/usr/lib/libuci.so"},
        {}
    }
};

//* Символьные ссылки: в вывод не попадают
const std::vector<FolderParam> SYMLINK_CASES{
    {
        "ToFile",
        "rootfs",
        {},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root / "bin"));

            //* Как апплеты busybox: относительная ссылка на соседний файл
            ASSERT_NO_THROW(fs::create_symlink("busybox", self->path_to_root / "bin/sh"));
        },
        {"rootfs/bin/busybox"},
        {}
    },
    {
        "ToDir",
        "rootfs",
        {},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));

            ASSERT_NO_THROW(fs::create_symlink(self->path_to_root / "usr/lib",
                                               self->path_to_root / "lib64"));
        },
        {"rootfs/etc/banner", "rootfs/usr/lib/libubox.so"},
        {}
    },
    {
        "ToRoot",
        "rootfs",
        {},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));

            ASSERT_NO_THROW(fs::create_symlink(self->path_to_root, self->path_to_root / "rom"));
        },
        {"rootfs/etc/banner"},
        {}
    },
    {
        "ToRootParent",
        "rootfs",
        {},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));

            ASSERT_NO_THROW(fs::create_symlink(self->path_to_root.parent_path(),
                                               self->path_to_root / "overlay"));
        },
        {"rootfs/etc/banner"},
        {}
    },
    {
        "Broken",
        "rootfs",
        {},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root / "etc"));

            //* Как в OpenWrt: цель появляется только на работающем устройстве
            ASSERT_NO_THROW(fs::create_symlink(self->path_to_root / "tmp/resolv.conf.d/resolv.conf.auto",
                                               self->path_to_root / "etc/resolv.conf"));
        },
        {"rootfs/etc/banner"},
        {}
    }
};

//* Права. Файлы, созданные в build, лежат в закрытых каталогах и в вывод попасть не должны
const std::vector<FolderParam> PERMISSION_CASES{
    {
        "RootClosed",
        "rootfs",
        {{"rootfs"}},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));
            ASSERT_NO_FATAL_FAILURE(create_file(self->path_to_root / "bin/busybox"));
        },
        {},
        { {"rootfs", std::make_error_code(errc::permission_denied)} }
    },
    {
        "SubdirClosed",
        "rootfs",
        {{"rootfs/root"}},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));
            ASSERT_NO_FATAL_FAILURE(create_file(self->path_to_root / "root/.ash_history"));
        },
        {"rootfs/etc/banner"},
        { {"rootfs/root", std::make_error_code(errc::permission_denied)} }
    },
    {
        "NestedClosed",
        "rootfs",
        {{"rootfs/etc/ssl"}, {"rootfs/etc/ssl/private"}},
        +[](const FolderParam* const self)
        {
            ASSERT_GT(self->locked_dirs.size(), 1u) << "Случаю нужны хотя бы два закрытых каталога";

            bool has_nested = false;

            for(const auto& dir : self->locked_dirs)
                for(const auto& pref : self->locked_dirs)
                    has_nested |= check_pref(dir.path, pref.path);

            ASSERT_TRUE(has_nested) << "Среди закрытых каталогов нет вложенных друг в друга";

            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));
            ASSERT_NO_FATAL_FAILURE(create_file(self->path_to_root / "etc/ssl/openssl.cnf"));
            ASSERT_NO_FATAL_FAILURE(create_file(self->path_to_root / "etc/ssl/private/server.key"));
        },
        {"rootfs/etc/banner"},
        { {"rootfs/etc/ssl", std::make_error_code(errc::permission_denied)} }
    },
    {
        "RootReadOnly",
        "rootfs",
        {{"rootfs", fs::perms::owner_read}},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));

            ASSERT_NO_FATAL_FAILURE(std::ranges::for_each(self->expected_errors, create_dir,
                                                          &WalkError::path));

            ASSERT_NO_FATAL_FAILURE(create_file(self->path_to_root / "lib/libc.so"));
            ASSERT_NO_FATAL_FAILURE(create_file(self->path_to_root / "usr/bin/opkg"));
        },
        {"rootfs/init", "rootfs/linuxrc"},
        { {"rootfs/lib", std::make_error_code(errc::permission_denied)},
          {"rootfs/usr", std::make_error_code(errc::permission_denied)} }
    },
    {
        "SubdirReadOnly",
        "rootfs",
        {{"rootfs/www", fs::perms::owner_read}},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));

            //* Каждая ожидаемая ошибка здесь подкаталог внутри www
            ASSERT_NO_FATAL_FAILURE(std::ranges::for_each(self->expected_errors, create_dir,
                                                          &WalkError::path));

            ASSERT_NO_FATAL_FAILURE(create_file(self->path_to_root / "www/cgi-bin/luci"));
        },
        {"rootfs/etc/banner", "rootfs/www/index.html"},
        { {"rootfs/www/cgi-bin", std::make_error_code(errc::permission_denied)} }
    },
    {
        "SubdirSearchOnly",
        "rootfs",
        {{"rootfs/sbin", fs::perms::owner_exec}},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));

            ASSERT_NO_FATAL_FAILURE(std::ranges::for_each(self->expected_errors, create_dir,
                                                          &WalkError::path));

            ASSERT_NO_FATAL_FAILURE(create_file(self->path_to_root / "sbin/dropbear"));
        },
        {"rootfs/etc/banner"},
        { {"rootfs/sbin", std::make_error_code(errc::permission_denied)} }
    }
};

//* Необычные имена и типы файлов
const std::vector<FolderParam> SPECIAL_CASES{
    {
        "UnusualNames",
        ".rootfs",
        {},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));
        },
        //* Два пробела, перевод строки, точка в начале, байты не из UTF-8
        {".rootfs/etc/rc.d/S10  boot", ".rootfs/www/luci\nstatic/app.js",
         ".rootfs/etc/.extroot-uuid", ".rootfs/usr/share/\xff\xfe.bin"},
        {}
    },
    {
        "SocketSkipped",
        "rootfs",
        {},
        +[](const FolderParam* const self)
        {
            const fs::path socket_path = self->path_to_root / "run/udev/control";
            ASSERT_NO_FATAL_FAILURE(create_dir(socket_path.parent_path()));

            ASSERT_NO_FATAL_FAILURE(create_socket_file(socket_path));

            ASSERT_TRUE(fs::is_socket(socket_path)) << socket_path << " не сокет";
        },
        {"rootfs/etc/inittab"},
        {}
    },
    {
        "FifoSkipped",
        "rootfs",
        {},
        +[](const FolderParam* const self)
        {
            const fs::path fifo_path = self->path_to_root / "dev/initctl";
            ASSERT_NO_FATAL_FAILURE(create_dir(fifo_path.parent_path()));

            //* В sysvinit /dev/initctl как раз FIFO
            ASSERT_NO_FATAL_FAILURE(create_fifo(fifo_path));
        },
        {"rootfs/etc/inittab"},
        {}
    },
    {
        "HardLinkBothNames",
        "rootfs",
        {},
        +[](const FolderParam* const self)
        {
            const fs::path busybox = self->path_to_root / "bin/busybox";
            const fs::path init    = self->path_to_root / "sbin/init";

            ASSERT_NO_FATAL_FAILURE(create_file(busybox));
            ASSERT_NO_FATAL_FAILURE(create_dir(init.parent_path()));

            ASSERT_NO_THROW(fs::create_hard_link(busybox, init));
            ASSERT_TRUE(fs::equivalent(busybox, init)) << init << " не жёсткая ссылка на " << busybox;
        },
        {"rootfs/bin/busybox", "rootfs/sbin/init"},
        {}
    }
};

INSTANTIATE_TEST_SUITE_P(Root,        ListFilesTest, ::testing::ValuesIn(ROOT_CASES),       case_name);
INSTANTIATE_TEST_SUITE_P(Regular,     ListFilesTest, ::testing::ValuesIn(REGULAR_CASES),    case_name);
INSTANTIATE_TEST_SUITE_P(Symlinks,    ListFilesTest, ::testing::ValuesIn(SYMLINK_CASES),    case_name);
INSTANTIATE_TEST_SUITE_P(Permissions, ListFilesTest, ::testing::ValuesIn(PERMISSION_CASES), case_name);
INSTANTIATE_TEST_SUITE_P(Special,     ListFilesTest, ::testing::ValuesIn(SPECIAL_CASES),    case_name);
