#include <binoriq/layers/l2/load_l2_signatures.hpp>
#include <binoriq/layers/l2/Signature.hpp>
#include <binoriq/layers/Confidence.hpp>
#include <binoriq/layers/Pcre2Code.hpp>
#include <binoriq/utility/file.hpp>

#include <nlohmann/json.hpp>
#include <pcre2.h>

#include <system_error>
#include <string_view>
#include <filesystem>
#include <algorithm>
#include <charconv>
#include <optional>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <format>
#include <string>
#include <array>
#include <tuple>

namespace {
    namespace utility = binoriq::utility;
    namespace layers  = binoriq::layers;
    namespace l2      = binoriq::layers::l2;
    namespace fs      = std::filesystem;

    using nlohmann::json;

    constexpr const char*      SIGNATURES_DIR_ENV = "BINORIQ_SIGNATURES_DIR";
    constexpr std::string_view L2_JSON_FILE       = "l2.json";

    //* Предел размера файла сигнатур: каталог задаёт пользователь, без предела
    //* в память прочитался бы любой файл. Настоящий l2.json — несколько КиБ
    constexpr std::size_t MAX_SIGNATURES_SIZE = std::size_t{16} << 20;

    constexpr std::string_view KEY_FORMAT_VERSION = "format_version";
    constexpr std::string_view KEY_SIGNATURES     = "signatures";
    constexpr std::string_view KEY_ID             = "id";
    constexpr std::string_view KEY_COMPONENT      = "component";
    constexpr std::string_view KEY_CONFIDENCE     = "confidence";
    constexpr std::string_view KEY_ANCHOR         = "anchor";
    constexpr std::string_view KEY_PATTERN        = "pattern";

    //* Поля правила: все строки, других полей нет
    constexpr std::array RULE_KEYS = {KEY_ID, KEY_COMPONENT, KEY_CONFIDENCE, KEY_ANCHOR, KEY_PATTERN};

    constexpr std::int64_t FORMAT_VERSION = 2;

    //* Число полей у корня: при обоих нужных полях и таком числе лишних полей нет
    constexpr std::size_t ROOT_FIELDS = 2;

    //* Записывает текст ошибки и даёт nullopt. nullopt_t приводится к любому
    //* std::optional, поэтому return fail(...) подходит в любой функции загрузки
    [[nodiscard]] std::nullopt_t fail(std::string& error, std::string message)
    {
        error = std::move(message);
        return std::nullopt;
    }

    //* Читает файл и разбирает JSON без исключений.
    //* nullopt и текст с путём в error: ошибка ОС, не обычный файл, больше предела, битый JSON
    [[nodiscard]] std::optional<json> parse_json_file(const fs::path& path, std::string& error)
    {
        std::error_code ec;

        auto file = utility::open_regular_file(path, ec);

        if(ec)
            return fail(error, std::format("{}: {}", path.string(), ec.message()));
        //* nullopt при чистом ec: канал, сокет или устройство
        if(!file.has_value())
            return fail(error, std::format("{}: not a regular file", path.string()));
        //* Предел проверяется до выделения памяти
        if(file->size > MAX_SIGNATURES_SIZE)
            return fail(error, std::format("{}: larger than {} bytes", path.string(), MAX_SIGNATURES_SIZE));

        utility::FileBuffer file_buffer(file->size);

        std::ignore = utility::read_from_file(file->fd, file_buffer, 0, file_buffer.size(), ec);

        if(ec)
            return fail(error, std::format("{}: {}", path.string(), ec.message()));

        //* allow_exceptions = false: битый JSON даёт discarded, а не исключение
        auto document = json::parse(file_buffer, nullptr, false);

        if(document.is_discarded())
            return fail(error, std::format("{}: invalid JSON", path.string()));

        return document;
    }

