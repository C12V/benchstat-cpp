#ifndef BENCH_STATS_HPP
#define BENCH_STATS_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace bench {

struct SummaryStats {
    std::size_t count = 0;
    double min = 0.0;
    double max = 0.0;
    double mean = 0.0;
    double stddev = 0.0;
    double median = 0.0;
    double p50 = 0.0;
    double p90 = 0.0;
    double p95 = 0.0;
    double p99 = 0.0;
    double q1 = 0.0;
    double q3 = 0.0;
    double iqr = 0.0;
    double low_fence = 0.0;
    double high_fence = 0.0;
    std::vector<double> outliers;
    double ci_low = 0.0;
    double ci_high = 0.0;
};

struct MannWhitneyResult {
    double u_stat = 0.0;
    double z_score = 0.0;
    double p_value = 1.0;
    bool exact = false;
};

struct ComparisonResult {
    std::string baseline_name;
    std::string candidate_name;
    SummaryStats baseline;
    SummaryStats candidate;
    double delta_median_ms = 0.0;
    double delta_median_pct = 0.0;
    double speedup = 1.0;
    MannWhitneyResult mwu;
    bool significant = false;
};

double percentile_sorted(const std::vector<double>& sorted, double p);
std::pair<double, double> bootstrap_median_ci(
    const std::vector<double>& values,
    std::size_t iterations = 1000,
    std::uint64_t seed = 0x5eeda11ceULL);
SummaryStats compute_summary(const std::vector<double>& values,
                             std::size_t bootstrap_iters = 1000,
                             std::uint64_t seed = 0x5eeda11ceULL);
MannWhitneyResult mann_whitney_u(const std::vector<double>& a,
                                 const std::vector<double>& b);
ComparisonResult compare_series(const std::string& baseline_name,
                                const std::vector<double>& baseline_values,
                                const std::string& candidate_name,
                                const std::vector<double>& candidate_values,
                                std::size_t bootstrap_iters = 1000,
                                std::uint64_t seed = 0x5eeda11ceULL);

}

#endif
