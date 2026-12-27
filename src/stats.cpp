#include "bench/stats.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>
#include <stdexcept>

namespace bench {

namespace {

double sorted_median(const std::vector<double>& sorted) {
    std::size_t n = sorted.size();
    if (n == 0) {
        return 0.0;
    }
    std::size_t mid = n / 2;
    if (n % 2 == 1) {
        return sorted[mid];
    }
    return 0.5 * (sorted[mid - 1] + sorted[mid]);
}

// Exact count of rank subsets of size n1 from {1..N} summing to <= target_u + n1*(n1+1)/2.
double exact_mwu_two_sided_p(std::size_t n1, std::size_t n2,
                             std::size_t u_min) {
    std::size_t total_u = n1 * n2;
    std::vector<double> dp((n1 + 1) * (total_u + 1), 0.0);
    auto at = [&](std::size_t k, std::size_t u) -> double& {
        return dp[k * (total_u + 1) + u];
    };
    at(0, 0) = 1.0;

    std::size_t n = n1 + n2;
    for (std::size_t item = 0; item < n; ++item) {
        std::size_t k_max = std::min(item + 1, n1);
        for (std::size_t k = k_max; k >= 1; --k) {
            std::size_t add = item + 1 - k;
            if (add > total_u) {
                continue;
            }
            for (std::size_t u = add; u <= total_u; ++u) {
                at(k, u) += at(k - 1, u - add);
            }
        }
    }

    double total_ways = 0.0;
    double tail_ways = 0.0;
    for (std::size_t u = 0; u <= total_u; ++u) {
        double ways = at(n1, u);
        total_ways += ways;
        if (u <= u_min) {
            tail_ways += ways;
        }
    }
    if (total_ways == 0.0) {
        return 1.0;
    }
    double one_sided = tail_ways / total_ways;
    return std::min(1.0, 2.0 * one_sided);
}

}

double percentile_sorted(const std::vector<double>& sorted, double p) {
    if (sorted.empty()) {
        throw std::invalid_argument("cannot compute percentile of empty series");
    }
    if (p <= 0.0) {
        return sorted.front();
    }
    if (p >= 1.0) {
        return sorted.back();
    }
    double pos = p * static_cast<double>(sorted.size() - 1);
    auto lo = static_cast<std::size_t>(std::floor(pos));
    auto hi = static_cast<std::size_t>(std::ceil(pos));
    double frac = pos - static_cast<double>(lo);
    return sorted[lo] * (1.0 - frac) + sorted[hi] * frac;
}

std::pair<double, double> bootstrap_median_ci(const std::vector<double>& values,
                                              std::size_t iterations,
                                              std::uint64_t seed) {
    if (values.empty()) {
        throw std::invalid_argument("cannot bootstrap empty series");
    }
    if (values.size() == 1 || iterations == 0) {
        return {values[0], values[0]};
    }

    std::mt19937_64 rng(seed);
    std::uniform_int_distribution<std::size_t> dist(0, values.size() - 1);

    std::vector<double> resample(values.size());
    std::vector<double> medians;
    medians.reserve(iterations);

    for (std::size_t i = 0; i < iterations; ++i) {
        for (std::size_t j = 0; j < values.size(); ++j) {
            resample[j] = values[dist(rng)];
        }
        std::sort(resample.begin(), resample.end());
        medians.push_back(sorted_median(resample));
    }

    std::sort(medians.begin(), medians.end());
    return {percentile_sorted(medians, 0.025),
            percentile_sorted(medians, 0.975)};
}

SummaryStats compute_summary(const std::vector<double>& values,
                             std::size_t bootstrap_iters,
                             std::uint64_t seed) {
    if (values.empty()) {
        throw std::invalid_argument("cannot summarize empty series");
    }

    std::vector<double> sorted = values;
    std::sort(sorted.begin(), sorted.end());

    SummaryStats s;
    s.count = sorted.size();
    s.min = sorted.front();
    s.max = sorted.back();

    double sum = std::accumulate(sorted.begin(), sorted.end(), 0.0);
    s.mean = sum / static_cast<double>(s.count);

    if (s.count > 1) {
        double sq = 0.0;
        for (double v : sorted) {
            double d = v - s.mean;
            sq += d * d;
        }
        s.stddev = std::sqrt(sq / static_cast<double>(s.count - 1));
    } else {
        s.stddev = 0.0;
    }

    s.p50 = percentile_sorted(sorted, 0.50);
    s.median = s.p50;
    s.p90 = percentile_sorted(sorted, 0.90);
    s.p95 = percentile_sorted(sorted, 0.95);
    s.p99 = percentile_sorted(sorted, 0.99);
    s.q1 = percentile_sorted(sorted, 0.25);
    s.q3 = percentile_sorted(sorted, 0.75);
    s.iqr = s.q3 - s.q1;
    s.low_fence = s.q1 - 1.5 * s.iqr;
    s.high_fence = s.q3 + 1.5 * s.iqr;

    for (double v : sorted) {
        if (v < s.low_fence || v > s.high_fence) {
            s.outliers.push_back(v);
        }
    }

    auto [ci_lo, ci_hi] =
        bootstrap_median_ci(sorted, bootstrap_iters, seed);
    s.ci_low = ci_lo;
    s.ci_high = ci_hi;
    return s;
}

MannWhitneyResult mann_whitney_u(const std::vector<double>& a,
                                 const std::vector<double>& b) {
    if (a.empty() || b.empty()) {
        throw std::invalid_argument(
            "Mann-Whitney U requires non-empty samples");
    }

    struct Tagged {
        double value;
        int group;
    };

    std::size_t n1 = a.size();
    std::size_t n2 = b.size();
    std::size_t n = n1 + n2;

    std::vector<Tagged> combined;
    combined.reserve(n);
    for (double v : a) {
        combined.push_back(Tagged{v, 0});
    }
    for (double v : b) {
        combined.push_back(Tagged{v, 1});
    }
    std::sort(combined.begin(), combined.end(),
              [](const Tagged& x, const Tagged& y) { return x.value < y.value; });

    double rank_sum_a = 0.0;
    double tie_term = 0.0;
    bool has_ties = false;

    std::size_t i = 0;
    while (i < n) {
        std::size_t j = i + 1;
        while (j < n && combined[j].value == combined[i].value) {
            ++j;
        }
        std::size_t count = j - i;
        if (count > 1) {
            has_ties = true;
            double t = static_cast<double>(count);
            tie_term += t * t * t - t;
        }
        double avg_rank =
            0.5 * (static_cast<double>(i + 1) + static_cast<double>(j));
        for (std::size_t k = i; k < j; ++k) {
            if (combined[k].group == 0) {
                rank_sum_a += avg_rank;
            }
        }
        i = j;
    }

    double fn1 = static_cast<double>(n1);
    double fn2 = static_cast<double>(n2);
    double fn = static_cast<double>(n);

    double u1 = rank_sum_a - fn1 * (fn1 + 1.0) * 0.5;
    double u2 = fn1 * fn2 - u1;
    double u_min = std::min(u1, u2);
    double mu = fn1 * fn2 * 0.5;

    double variance = 0.0;
    if (fn > 1.0) {
        double tie_adj = tie_term / (fn * (fn - 1.0));
        variance = fn1 * fn2 * (fn + 1.0 - tie_adj) / 12.0;
    }

    MannWhitneyResult res;
    res.u_stat = u_min;
    if (variance <= 0.0) {
        res.z_score = 0.0;
        res.p_value = 1.0;
        return res;
    }

    double sigma = std::sqrt(variance);
    double diff = std::abs(u1 - mu);
    // Continuity correction matches discrete U distribution against normal tail.
    double corr = diff > 0.5 ? (diff - 0.5) : 0.0;
    res.z_score = (u1 >= mu ? corr : -corr) / sigma;

    if (!has_ties && n <= 40 && n1 * n2 <= 400) {
        res.exact = true;
        res.p_value = exact_mwu_two_sided_p(
            n1, n2, static_cast<std::size_t>(std::llround(u_min)));
    } else {
        double p = std::erfc(std::abs(res.z_score) / std::sqrt(2.0));
        res.p_value = std::clamp(p, 0.0, 1.0);
    }
    return res;
}

ComparisonResult compare_series(const std::string& baseline_name,
                                const std::vector<double>& baseline_values,
                                const std::string& candidate_name,
                                const std::vector<double>& candidate_values,
                                std::size_t bootstrap_iters,
                                std::uint64_t seed) {
    ComparisonResult comp;
    comp.baseline_name = baseline_name;
    comp.candidate_name = candidate_name;
    comp.baseline = compute_summary(baseline_values, bootstrap_iters, seed);
    comp.candidate =
        compute_summary(candidate_values, bootstrap_iters, seed + 1);
    comp.delta_median_ms = comp.candidate.median - comp.baseline.median;
    if (comp.baseline.median != 0.0) {
        comp.delta_median_pct =
            (comp.delta_median_ms / comp.baseline.median) * 100.0;
    }
    if (comp.candidate.median > 0.0 && comp.baseline.median > 0.0) {
        comp.speedup = comp.baseline.median / comp.candidate.median;
    }
    comp.mwu = mann_whitney_u(baseline_values, candidate_values);
    comp.significant = comp.mwu.p_value < 0.05;
    return comp;
}

}