    //* Корень l2.json формата 2: объект ровно с двумя полями, format_version == 2
    //* и непустой массив signatures. false и текст без пути в error, путь добавляет
    //* вызывающий. У не-объекта find даёт end(), поэтому порядок проверок безопасен
    [[nodiscard]] bool is_valid_root(const json& root, std::string& error)
    {
        const auto version    = root.find(KEY_FORMAT_VERSION);
        const auto signatures = root.find(KEY_SIGNATURES);

        if(!root.is_object() || root.size() != ROOT_FIELDS || version == root.end() || signatures == root.end())
        {
            error = "root must be an object with exactly format_version and signatures";
            return false;
        }

        if(!version->is_number_integer() || version->get<std::int64_t>() != FORMAT_VERSION)
        {
            error = std::format("format_version must be {}", FORMAT_VERSION);
            return false;
        }

        if(!signatures->is_array() || signatures->empty())
        {
            error = "signatures must be a non-empty array";
            return false;
        }

        return true;
    }

    //* Символы имени [a-z0-9+._-]: id и component
    constexpr std::string_view NAME_CHARS = "abcdefghijklmnopqrstuvwxyz"
                                            "0123456789"
                                            "+._-";

    [[nodiscard]] bool is_name(std::string_view name) noexcept
    {
        return !name.empty() && name.find_first_not_of(NAME_CHARS) == std::string_view::npos;
    }

    //* Цифра \xNN по правилу 9.2: только строчные, чтобы у байта была одна запись.
    //* std::from_chars с основанием 16 принял бы и заглавные
    [[nodiscard]] bool is_lower_hex_digit(char c) noexcept
    {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    }

    //* Якорь из записи файла в байты (правило 3 в обратную сторону):
    //* \xNN от 00 до 7f — байт, \\ — обратная косая черта, остальное —
    //* печатаемый ASCII как есть. nullopt: запись не по формату
    [[nodiscard]] std::optional<std::string> decode_anchor(std::string_view text)
    {
        std::string bytes;

        bytes.reserve(text.size());

        for(std::size_t i = 0; i < text.size(); ++i)
        {
            const auto c = static_cast<unsigned char>(text[i]);

            if(c != '\\')
            {
                //* Только печатаемый ASCII: остальные байты записываются через \xNN
                if(c < 0x20 || c > 0x7e)
                    return std::nullopt;

                bytes.push_back(text[i]);
            }
            else if(text.substr(i + 1, 1) == "\\")
            {
                bytes.push_back('\\');
                i += 1;
            }
            else
            {
                //* \xNN: после x ровно две строчные шестнадцатеричные цифры
                const auto hex   = text.substr(i + 1, 3);
                unsigned   value = 0;

                if(hex.size() != 3 || hex.front() != 'x' || !is_lower_hex_digit(hex[1]) || !is_lower_hex_digit(hex[2]))
                    return std::nullopt;

                const auto [end, ec] = std::from_chars(hex.data() + 1, hex.data() + hex.size(), value, 16);

                if(ec != std::errc{} || end != hex.data() + hex.size() || value > 0x7f)
                    return std::nullopt;

                bytes.push_back(static_cast<char>(value));
                i += 3;
            }
        }

        return bytes;
    }

    //* Уверенность из строки файла. nlohmann переводит в enum только из числа,
    //* поэтому сопоставление явное
    [[nodiscard]] std::optional<layers::Confidence> parse_confidence(std::string_view text) noexcept
    {
        if(text == "high")
            return layers::Confidence::high;
        if(text == "medium")
            return layers::Confidence::medium;
        if(text == "low")
            return layers::Confidence::low;

        return std::nullopt;
    }

