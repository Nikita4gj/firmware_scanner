#include <otsos/walk/list_files.hpp>
#include <helpers/test_dir.hpp>
#include <otsos/walk/Walk.hpp>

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

    using namespace otsos::test;

    using enum std::errc;

    constexpr std::string_view base_tag = "walk_test";
}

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

    void (*build)(const FolderParam* const self);   //* Лямбда, которая строит корень и особые объекты случая.
                                                    //* locked_dirs и expected_files фикстура создаёт после неё

    otsos::walk::Files  expected_files;             //* Ожидаемый вывод файлов
    otsos::walk::Errors expected_errors;            //* Ожидаемые ошибки

    void SetUpFolderParams(const fs::path& base)
    {
        if(!locked_dirs.empty() && geteuid() == 0)
            GTEST_SKIP() << "Запущено от root: root обходит проверку прав (CAP_DAC_OVERRIDE), "
                            "закрытые каталоги для него открыты";

        auto base_add = [&base](fs::path& path){ path = base / path; };

        base_add(path_to_root);

        std::ranges::sort(locked_dirs, [](const auto& l, const auto& r)
                          { return std::greater()(l.string().size(), r.string().size()); },
                          &LockedDir::path);
        std::ranges::sort(expected_files);
        std::ranges::sort(expected_errors, {}, &otsos::walk::WalkError::path);

        std::ranges::for_each(locked_dirs,     base_add, &LockedDir::path);
        std::ranges::for_each(expected_files,  base_add);
        std::ranges::for_each(expected_errors, base_add, &otsos::walk::WalkError::path);

        ASSERT_NO_FATAL_FAILURE(build(this));

        //* Общая часть всех случаев. Идёт после build, потому что build может сделать
        //* корень ссылкой, а create_file создал бы его обычным каталогом
        ASSERT_NO_FATAL_FAILURE(std::ranges::for_each(locked_dirs, create_dir, &LockedDir::path));
        ASSERT_NO_FATAL_FAILURE(std::ranges::for_each(expected_files, [](const fs::path& path) { create_file(path); }));

        if(!locked_dirs.empty())
        {
            ASSERT_NO_FATAL_FAILURE(
                std::ranges::for_each(locked_dirs, [&base](const fs::path& path)
                                      { ASSERT_TRUE(check_pref(path, base)); },
                                      &LockedDir::path)
            );

            auto lock_dir = [](const LockedDir& dir)
            {
                ASSERT_TRUE(fs::is_directory(dir.path));

                fs::permissions(dir.path, dir.perms, fs::perm_options::replace);
            };
            ASSERT_NO_FATAL_FAILURE(std::ranges::for_each(locked_dirs, lock_dir));
        }
    }

    void TearDownFolderParams()
    {
        if(!locked_dirs.empty())
        {
            std::ranges::reverse(locked_dirs);

            auto open_dir = [](const fs::path& dir)
            {
                if(fs::is_directory(dir))
                {
                    ASSERT_NO_THROW(fs::permissions(dir, fs::perms::owner_all, fs::perm_options::replace));
                }
            };
            ASSERT_NO_FATAL_FAILURE(std::ranges::for_each(locked_dirs, open_dir, &LockedDir::path));
        }
    }
};

void PrintTo(const FolderParam& param, std::ostream* os)
{
    *os << "{ path: " << param.path_to_root
        << ", test_name: " << param.test_name << " }";
}

//* gtest ищет PrintTo через ADL, поэтому она лежит в namespace самого типа
namespace otsos::walk {
    void PrintTo(const WalkError& error, std::ostream* os)
    {
        *os << "{ path: " << error.path << ", error: " << error.ec.message() << " }";
    }
}

namespace {
    std::string case_name(const ::testing::TestParamInfo<FolderParam>& info)
    {
        return std::string(info.param.test_name);
    }
}

class ListFilesTest : public ::testing::TestWithParam<FolderParam>
{
    protected:
        fs::path path_to_root;

        void SetUp() override
        {
            ASSERT_FALSE(temp_dir_.path().empty());
            folder_params_.SetUpFolderParams(temp_dir_.path());

            path_to_root = folder_params_.path_to_root;
        }

        void CheckOutput(const otsos::walk::WalkResult& res)
        {
            EXPECT_EQ(res.files,  folder_params_.expected_files);
            EXPECT_EQ(res.errors, folder_params_.expected_errors);
        }

        void TearDown() override
        {
            folder_params_.TearDownFolderParams();
        }

    private:
        FolderParam folder_params_ = GetParam();
        TempDir     temp_dir_{base_tag};
};

