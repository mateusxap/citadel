#include "file_analyzer.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {

std::string trim(std::string_view text) {
    std::size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    std::size_t end = text.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

std::string to_lower_ascii(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return text;
}

std::optional<double> parse_decimal(std::string text) {
    text = trim(text);
    if (text.empty()) {
        return std::nullopt;
    }

    std::replace(text.begin(), text.end(), ',', '.');

    errno = 0;
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || *end != '\0' || errno == ERANGE) {
        return std::nullopt;
    }

    return value;
}

std::string read_text_file(const std::filesystem::path& file_path) {
    std::ifstream input(file_path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("Cannot open file: " + file_path.string());
    }

    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

bool has_wildcard(const std::string& text) {
    return text.find('*') != std::string::npos || text.find('?') != std::string::npos;
}

std::string glob_to_regex(const std::string& pattern) {
    std::string out = "^";
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        const char ch = pattern[i];
        if (ch == '*') {
            if (i + 1 < pattern.size() && pattern[i + 1] == '*') {
                out += ".*";
                ++i;
            } else {
                out += "[^/]*";
            }
            continue;
        }

        if (ch == '?') {
            out += "[^/]";
            continue;
        }

        if (ch == '/' || ch == '\\') {
            out += '/';
            continue;
        }

        if (std::string(R"(.^$|()[]{}+\)").find(ch) != std::string::npos) {
            out += '\\';
        }

        out += ch;
    }

    out += '$';
    return out;
}

std::vector<std::filesystem::path> expand_input_pattern(std::string pattern) {
    std::replace(pattern.begin(), pattern.end(), '\\', '/');

    std::filesystem::path direct(pattern);
    if (std::filesystem::exists(direct) && std::filesystem::is_regular_file(direct)) {
        return {direct};
    }

    if (!has_wildcard(pattern)) {
        return {};
    }

    const std::size_t wildcard_pos = pattern.find_first_of("*?");
    const std::size_t slash_pos = pattern.rfind('/', wildcard_pos);
    const std::string root_part = slash_pos == std::string::npos ? "." : pattern.substr(0, slash_pos);
    const std::string rel_pattern = slash_pos == std::string::npos ? pattern : pattern.substr(slash_pos + 1);

    const std::filesystem::path root = root_part.empty() ? std::filesystem::path(".") : std::filesystem::path(root_part);
    if (!std::filesystem::exists(root) || !std::filesystem::is_directory(root)) {
        return {};
    }

    const std::regex filter(glob_to_regex(rel_pattern), std::regex::ECMAScript | std::regex::icase);

    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) {
        if (!entry.is_regular_file()) {
            continue;
        }

        const std::string relative = entry.path().lexically_relative(root).generic_string();
        if (std::regex_match(relative, filter)) {
            files.push_back(entry.path());
        }
    }

    return files;
}

struct SensorSection {
    std::size_t begin = 0;
    std::size_t end = 0;
};

std::string warning_message(const std::filesystem::path& file,
                            const std::string& sensor,
                            const std::string& rule,
                            const std::string& message) {
    return "file '" + file.filename().string() + "', sensor '" + sensor + "', rule '" + rule + "': " + message;
}

std::optional<bool> parse_bool_value(const std::string& token, const citadel::RuleDef& rule) {
    const std::string lower = to_lower_ascii(trim(token));
    if (lower == to_lower_ascii(rule.true_text) || lower == "true" || lower == "1" || lower == "on") {
        return true;
    }
    if (lower == to_lower_ascii(rule.false_text) || lower == "false" || lower == "0" || lower == "off") {
        return false;
    }
    return std::nullopt;
}

