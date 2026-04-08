#include "config_parser.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <regex>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace {

using json = nlohmann::json;

std::string to_lower_ascii(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return text;
}

citadel::RuleType parse_rule_type(const std::string& text) {
    const std::string lower = to_lower_ascii(text);

    if (lower == "bool") {
        return citadel::RuleType::Bool;
    }
    if (lower == "int") {
        return citadel::RuleType::Int;
    }
    if (lower == "float" || lower == "value") {
        return citadel::RuleType::Float;
    }
    if (lower == "speed") {
        return citadel::RuleType::Speed;
    }

    throw std::runtime_error("Unsupported rule type: " + text);
}

void validate_regex(const std::string& pattern, const std::string& context) {
    try {
        (void)std::regex(pattern, std::regex::ECMAScript);
    } catch (const std::regex_error& ex) {
        throw std::runtime_error("Invalid regex for " + context + ": " + ex.what());
    }
}

const json& require_array_field(const json& object, const std::string& key, const std::string& context) {
    if (!object.contains(key)) {
        throw std::runtime_error("Missing required field: " + context + "." + key);
    }
    const json& value = object.at(key);
    if (!value.is_array()) {
        throw std::runtime_error("Field must be an array: " + context + "." + key);
    }
    return value;
}

std::string require_string_field(const json& object, const std::string& key, const std::string& context) {
    if (!object.contains(key)) {
        throw std::runtime_error("Missing required field: " + context + "." + key);
    }
    const json& value = object.at(key);
    if (!value.is_string()) {
        throw std::runtime_error("Field must be a string: " + context + "." + key);
    }
    return value.get<std::string>();
}

std::vector<std::string> require_string_array_field(const json& object,
                                                    const std::string& key,
                                                    const std::string& context) {
    const json& value = require_array_field(object, key, context);

    std::vector<std::string> items;
    items.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (!value[i].is_string()) {
            throw std::runtime_error("Array item must be a string: " + context + "." + key + "[" +
                                     std::to_string(i) + "]");
        }
        items.push_back(value[i].get<std::string>());
    }
    return items;
}

std::string optional_string_field(const json& object,
                                  const std::string& key,
                                  const std::string& context,
                                  const std::string& default_value) {
    if (!object.contains(key)) {
        return default_value;
    }

    const json& value = object.at(key);
    if (!value.is_string()) {
        throw std::runtime_error("Field must be a string: " + context + "." + key);
    }

    return value.get<std::string>();
}

} // namespace

namespace citadel {

Config load_config(const std::filesystem::path& config_path) {
    std::ifstream input(config_path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("Cannot open file: " + config_path.string());
    }

    json root;
    try {
        input >> root;
    } catch (const json::parse_error& ex) {
        throw std::runtime_error("Invalid JSON in config: " + std::string(ex.what()));
    }

    if (!root.is_object()) {
        throw std::runtime_error("Config root must be a JSON object");
    }

    Config config;

    const json& sensors = require_array_field(root, "sensors", "root");
    for (std::size_t i = 0; i < sensors.size(); ++i) {
        const json& object = sensors[i];
        if (!object.is_object()) {
            throw std::runtime_error("Array item must be an object: sensors[" + std::to_string(i) + "]");
        }

        const std::string context = "sensors[" + std::to_string(i) + "]";
        SensorDef sensor;
        sensor.name = require_string_field(object, "name", context);
        sensor.marker_regex = require_string_field(object, "rule", context);

        if (config.sensor_index.contains(sensor.name)) {
            throw std::runtime_error("Duplicate sensor name in config: " + sensor.name);
        }

        validate_regex(sensor.marker_regex, "sensor '" + sensor.name + "'");

        config.sensor_index[sensor.name] = config.sensors.size();
        config.sensors.push_back(std::move(sensor));
    }

    const json& rules = require_array_field(root, "rules", "root");
    for (std::size_t i = 0; i < rules.size(); ++i) {
        const json& object = rules[i];
        if (!object.is_object()) {
            throw std::runtime_error("Array item must be an object: rules[" + std::to_string(i) + "]");
        }

        const std::string context = "rules[" + std::to_string(i) + "]";
        RuleDef rule;
        rule.name = require_string_field(object, "name", context);
        rule.type = parse_rule_type(require_string_field(object, "type", context));
        rule.value_regex = require_string_field(object, "rule", context);
        rule.true_text = optional_string_field(object, "true", context, rule.true_text);
        rule.false_text = optional_string_field(object, "false", context, rule.false_text);

        if (config.rule_index.contains(rule.name)) {
            throw std::runtime_error("Duplicate rule name in config: " + rule.name);
        }

        validate_regex(rule.value_regex, "rule '" + rule.name + "'");

        config.rule_index[rule.name] = config.rules.size();
        config.rules.push_back(std::move(rule));
    }

    const json& extractors = require_array_field(root, "extractors", "root");
    for (std::size_t i = 0; i < extractors.size(); ++i) {
        const json& object = extractors[i];
        if (!object.is_object()) {
            throw std::runtime_error("Array item must be an object: extractors[" + std::to_string(i) + "]");
        }

        const std::string context = "extractors[" + std::to_string(i) + "]";
        ExtractorDef extractor;
        extractor.sensor_name = require_string_field(object, "sensor", context);
        extractor.rule_names = require_string_array_field(object, "rules", context);

        if (!config.sensor_index.contains(extractor.sensor_name)) {
            throw std::runtime_error("Extractor references unknown sensor: " + extractor.sensor_name);
        }

        for (const auto& rule_name : extractor.rule_names) {
            if (!config.rule_index.contains(rule_name)) {
                throw std::runtime_error("Extractor references unknown rule: " + rule_name);
            }
        }

        config.extractors.push_back(std::move(extractor));
    }

    if (config.extractors.empty()) {
        throw std::runtime_error("Config has no extractors");
    }

    return config;
}

} // namespace citadel
