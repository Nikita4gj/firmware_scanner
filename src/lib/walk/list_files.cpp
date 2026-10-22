#include <otsos/walk/list_files.hpp>

#include <system_error>
#include <filesystem>
#include <algorithm>
#include <stack>

namespace {
    namespace fs = std::filesystem;

    bool handle_error(const fs::path& path, const std::error_code& ec, otsos::walk::Errors& errors)
    {   
        if(!ec) return false;

        errors.emplace_back(otsos::walk::WalkError(path, ec));
        return true;
    }
}

namespace otsos::walk {
    WalkResult list_files(const fs::path& path_to_root)
    {
        std::error_code ec;
        otsos::walk::Errors errors;

        //* Проверка !ec, чтобы отловить ошибку в exists на
        //* 51 сточке
        if(!fs::exists(path_to_root, ec) && !ec) [[unlikely]]
        {
            ec = std::make_error_code(std::errc::no_such_file_or_directory);
            handle_error(path_to_root, ec, errors);
            return { .files = {}, .errors = std::move(errors)};
        }
        //* Такая странная проверка чтобы выйти и не зетереть ec,
        //* если ошибка была в if выше
        else if(!ec && !fs::is_directory(path_to_root, ec) && !ec) [[unlikely]]
        {
            ec = std::make_error_code(std::errc::not_a_directory);
            handle_error(path_to_root, ec, errors);
            return { .files = {}, .errors = std::move(errors)};
        }

        if(handle_error(path_to_root, ec, errors))
            return { .files = {}, .errors = std::move(errors)};

        std::stack<fs::directory_entry> dirs;

        dirs.emplace(fs::directory_entry(path_to_root, ec));

        if(handle_error(path_to_root, ec, errors))
            return { .files = {}, .errors = std::move(errors)};

        otsos::walk::Files files;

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

        std::ranges::sort(files);
        std::ranges::sort(errors, {}, &otsos::walk::WalkError::path);

        return {.files = std::move(files), .errors = std::move(errors)};
    }
}
