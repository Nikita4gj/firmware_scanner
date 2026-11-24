#include <binoriq/scan/FirmwareScanner.hpp>
#include <binoriq/report/Document.hpp>
#include <binoriq/report/escape.hpp>
#include <binoriq/report/build.hpp>
#include <binoriq/report/dump.hpp>
#include <binoriq/cli/run.hpp>

#include <sys/types.h>
#include <unistd.h>

#include <system_error>
#include <string_view>
#include <filesystem>
#include <exception>
#include <ostream>
#include <span>

namespace {
    namespace fs = std::filesystem;
}

namespace binoriq::cli {
    int run(const std::span<const std::string_view> args, std::ostream& out, std::ostream& err)
    {
        return binoriq::cli::detail::run(args, out, err, ::geteuid());
    }

    int detail::run(const std::span<const std::string_view> args, std::ostream& out, std::ostream& err,
                    const uid_t euid)
    {
        if(args.size() != 1)
        {
            err << "usage: binoriq_cli <rootfs-dir>\n";
            return 2;
        }

        //* Пустой путь — тоже кривой вход. Дальше корень экранируется для stderr,
        //* а escape на пустой строке бросает, в том числе из catch, и процесс ушёл
        //* бы в std::terminate вместо кода 2
        if(args.front().empty())
        {
            err << "binoriq(ERROR): rootfs-dir is empty\n";
            return 2;
        }

        //* Правило 4.7: от root закрытые каталоги читаются и errors нет, поэтому вывод
        //* другой, ядру от root работать нельзя
        if(euid == 0)
        {
            err << "binoriq: refuses to run as root: root reads locked directories (rules.md, rule 4.7)\n";
            return 2;
        }

        const fs::path root = args.front();

        try
        {
            std::error_code ec;
            scan::FirmwareScanner scanner;

            const auto scanned = scanner.scan(root, ec);

            if(!scanned.has_value())
            {
                err << "binoriq(ERROR): " << report::escape(root.native()) << ": " << ec.message() << '\n';
                return 2;
            }

            for(const auto& scan_error : scanned->errors)
                err << "binoriq(ERROR): " << report::escape(scan_error.path.native()) << ": " << scan_error.ec.message() << '\n';

            const auto document = report::build_document(*scanned, root);

            out << report::dump(document);

            return document.status == report::Status::ok ? 0 : 1;
        }
        catch(const std::exception& e)
        {
            err << "binoriq(FATAL ERROR): " << report::escape(root.native()) << ": " << e.what() << '\n';
            return 3;
        }
    }
}
