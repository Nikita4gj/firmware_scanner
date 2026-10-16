#include <otsos/walk/report_path.hpp>

#include <system_error>
#include <filesystem>
#include <algorithm>
#include <string>
#include <vector>

namespace {
    namespace fs = std::filesystem;

    //* "dir/" → "dir": у пути с '/' на конце последняя часть пустая,
    //* и lexically_relative считает её отдельным каталогом
    fs::path without_trailing_slash(const fs::path& root)
    {
        if(!root.has_filename() && root.has_relative_path())
            return root.parent_path();

        return root;
    }
}

namespace otsos::walk {
    std::error_code check_root(const fs::path& root)
    {
        std::error_code ec;
        const fs::file_status status = fs::status(root, ec);

        if(status.type() == fs::file_type::not_found)
            return std::make_error_code(std::errc::no_such_file_or_directory);

        if(ec)
            return ec;

        if(!fs::is_directory(status))
            return std::make_error_code(std::errc::not_a_directory);

        //* Каталог есть, но не читается (нет прав): обойти нельзя ничего,
        //* поэтому это тоже кривой вход, а не partial с путём "."
        fs::directory_iterator it(root, ec);

        return ec;
    }

    std::string report_path(const fs::path& file, const fs::path& root)
    {
        return file.lexically_relative(without_trailing_slash(root)).generic_string();
    }

    std::vector<std::string> report_paths(const Files& files, const fs::path& root)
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
