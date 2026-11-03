#include <binoriq/report/report_path.hpp>

#include <system_error>
#include <filesystem>
#include <algorithm>
#include <string>
#include <vector>

namespace {
    namespace fs = std::filesystem;
}

namespace binoriq::report {
    bool check_root(const fs::path& root, std::error_code& ec)
    {
        ec.clear();

        const fs::file_status status = fs::status(root, ec);

        if(ec)
            return false;

        if(status.type() != fs::file_type::directory)
        {
            ec = std::make_error_code(std::errc::not_a_directory);
            return false;
        }

        //* Каталог без права на чтение обойти нельзя, это тоже кривой вход
        fs::directory_iterator it(root, ec);

        return !ec;
    }

    std::string report_path(const fs::path& file, const fs::path& root)
    {
        return file.lexically_relative(root).generic_string();
    }

    std::vector<std::string> report_paths(const walk::Files& files, const fs::path& root)
    {
        std::vector<std::string> paths;
        paths.reserve(files.size());

        for(const auto& file : files)
            paths.emplace_back(report_path(file, root));

        //* std::string сравнивает как unsigned char, то есть побайтово
        std::ranges::sort(paths);

        return paths;
    }
}
