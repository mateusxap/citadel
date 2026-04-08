#pragma once

#include <string>
#include <unordered_map>
#include <vector>

namespace citadel {

enum class RuleType {
    Bool,
    Int,
    Float,
    Speed
};

struct SensorDef {
    std::string name;
    std::string marker_regex;
};

struct RuleDef {
    std::string name;
    RuleType type = RuleType::Float;
    std::string value_regex;
    std::string true_text = "true";
    std::string false_text = "false";
};

struct ExtractorDef {
    std::string sensor_name;
    std::vector<std::string> rule_names;
};

struct Config {
    std::vector<SensorDef> sensors;
    std::vector<RuleDef> rules;
    std::vector<ExtractorDef> extractors;
    std::unordered_map<std::string, std::size_t> sensor_index;
    std::unordered_map<std::string, std::size_t> rule_index;
};

struct ExtractedRecord {
    std::string sensor_name;
    std::string rule_name;
    double comparable_value = 0.0;
    std::string printable_value;
    std::string file_name;
};

struct FileResult {
    std::vector<ExtractedRecord> values;
    std::vector<std::string> warnings;
};

} // namespace citadel
