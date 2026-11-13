#include <binoriq/walk/list_files.hpp>

#include <system_error>
#include <filesystem>
#include <stack>

namespace {
    namespace fs = std::filesystem;

    bool handle_error(const fs::path& path, const std::error_code& ec, binoriq::walk::Errors& errors)
    {
        if(!ec) return false;

        errors.emplace_back(binoriq::walk::WalkError(path, ec));
        return true;
    }

    //* Обход не начался: в результате только ошибка корня
    binoriq::walk::WalkResult root_failure(const fs::path& root, const std::error_code& ec)
    {
        return { .files = {}, .errors = { binoriq::walk::WalkError{ .path = root, .ec = ec } } };
    }
}

namespace binoriq::walk {
    WalkResult list_files(const fs::path& path_to_root)
    {
        std::error_code ec;

        //* Каждый шаг проверяется отдельно: сначала ошибка самого вызова, потом
        //* ответ «нет». exists и is_directory возвращают false и при собственной
        //* ошибке (например, EACCES на родителе), поэтому ec смотрится раньше ответа
        const bool root_exists = fs::exists(path_to_root, ec);

        if(ec)
            return root_failure(path_to_root, ec);

        if(!root_exists)
            return root_failure(path_to_root, std::make_error_code(std::errc::no_such_file_or_directory));

        const bool root_is_dir = fs::is_directory(path_to_root, ec);

        if(ec)
            return root_failure(path_to_root, ec);

        if(!root_is_dir)
            return root_failure(path_to_root, std::make_error_code(std::errc::not_a_directory));

        std::stack<fs::directory_entry> dirs;

        dirs.emplace(fs::directory_entry(path_to_root, ec));

        if(ec)
            return root_failure(path_to_root, ec);

        binoriq::walk::Errors errors;
        binoriq::walk::Files  files;

        while(!dirs.empty())
        {
            fs::path current_dir = dirs.top().path();

            fs::directory_iterator it(dirs.top(), ec), end;
            dirs.pop();

            if(handle_error(current_dir, ec, errors))
                continue;

            for(; it != end; it.increment(ec))
            {
                if(it->is_symlink(ec))
                    continue;
                else if(handle_error(it->path(), ec, errors))
                    continue;

                if(it->is_directory(ec))
                {
                    dirs.emplace(*it);
                    continue;
                }
                else if(handle_error(it->path(), ec, errors))
                    continue;

                if(it->is_regular_file(ec))
                {
                    files.emplace_back(it->path());
                    continue;
                }

                handle_error(it->path(), ec, errors);
            }

            handle_error(current_dir, ec, errors);
        }

        return {.files = std::move(files), .errors = std::move(errors)};
    }
}
