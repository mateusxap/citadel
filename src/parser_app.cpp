#include "parser_app.h"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "config_parser.h"
#include "file_analyzer.h"

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace {

struct CliOptions {
    std::string config_path = "config.json";
    std::vector<std::string> input_patterns;
    bool show_help = false;
};

void print_usage(const char* executable_name) {
    std::cout << "Usage:\n"
              << "  " << executable_name << " --config <config.json> <file_or_glob> [more ...]\n"
              << "  " << executable_name << " <config.json> <file_or_glob> [more ...]\n"
              << "  " << executable_name << " <file_or_glob> [more ...]   (uses ./config.json)\n";
}

CliOptions parse_cli(int argc, char* argv[]) {
    CliOptions options;

    if (argc < 2) {
        return options;
    }

    const std::string first = argv[1];
    if (first == "--help" || first == "-h") {
        options.show_help = true;
        return options;
    }

    if (first == "--config") {
        if (argc < 4) {
            throw std::runtime_error("Expected config path and at least one input file/pattern");
        }

        options.config_path = argv[2];
        for (int i = 3; i < argc; ++i) {
            options.input_patterns.emplace_back(argv[i]);
        }
        return options;
    }

    if (argc >= 3 && fs::path(first).extension() == ".json") {
        options.config_path = first;
        for (int i = 2; i < argc; ++i) {
            options.input_patterns.emplace_back(argv[i]);
        }
        return options;
    }

    for (int i = 1; i < argc; ++i) {
        options.input_patterns.emplace_back(argv[i]);
    }

    return options;
}

} // namespace

namespace citadel {

int run_cli(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif

    try {
        if (argc < 2) {
            print_usage(argv[0]);
            return 1;
        }

        const CliOptions options = parse_cli(argc, argv);
        if (options.show_help) {
            print_usage(argv[0]);
            return 0;
        }

        if (options.input_patterns.empty()) {
            print_usage(argv[0]);
            return 1;
        }

        const Config config = load_config(options.config_path);

        std::vector<std::string> collection_warnings;
        const std::vector<fs::path> files = collect_input_files(options.input_patterns, collection_warnings);

        for (const auto& warning : collection_warnings) {
            std::cerr << "[warning] " << warning << '\n';
        }

        if (files.empty()) {
            std::cerr << "No input files to process\n";
            return 1;
        }

        const std::vector<FileResult> results = analyze_files_parallel(files, config);

        for (const auto& file_result : results) {
            for (const auto& warning : file_result.warnings) {
                std::cerr << "[warning] " << warning << '\n';
            }
        }

        print_aggregated_report(config, results);
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "[error] " << ex.what() << '\n';
        return 1;
    }
}

} // namespace citadel
