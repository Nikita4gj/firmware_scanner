#include <binoriq/cli/run.hpp>
#include <binoriq/report/build.hpp>
#include <binoriq/report/errors.hpp>
#include <binoriq/report/dump.hpp>

#include <unistd.h>

#include <iostream>
#include <system_error>
#include <span>
#include <string_view>
#include <utility>

int binoriq::cli::run(const std::span<const std::string_view> args, std::ostream& out, std::ostream& err)
{
    if(args.size() != 1)
    {
        err << "usage: binoriq <rootfs-dir>\n";
        return 2;
    }

    //* Правило 4.7: от root закрытые каталоги читаются и errors нет — вывод
    //* другой, ядру от root работать нельзя
    if(::geteuid() == 0)
    {
        err << "binoriq: refuses to run as root: root reads locked directories (rules.md, rule 7)\n";
        return 2;
    }

    std::error_code ec;

    const auto document = binoriq::report::build_document(args.front(), args.front(), ec);

    if(!document)
    {
        err << "binoriq: " << args.front() << ": " << ec.message() << '\n';
        return 2;
    }

    out << binoriq::report::dump(*document);

    return document->status == binoriq::report::Status::ok ? 0 : 1;
}