TEST_P(ListFilesTest, MatchesExpected)
{
    const auto res = otsos::walk::list_files(path_to_root);

    CheckOutput(res);
}

//* Корень обхода
const std::vector<FolderParam> kRootCases{
    {
        "Missing",
        "rootfs",
        {},
        +[](const FolderParam* const) {},
        {},
        { {"rootfs", std::make_error_code(no_such_file_or_directory)} }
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
        { {"rootfs", std::make_error_code(not_a_directory)} }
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
const std::vector<FolderParam> kRegularCases{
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
const std::vector<FolderParam> kSymlinkCases{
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
const std::vector<FolderParam> kPermissionCases{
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
        { {"rootfs", std::make_error_code(permission_denied)} }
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
        { {"rootfs/root", std::make_error_code(permission_denied)} }
    },
    {
        "NestedClosed",
        "rootfs",
        {{"rootfs/etc/ssl"}, {"rootfs/etc/ssl/private"}},
        +[](const FolderParam* const self)
        {
            ASSERT_TRUE(self->locked_dirs.size() > 1);

            bool cond = false;

            for(const auto& dir : self->locked_dirs)
            {
                for(const auto& pref : self->locked_dirs)
                {
                    cond |= check_pref(dir.path, pref.path);
                }
            }

            ASSERT_TRUE(cond);

            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));
            ASSERT_NO_FATAL_FAILURE(create_file(self->path_to_root / "etc/ssl/openssl.cnf"));
            ASSERT_NO_FATAL_FAILURE(create_file(self->path_to_root / "etc/ssl/private/server.key"));
        },
        {"rootfs/etc/banner"},
        { {"rootfs/etc/ssl", std::make_error_code(permission_denied)} }
    },
    {
        "RootReadOnly",
        "rootfs",
        {{"rootfs", fs::perms::owner_read}},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));

            ASSERT_NO_FATAL_FAILURE(std::ranges::for_each(self->expected_errors, create_dir,
                                                          &otsos::walk::WalkError::path));

            ASSERT_NO_FATAL_FAILURE(create_file(self->path_to_root / "lib/libc.so"));
            ASSERT_NO_FATAL_FAILURE(create_file(self->path_to_root / "usr/bin/opkg"));
        },
        {"rootfs/init", "rootfs/linuxrc"},
        { {"rootfs/lib", std::make_error_code(permission_denied)},
          {"rootfs/usr", std::make_error_code(permission_denied)} }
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
                                                          &otsos::walk::WalkError::path));

            ASSERT_NO_FATAL_FAILURE(create_file(self->path_to_root / "www/cgi-bin/luci"));
        },
        {"rootfs/etc/banner", "rootfs/www/index.html"},
        { {"rootfs/www/cgi-bin", std::make_error_code(permission_denied)} }
    },
    {
        "SubdirSearchOnly",
        "rootfs",
        {{"rootfs/sbin", fs::perms::owner_exec}},
        +[](const FolderParam* const self)
        {
            ASSERT_NO_FATAL_FAILURE(create_dir(self->path_to_root));

            ASSERT_NO_FATAL_FAILURE(std::ranges::for_each(self->expected_errors, create_dir,
                                                          &otsos::walk::WalkError::path));

            ASSERT_NO_FATAL_FAILURE(create_file(self->path_to_root / "sbin/dropbear"));
        },
        {"rootfs/etc/banner"},
        { {"rootfs/sbin", std::make_error_code(permission_denied)} }
    }
};

//* Необычные имена и типы файлов
const std::vector<FolderParam> kSpecialCases{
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

            ASSERT_TRUE(fs::is_socket(socket_path));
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
            ASSERT_TRUE(fs::equivalent(busybox, init));
        },
        {"rootfs/bin/busybox", "rootfs/sbin/init"},
        {}
    }
};

INSTANTIATE_TEST_SUITE_P(Root,        ListFilesTest, ::testing::ValuesIn(kRootCases),       case_name);
INSTANTIATE_TEST_SUITE_P(Regular,     ListFilesTest, ::testing::ValuesIn(kRegularCases),    case_name);
INSTANTIATE_TEST_SUITE_P(Symlinks,    ListFilesTest, ::testing::ValuesIn(kSymlinkCases),    case_name);
INSTANTIATE_TEST_SUITE_P(Permissions, ListFilesTest, ::testing::ValuesIn(kPermissionCases), case_name);
INSTANTIATE_TEST_SUITE_P(Special,     ListFilesTest, ::testing::ValuesIn(kSpecialCases),    case_name);
