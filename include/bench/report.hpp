#ifndef BENCH_REPORT_HPP
#define BENCH_REPORT_HPP

#include "bench/runner.hpp"
#include "bench/stats.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace bench {

struct HistogramBin {
    double low = 0.0;
    double high = 0.0;
    std::size_t count = 0;
};

std::vector<HistogramBin> build_histogram(const std::vector<double>& values,
                                          std::size_t bins = 8);

std::string format_ascii(const BenchmarkSeries& series,
                         const SummaryStats& stats);
std::string format_markdown(const BenchmarkSeries& series,
                            const SummaryStats& stats);
std::string format_json(const BenchmarkSeries& series,
                        const SummaryStats& stats);
std::string format_csv(const BenchmarkSeries& series);

std::string format_comparison_ascii(const ComparisonResult& comp);
std::string format_comparison_markdown(const ComparisonResult& comp);
std::string format_comparison_json(const ComparisonResult& comp);
std::string format_comparison_csv(const BenchmarkSeries& baseline,
                                  const BenchmarkSeries& candidate);

BenchmarkSeries parse_series_json(const std::string& json_text);
BenchmarkSeries load_series_json(const std::filesystem::path& path);

}

#endif
