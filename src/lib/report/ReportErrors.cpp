#include <binoriq/report/ReportErrors.hpp>
#include <binoriq/utility/FileErrors.hpp>
#include <binoriq/elf/ElfErrors.hpp>

#include <system_error>
#include <string_view>
#include <stdexcept>
#include <string>

namespace {
    using binoriq::report::ReportErrors;

    //* Правило 4.6: EACCES и EPERM — это один класс «нет прав»
    bool is_permission_denied(const std::error_code& ec) noexcept
    {
        return ec == std::errc::permission_denied || ec == std::errc::operation_not_permitted;
    }

    //* ElfErrors уже различает разбор и размер: переводится один к одному
    bool is_parse_failed(const std::error_code& ec) noexcept
    {
        return ec == binoriq::elf::ElfErrors::file_parse_failed;
    }

    //* Превышение предела: у ELF свой предел разбора, у файла, который читается целиком
    //* (база пакетов), — предел вызывающего в FileErrors
    bool is_too_large(const std::error_code& ec) noexcept
    {
        return ec == binoriq::elf::ElfErrors::file_too_large || ec == binoriq::utility::FileErrors::file_too_large;
    }

    class ReportCategory final : public std::error_category
    {
        public:
            const char* name() const noexcept override
            {
                return "binoriq.report";
            }

            //* Правило 6: message определяется только code, тексты фиксированные:
            //* текстов от ОС и парсеров в выводе нет, подробности идут в stderr
            std::string message(int err_val) const override
            {
                switch(static_cast<ReportErrors>(err_val))
                {
                    case ReportErrors::read_failed:        return "cannot read file";
                    case ReportErrors::permission_denied:  return "permission denied";
                    case ReportErrors::parse_failed:       return "cannot parse file";
                    case ReportErrors::unsupported_format: return "unsupported file format";
                    case ReportErrors::too_large:          return "file is too large";
                    case ReportErrors::timeout:            return "processing timed out";
                }
                return "unknown error";
            }

            //* Заменяет дефолтную проверку «та же категория и то же значение»: сюда
            //* приходит ec из чужой категории (ОС, ElfFile), и решает, к какому
            //* классу он относится. Классификация одна — to_report_error
            //*
            //* Пустой ec отсекается до вызова: to_report_error на нём бросает, а
            //* noexcept здесь задан сигнатурой std::error_category, и исключение
            //* ушло бы в std::terminate. Сравнить пустой ec с условием законно: «нет»
            bool equivalent(const std::error_code& ec, int code) const noexcept override
            {
                if(!ec) return false;

                return static_cast<int>(binoriq::report::to_report_error(ec)) == code;
            }
    };
}

namespace binoriq::report {
    const std::error_category& report_category() noexcept
    {
        static const ReportCategory instance;
        return instance;
    }

    std::error_code make_error_code(ReportErrors err) noexcept
    {
        return { static_cast<int>(err), report_category() };
    }

    std::error_condition make_error_condition(ReportErrors err) noexcept
    {
        return { static_cast<int>(err), report_category() };
    }

    //* Порядок проверок — правило 4.6: особые классы раньше, read_failed последним.
    //* Сравнивать с std::errc, ElfErrors и FileErrors можно через operator==: у их категорий
    //* equivalent смотрит на код, а не на наш enum
    ReportErrors to_report_error(const std::error_code& ec)
    {
        if(!ec)
            throw std::logic_error("binoriq::report::to_report_error: ec is empty");

        //* Код своей категории уже разложен, повторно классифицировать нечего
        if(ec.category() == report_category())
            return static_cast<ReportErrors>(ec.value());

        if(is_permission_denied(ec))
            return ReportErrors::permission_denied;

        if(is_parse_failed(ec))
            return ReportErrors::parse_failed;

        if(is_too_large(ec))
            return ReportErrors::too_large;

        //* Всё, что не попало в особые классы выше
        return ReportErrors::read_failed;
    }

    std::string_view code_text(ReportErrors code) noexcept
    {
        switch(code)
        {
            case ReportErrors::read_failed:        return "read_failed";
            case ReportErrors::permission_denied:  return "permission_denied";
            case ReportErrors::parse_failed:       return "parse_failed";
            case ReportErrors::unsupported_format: return "unsupported_format";
            case ReportErrors::too_large:          return "too_large";
            case ReportErrors::timeout:            return "timeout";
        }
        return "unknown";
    }
}