std::optional<double> speed_multiplier(std::string unit_text) {
    unit_text = to_lower_ascii(trim(unit_text));
    if (unit_text.ends_with("/s")) {
        unit_text = unit_text.substr(0, unit_text.size() - 2);
    }

    if (unit_text == "bit") {
        return 1.0;
    }
    if (unit_text == "kbit") {
        return 1.0e3;
    }
    if (unit_text == "mbit") {
        return 1.0e6;
    }
    if (unit_text == "gbit") {
        return 1.0e9;
    }
    if (unit_text == "tbit") {
        return 1.0e12;
    }

    return std::nullopt;
}

std::unordered_map<std::string, SensorSection> find_sections(const std::string& content,
                                                             const citadel::Config& config,
                                                             const std::filesystem::path& file,
                                                             const std::vector<std::regex>& sensor_regex,
                                                             std::vector<std::string>& warnings) {
    struct Located {
        std::size_t offset;
        std::size_t index;
    };

    std::vector<Located> located;
    located.reserve(config.sensors.size());

    for (std::size_t i = 0; i < config.sensors.size(); ++i) {
        std::smatch match;
        if (!std::regex_search(content, match, sensor_regex[i])) {
            warnings.push_back("file '" + file.filename().string() + "': sensor section not found for '" +
                               config.sensors[i].name + "'");
            continue;
        }

        located.push_back(Located{static_cast<std::size_t>(match.position(0)), i});
    }

    std::sort(located.begin(), located.end(), [](const Located& left, const Located& right) {
        return left.offset < right.offset;
    });

    std::unordered_map<std::string, SensorSection> sections;
    for (std::size_t i = 0; i < located.size(); ++i) {
        const std::size_t begin = located[i].offset;
        const std::size_t end = (i + 1 < located.size()) ? located[i + 1].offset : content.size();
        sections[config.sensors[located[i].index].name] = SensorSection{begin, end};
    }

    return sections;
}

std::optional<citadel::ExtractedRecord> parse_record(const std::filesystem::path& file,
                                                     const std::string& sensor_name,
                                                     const citadel::RuleDef& rule,
                                                     const std::smatch& match,
                                                     std::vector<std::string>& warnings) {
    citadel::ExtractedRecord record;
    record.sensor_name = sensor_name;
    record.rule_name = rule.name;
    record.file_name = file.filename().string();

    if (rule.type == citadel::RuleType::Bool) {
        if (match.size() < 2) {
            warnings.push_back(warning_message(file, sensor_name, rule.name, "bool rule requires one capture group"));
            return std::nullopt;
        }

        const auto parsed = parse_bool_value(match[1].str(), rule);
        if (!parsed.has_value()) {
            warnings.push_back(warning_message(file, sensor_name, rule.name,
                                               "cannot parse bool token: '" + trim(match[1].str()) + "'"));
            return std::nullopt;
        }

        record.comparable_value = *parsed ? 1.0 : 0.0;
        record.printable_value = *parsed ? rule.true_text : rule.false_text;
        return record;
    }

    if (rule.type == citadel::RuleType::Int || rule.type == citadel::RuleType::Float) {
        if (match.size() < 2) {
            warnings.push_back(warning_message(file, sensor_name, rule.name,
                                               "numeric rule requires one capture group"));
            return std::nullopt;
        }

        const std::string token = trim(match[1].str());
        const auto number = parse_decimal(token);
        if (!number.has_value()) {
            warnings.push_back(warning_message(file, sensor_name, rule.name, "cannot parse number: '" + token + "'"));
            return std::nullopt;
        }

        if (rule.type == citadel::RuleType::Int && std::fabs(*number - std::round(*number)) > 1e-9) {
            warnings.push_back(warning_message(file, sensor_name, rule.name,
                                               "integer rule matched non-integer value: '" + token + "'"));
            return std::nullopt;
        }

        record.comparable_value = *number;
        record.printable_value = token;
        return record;
    }

    std::string value_token;
    std::string unit_token;

    if (match.size() >= 3) {
        value_token = trim(match[1].str());
        unit_token = trim(match[2].str());
    } else if (match.size() >= 2) {
        const std::string payload = trim(match[1].str());
        const std::regex payload_regex(R"(^([+-]?\d+(?:[\.,]\d+)?)\s*([A-Za-z]+(?:bit)?)(?:\s*/\s*s)?$)",
                                       std::regex::ECMAScript | std::regex::icase);
        std::smatch payload_match;
        if (!std::regex_match(payload, payload_match, payload_regex)) {
            warnings.push_back(warning_message(file, sensor_name, rule.name,
                                               "cannot parse speed payload: '" + payload + "'"));
            return std::nullopt;
        }
        value_token = trim(payload_match[1].str());
        unit_token = trim(payload_match[2].str());
    } else {
        warnings.push_back(warning_message(file, sensor_name, rule.name, "speed rule requires capture groups"));
        return std::nullopt;
    }

    const auto value = parse_decimal(value_token);
    if (!value.has_value()) {
        warnings.push_back(warning_message(file, sensor_name, rule.name,
                                           "cannot parse speed value: '" + value_token + "'"));
        return std::nullopt;
    }

    const auto multiplier = speed_multiplier(unit_token);
    if (!multiplier.has_value()) {
        warnings.push_back(warning_message(file, sensor_name, rule.name,
                                           "unsupported speed unit: '" + unit_token + "'"));
        return std::nullopt;
    }

    std::string printable_unit = trim(unit_token);
    if (to_lower_ascii(printable_unit).ends_with("/s")) {
        printable_unit = printable_unit.substr(0, printable_unit.size() - 2);
    }

    record.comparable_value = (*value) * (*multiplier);
    record.printable_value = value_token + " " + printable_unit + "/s";
    return record;
}

