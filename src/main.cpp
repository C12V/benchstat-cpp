#include "bench/report.hpp"
#include "bench/runner.hpp"
#include "bench/stats.hpp"

#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

void print_usage() {
    std::cerr << "usage:\n"
              << "  benchstat-cpp run [options] -- <command> [args...]\n"
              << "  benchstat-cpp compare [options] <baseline.json> <candidate.json>\n\n"
              << "options:\n"
              << "  -n, --runs N       measured iterations (default: 20)\n"
              << "  -w, --warmup N     warmup iterations (default: 3)\n"
              << "  --name LABEL       series label\n"
              << "  -f, --format FMT   ascii | markdown | json | csv (default: ascii)\n"
              << "  -o, --output FILE  write report to file\n"
              << "  --seed N           deterministic bootstrap seed\n"
              << "  --allow-nonzero    record failing exit codes instead of aborting\n"
              << "  --verbose          do not silence child stdout/stderr\n"
              << "  -h, --help         show this help\n";
}

std::uint64_t parse_u64(std::string_view arg, std::string_view flag) {
    std::string s(arg);
    std::size_t pos = 0;
    unsigned long long val = std::stoull(s, &pos);
    if (pos != s.size()) {
        throw std::invalid_argument("invalid integer for " + std::string(flag));
    }
    return static_cast<std::uint64_t>(val);
}

void emit_output(const std::string& text, const std::string& output_path) {
    if (output_path.empty()) {
        std::cout << text;
        return;
    }
    std::ofstream out(output_path, std::ios::trunc);
    if (!out) {
        throw std::runtime_error("failed to write output file: " + output_path);
    }
    out << text;
}

bool valid_format(std::string_view fmt) {
    return fmt == "ascii" || fmt == "markdown" || fmt == "json" || fmt == "csv";
}

int cmd_run(int argc, char* argv[]) {
    bench::RunOptions opts;
    std::string name;
    std::string format = "ascii";
    std::string output_path;
    std::uint64_t seed = 0x5eeda11ceULL;
    std::vector<std::string> command;

    bool in_cmd = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (in_cmd) {
            command.emplace_back(arg);
            continue;
        }
        if (arg == "--") {
            in_cmd = true;
        } else if ((arg == "-n" || arg == "--runs") && i + 1 < argc) {
            opts.runs = static_cast<std::size_t>(parse_u64(argv[++i], arg));
        } else if ((arg == "-w" || arg == "--warmup") && i + 1 < argc) {
            opts.warmup = static_cast<std::size_t>(parse_u64(argv[++i], arg));
        } else if (arg == "--name" && i + 1 < argc) {
            name = argv[++i];
        } else if ((arg == "-f" || arg == "--format") && i + 1 < argc) {
            format = argv[++i];
        } else if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            output_path = argv[++i];
        } else if (arg == "--seed" && i + 1 < argc) {
            seed = parse_u64(argv[++i], arg);
        } else if (arg == "--allow-nonzero") {
            opts.allow_nonzero = true;
        } else if (arg == "--verbose") {
            opts.quiet = false;
        } else {
            std::cerr << "unknown or incomplete option: " << arg << '\n';
            return 2;
        }
    }

    if (command.empty() || !valid_format(format)) {
        print_usage();
        return 2;
    }

    auto series = bench::run_benchmark(name, command, opts);
    auto stats = bench::compute_summary(series.wall_times(), 1000, seed);

    std::string rendered;
    if (format == "ascii") {
        rendered = bench::format_ascii(series, stats);
    } else if (format == "markdown") {
        rendered = bench::format_markdown(series, stats);
    } else if (format == "json") {
        rendered = bench::format_json(series, stats);
    } else {
        rendered = bench::format_csv(series);
    }
    emit_output(rendered, output_path);
    return 0;
}

int cmd_compare(int argc, char* argv[]) {
    std::string format = "ascii";
    std::string output_path;
    std::uint64_t seed = 0x5eeda11ceULL;
    std::vector<std::string> files;

    for (int i = 2; i < argc; ++i) {
        std::string_view arg = argv[i];
        if ((arg == "-f" || arg == "--format") && i + 1 < argc) {
            format = argv[++i];
        } else if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            output_path = argv[++i];
        } else if (arg == "--seed" && i + 1 < argc) {
            seed = parse_u64(argv[++i], arg);
        } else if (arg.starts_with("-")) {
            std::cerr << "unknown or incomplete option: " << arg << '\n';
            return 2;
        } else {
            files.emplace_back(arg);
        }
    }

    if (files.size() != 2 || !valid_format(format)) {
        print_usage();
        return 2;
    }

    auto baseline = bench::load_series_json(files[0]);
    auto candidate = bench::load_series_json(files[1]);
    auto comp = bench::compare_series(baseline.name, baseline.wall_times(),
                                      candidate.name, candidate.wall_times(),
                                      1000, seed);

    std::string rendered;
    if (format == "ascii") {
        rendered = bench::format_comparison_ascii(comp);
    } else if (format == "markdown") {
        rendered = bench::format_comparison_markdown(comp);
    } else if (format == "json") {
        rendered = bench::format_comparison_json(comp);
    } else {
        rendered = bench::format_comparison_csv(baseline, candidate);
    }
    emit_output(rendered, output_path);
    return 0;
}

}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        print_usage();
        return 2;
    }
    std::string_view cmd = argv[1];
    if (cmd == "-h" || cmd == "--help") {
        print_usage();
        return 0;
    }
    try {
        if (cmd == "run") {
            return cmd_run(argc, argv);
        }
        if (cmd == "compare") {
            return cmd_compare(argc, argv);
        }
        std::cerr << "unknown command: " << cmd << '\n';
        print_usage();
        return 2;
    } catch (const std::exception& ex) {
        std::cerr << "error: " << ex.what() << '\n';
        return 1;
    }
}