    //* Правило из элемента index массива signatures. Текст ошибки без пути к файлу,
    //* путь добавляет load_l2_signatures. До проверки id место правила — его номер, после — id
    [[nodiscard]] std::optional<l2::Signature> parse_rule(const json& rule, std::size_t index, std::string& error)
    {
        if(!rule.is_object() || rule.size() != RULE_KEYS.size())
            return fail(error, std::format("signatures[{}]: must be an object with exactly the fields "
                                           "id, component, confidence, anchor, pattern", index));

        //* Первое поле, которого нет или которое не строка; end() — всё на месте
        const auto bad = std::ranges::find_if(RULE_KEYS, [&](std::string_view key)
        {
            const auto it = rule.find(key);
            return it == rule.end() || !it->is_string();
        });

        if(bad != RULE_KEYS.end())
            return fail(error, std::format("signatures[{}]: field \"{}\" is missing or not a string", index, *bad));

        //* Все поля на месте и строки: operator[] на const json безопасен
        const std::string_view id = rule[KEY_ID].get_ref<const std::string&>();

        if(!is_name(id))
            return fail(error, std::format("signatures[{}]: id \"{}\" does not match [a-z0-9+._-]+", index, id));

        const std::string_view component_name = rule[KEY_COMPONENT].get_ref<const std::string&>();

        if(!is_name(component_name))
            return fail(error, std::format("{}: component \"{}\" does not match [a-z0-9+._-]+", id, component_name));

        const std::string_view confidence_text = rule[KEY_CONFIDENCE].get_ref<const std::string&>();
        const auto             confidence      = parse_confidence(confidence_text);

        if(!confidence.has_value())
            return fail(error, std::format("{}: confidence \"{}\" must be high, medium or low", id, confidence_text));

        auto anchor_bytes = decode_anchor(rule[KEY_ANCHOR].get_ref<const std::string&>());

        if(!anchor_bytes.has_value() || anchor_bytes->empty())
            return fail(error, std::format("{}: anchor must be non-empty printable ASCII, other bytes "
                                           "as lowercase hex escapes from 00 to 7f, backslash doubled", id));

        std::string pattern_error;

        auto pattern = layers::create_pcre2_code(rule[KEY_PATTERN].get_ref<const std::string&>(), pattern_error);

        if(pattern == nullptr)
            return fail(error, std::format("{}: pattern: {}", id, pattern_error));

        //* Версия — группа 1, поэтому группа должна быть ровно одна
        std::uint32_t groups = 0;

        std::ignore = pcre2_pattern_info(pattern.get(), PCRE2_INFO_CAPTURECOUNT, &groups);

        if(groups != 1)
            return fail(error, std::format("{}: pattern has {} capture groups, exactly one required", id, groups));

        return l2::Signature{
            .id             = std::string(id),
            .component_name = std::string(component_name),
            .confidence     = *confidence,
            .anchor         = std::move(*anchor_bytes),
            .pattern        = std::move(pattern)
        };
    }
}

namespace binoriq::layers::l2 {
    fs::path signatures_dir()
    {
        //* getenv даёт nullptr, если переменной нет: string_view из nullptr строить нельзя.
        //* Пустая переменная — как незаданная
        const char* dir = std::getenv(SIGNATURES_DIR_ENV);

        if(dir == nullptr || *dir == '\0')
            return BINORIQ_SIGNATURES_DIR_DEFAULT;

        return dir;
    }

    std::optional<Signatures> load_l2_signatures(const fs::path& signature_dir, std::string& error)
    {
        error.clear();

        if(signature_dir.empty())
            return fail(error, "signatures directory path is empty");

        const fs::path l2_signatures = signature_dir / L2_JSON_FILE;

        //* Отдельная проверка существования не нужна: open вернёт ENOENT, а между
        //* проверкой и открытием файл могли бы удалить или подменить
        const auto document = parse_json_file(l2_signatures, error);

        if(!document.has_value())
            return std::nullopt;

        if(!is_valid_root(*document, error))
            return fail(error, std::format("{}: {}", l2_signatures.string(), error));

        //* Поле есть и это непустой массив: проверено в is_valid_root
        const json& rules = (*document)[KEY_SIGNATURES];

        Signatures signatures;

        signatures.reserve(rules.size());

        for(const auto& rule : rules)
        {
            auto signature = parse_rule(rule, signatures.size(), error);

            if(!signature.has_value())
                return fail(error, std::format("{}: {}", l2_signatures.string(), error));

            signatures.emplace_back(std::move(*signature));
        }

        //* После сортировки повторы id — соседи
        std::ranges::sort(signatures, {}, &Signature::id);

        if(const auto repeat = std::ranges::adjacent_find(signatures, {}, &Signature::id); repeat != signatures.end())
            return fail(error, std::format("{}: id \"{}\" is repeated", l2_signatures.string(), repeat->id));

        return signatures;
    }
}