citadel::FileResult analyze_single(const std::filesystem::path& file,
                                   const citadel::Config& config,
                                   const std::vector<std::regex>& sensor_regex,
                                   const std::vector<std::regex>& rule_regex) {
    citadel::FileResult result;

    try {
        const std::string content = read_text_file(file);
        const auto sections = find_sections(content, config, file, sensor_regex, result.warnings);

        for (const auto& extractor : config.extractors) {
            const auto section_it = sections.find(extractor.sensor_name);
            if (section_it == sections.end()) {
                continue;
            }

            const SensorSection section = section_it->second;
            const std::string section_text = content.substr(section.begin, section.end - section.begin);

            for (const auto& rule_name : extractor.rule_names) {
                const std::size_t rule_index = config.rule_index.at(rule_name);
                const citadel::RuleDef& rule = config.rules[rule_index];

                std::smatch match;
                if (!std::regex_search(section_text, match, rule_regex[rule_index])) {
                    result.warnings.push_back(warning_message(file, extractor.sensor_name, rule_name, "regex not matched"));
                    continue;
                }

                auto record = parse_record(file, extractor.sensor_name, rule, match, result.warnings);
                if (record.has_value()) {
                    result.values.push_back(std::move(*record));
                }
            }
        }
    } catch (const std::exception& ex) {
        result.warnings.push_back("file '" + file.filename().string() + "': " + ex.what());
    }

    return result;
}

std::string stat_key(const std::string& sensor, const std::string& rule) {
    return sensor + "\x1F" + rule;
}

struct MinMax {
    bool has_value = false;
    citadel::ExtractedRecord min_value;
    citadel::ExtractedRecord max_value;
};

void update_stats(std::unordered_map<std::string, MinMax>& stats, const citadel::ExtractedRecord& value) {
    MinMax& stat = stats[stat_key(value.sensor_name, value.rule_name)];
    if (!stat.has_value) {
        stat.has_value = true;
        stat.min_value = value;
        stat.max_value = value;
        return;
    }

    if (value.comparable_value < stat.min_value.comparable_value) {
        stat.min_value = value;
    }
    if (value.comparable_value > stat.max_value.comparable_value) {
        stat.max_value = value;
    }
}

} // namespace

namespace citadel {

std::vector<std::filesystem::path> collect_input_files(const std::vector<std::string>& inputs,
                                                       std::vector<std::string>& warnings) {
    std::set<std::string> unique;
    std::vector<std::filesystem::path> files;

    for (const auto& input : inputs) {
        const auto expanded = expand_input_pattern(input);
        if (expanded.empty()) {
            warnings.push_back("Input path or pattern produced no files: " + input);
            continue;
        }

        for (const auto& file : expanded) {
            const std::filesystem::path normalized = std::filesystem::absolute(file).lexically_normal();
            const std::string key = normalized.generic_string();
            if (unique.insert(key).second) {
                files.push_back(normalized);
            }
        }
    }

    std::sort(files.begin(), files.end(), [](const std::filesystem::path& left, const std::filesystem::path& right) {
        return left.generic_string() < right.generic_string();
    });

    return files;
}

std::vector<FileResult> analyze_files_parallel(const std::vector<std::filesystem::path>& files,
                                               const Config& config) {
    std::vector<std::regex> sensor_regex;
    sensor_regex.reserve(config.sensors.size());
    for (const auto& sensor : config.sensors) {
        sensor_regex.emplace_back(sensor.marker_regex, std::regex::ECMAScript);
    }

    std::vector<std::regex> rule_regex;
    rule_regex.reserve(config.rules.size());
    for (const auto& rule : config.rules) {
        rule_regex.emplace_back(rule.value_regex, std::regex::ECMAScript);
    }

    const std::size_t hw = std::thread::hardware_concurrency() == 0 ? 4U : std::thread::hardware_concurrency();
    const std::size_t workers = std::max<std::size_t>(1, std::min(hw, files.size()));

    std::atomic<std::size_t> cursor{0};
    std::vector<FileResult> results(files.size());
    std::vector<std::thread> threads;
    threads.reserve(workers);

    for (std::size_t i = 0; i < workers; ++i) {
        threads.emplace_back([&]() {
            while (true) {
                const std::size_t index = cursor.fetch_add(1);
                if (index >= files.size()) {
                    return;
                }
                results[index] = analyze_single(files[index], config, sensor_regex, rule_regex);
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    return results;
}

void print_aggregated_report(const Config& config, const std::vector<FileResult>& results) {
    std::unordered_map<std::string, MinMax> stats;
    for (const auto& file_result : results) {
        for (const auto& value : file_result.values) {
            update_stats(stats, value);
        }
    }

    std::vector<std::string> sensor_order;
    std::unordered_map<std::string, std::vector<std::string>> rules_by_sensor;
    std::unordered_map<std::string, std::set<std::string>> seen_rules;

    for (const auto& extractor : config.extractors) {
        if (!rules_by_sensor.contains(extractor.sensor_name)) {
            sensor_order.push_back(extractor.sensor_name);
            rules_by_sensor[extractor.sensor_name] = {};
        }

        for (const auto& rule_name : extractor.rule_names) {
            if (seen_rules[extractor.sensor_name].insert(rule_name).second) {
                rules_by_sensor[extractor.sensor_name].push_back(rule_name);
            }
        }
    }

    for (std::size_t i = 0; i < sensor_order.size(); ++i) {
        const std::string& sensor_name = sensor_order[i];
        std::cout << sensor_name << ":\n";

        for (const auto& rule_name : rules_by_sensor[sensor_name]) {
            const auto it = stats.find(stat_key(sensor_name, rule_name));
            if (it == stats.end() || !it->second.has_value) {
                std::cout << "    " << rule_name << ": no valid values found\n";
                continue;
            }

            const auto& stat = it->second;
            std::cout << "    " << rule_name << ": max=" << stat.max_value.printable_value << "("
                      << stat.max_value.file_name << "), min=" << stat.min_value.printable_value << "("
                      << stat.min_value.file_name << ")\n";
        }

        if (i + 1 < sensor_order.size()) {
            std::cout << '\n';
        }
    }
}

} // namespace citadel
