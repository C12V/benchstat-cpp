#include "bench/report.hpp"
#include "bench/runner.hpp"
#include "bench/stats.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

int g_passed = 0;
int g_failed = 0;

void require(bool cond, const std::string& msg) {
    if (!cond) {
        throw std::runtime_error(msg);
    }
}

bool approx(double a, double b, double eps = 1e-6) {
    return std::abs(a - b) <= eps;
}

void run_test(const std::string& name, const std::function<void()>& fn) {
    try {
        fn();
        ++g_passed;
        std::cout << "[PASS] " << name << '\n';
    } catch (const std::exception& ex) {
        ++g_failed;
        std::cerr << "[FAIL] " << name << ": " << ex.what() << '\n';
    }
}

struct TempDir {
    fs::path path;

    explicit TempDir(const std::string& prefix) {
        std::random_device rd;
        std::mt19937_64 gen(rd());
        path = fs::temp_directory_path() / (prefix + "-" + std::to_string(gen()));
        fs::create_directories(path);
    }

    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

bench::BenchmarkSeries make_series(const std::string& name,
                                   const std::vector<double>& walls) {
    bench::BenchmarkSeries s;
    s.name = name;
    s.command = {"/bin/echo", name};
    s.warmup_runs = 2;
    for (double w : walls) {
        s.samples.push_back(bench::RunSample{w, w * 0.6, w * 0.1, 0, false, 0});
    }
    return s;
}

}

int main() {
    run_test("summary_basic_odd_and_even", [] {
        auto odd = bench::compute_summary({10.0, 2.0, 6.0, 8.0, 4.0});
        require(odd.count == 5, "count mismatch");
        require(approx(odd.min, 2.0) && approx(odd.max, 10.0), "min/max mismatch");
        require(approx(odd.mean, 6.0), "mean mismatch");
        require(approx(odd.median, 6.0), "odd median mismatch");
        require(approx(odd.stddev, std::sqrt(10.0)), "sample stddev mismatch");

        auto even = bench::compute_summary({1.0, 2.0, 3.0, 4.0});
        require(approx(even.median, 2.5), "even median mismatch");
        require(approx(even.mean, 2.5), "even mean mismatch");
    });

    run_test("percentiles_linear_interpolation", [] {
        std::vector<double> vals;
        for (int i = 0; i <= 100; ++i) {
            vals.push_back(static_cast<double>(i));
        }
        auto s = bench::compute_summary(vals);
        require(approx(s.p50, 50.0), "p50 mismatch");
        require(approx(s.p90, 90.0), "p90 mismatch");
        require(approx(s.p95, 95.0), "p95 mismatch");
        require(approx(s.p99, 99.0), "p99 mismatch");
        require(approx(s.q1, 25.0) && approx(s.q3, 75.0), "quartiles mismatch");
        require(approx(s.iqr, 50.0), "iqr mismatch");
    });

    run_test("iqr_outlier_detection_low_and_high", [] {
        std::vector<double> vals = {1.0, 10.0, 11.0, 12.0, 12.0, 13.0, 14.0,
                                    14.0, 15.0, 50.0};
        auto s = bench::compute_summary(vals);
        require(s.outliers.size() == 2,
                "expected 2 outliers, got " + std::to_string(s.outliers.size()));
        require(approx(s.outliers[0], 1.0) && approx(s.outliers[1], 50.0),
                "wrong outlier values");
    });

    run_test("zero_variance_series_handled", [] {
        auto s = bench::compute_summary({42.0, 42.0, 42.0, 42.0, 42.0});
        require(approx(s.stddev, 0.0), "stddev must be 0");
        require(approx(s.iqr, 0.0), "iqr must be 0");
        require(s.outliers.empty(), "zero variance must have no outliers");
        require(approx(s.ci_low, 42.0) && approx(s.ci_high, 42.0),
                "ci must collapse on constant data");
    });

    run_test("small_and_empty_samples", [] {
        auto single = bench::compute_summary({7.5});
        require(single.count == 1 && approx(single.stddev, 0.0),
                "single sample stddev must be 0");
        require(approx(single.ci_low, 7.5) && approx(single.ci_high, 7.5),
                "single sample CI mismatch");

        auto pair = bench::compute_summary({4.0, 8.0});
        require(approx(pair.median, 6.0) && approx(pair.p95, 7.8),
                "pair stats mismatch");

        bool threw = false;
        try {
            bench::compute_summary({});
        } catch (const std::invalid_argument&) {
            threw = true;
        }
        require(threw, "empty summary must throw");
    });

    run_test("bootstrap_ci_deterministic_and_bounds_median", [] {
        std::vector<double> vals = {10.1, 10.4, 10.2, 10.8, 10.5, 10.3,
                                    10.6, 10.9, 10.4, 10.7, 11.0, 10.2};
        auto c1 = bench::bootstrap_median_ci(vals, 1000, 123456);
        auto c2 = bench::bootstrap_median_ci(vals, 1000, 123456);
        require(approx(c1.first, c2.first, 1e-12) &&
                    approx(c1.second, c2.second, 1e-12),
                "bootstrap CI must be deterministic");
        auto s = bench::compute_summary(vals, 1000, 123456);
        require(c1.first <= s.median && s.median <= c1.second,
                "CI must contain median");
        require(c1.first >= s.min && c1.second <= s.max,
                "CI must lie within [min, max]");
    });

    run_test("bootstrap_ci_reflects_spread", [] {
        std::vector<double> tight = {10.0, 10.1, 10.1, 10.2, 10.2, 10.2, 10.3};
        std::vector<double> wide = {1.0, 5.0, 9.0, 10.2, 12.0, 18.0, 25.0};
        auto ct = bench::bootstrap_median_ci(tight, 1000, 99);
        auto cw = bench::bootstrap_median_ci(wide, 1000, 99);
        require((cw.second - cw.first) > (ct.second - ct.first),
                "wider sample must yield wider CI");
    });

    run_test("mwu_separated_series_p_lt_0_01", [] {
        std::vector<double> a = {1.0, 1.2, 1.4, 1.6, 1.8, 2.0, 2.2, 2.4};
        std::vector<double> b = {10.0, 10.3, 10.5, 10.7, 10.9, 11.1, 11.3, 11.5};
        auto res = bench::mann_whitney_u(a, b);
        require(approx(res.u_stat, 0.0), "expected U=0 for separated series");
        require(res.p_value < 0.01,
                "expected p < 0.01, got " + std::to_string(res.p_value));
    });

    run_test("mwu_identical_series_p_gt_0_2", [] {
        std::vector<double> a = {5.0, 6.0, 7.0, 8.0, 9.0, 10.0, 11.0, 12.0};
        auto res = bench::mann_whitney_u(a, a);
        require(res.p_value > 0.2,
                "expected p > 0.2, got " + std::to_string(res.p_value));
        require(approx(res.p_value, 1.0), "identical series must yield p=1");
    });

    run_test("mwu_overlapping_series_p_gt_0_2", [] {
        std::vector<double> a = {1.0, 3.0, 5.0, 7.0, 9.0, 11.0, 13.0, 15.0};
        std::vector<double> b = {2.0, 4.0, 6.0, 8.0, 10.0, 12.0, 14.0, 16.0};
        auto res = bench::mann_whitney_u(a, b);
        require(res.p_value > 0.2,
                "expected p > 0.2 on interleaved data, got " +
                    std::to_string(res.p_value));
    });

    run_test("mwu_constant_and_large_tied_series", [] {
        std::vector<double> c(10, 5.0);
        auto r1 = bench::mann_whitney_u(c, c);
        require(approx(r1.p_value, 1.0) && approx(r1.z_score, 0.0),
                "all-equal series must return z=0, p=1");

        std::vector<double> low(25, 2.0);
        std::vector<double> high(25, 8.0);
        auto r2 = bench::mann_whitney_u(low, high);
        require(!r2.exact, "n > 40 should use normal approx");
        require(r2.p_value < 0.01, "tied separated series must have p < 0.01");
    });

    run_test("compare_series_speedup_and_delta", [] {
        std::vector<double> base = {20.0, 20.5, 19.8, 20.2, 20.1, 20.3, 19.9};
        std::vector<double> cand = {10.0, 10.2, 9.9, 10.1, 10.3, 9.8, 10.0};
        auto cmp = bench::compare_series("old", base, "new", cand, 1000, 7);
        require(cmp.significant, "2x speedup must be significant");
        require(cmp.delta_median_ms < 0.0, "delta must be negative");
        require(cmp.speedup > 1.9 && cmp.speedup < 2.1, "speedup should be ~2x");
    });

    run_test("runner_executes_real_command_with_warmup", [] {
        bench::RunOptions opts;
        opts.warmup = 2;
        opts.runs = 4;
        opts.quiet = true;
        auto series = bench::run_benchmark("true_cmd", {"/bin/true"}, opts);
        require(series.warmup_runs == 2, "warmup count mismatch");
        require(series.samples.size() == 4, "sample count mismatch");
        require(series.nonzero_count == 0, "unexpected nonzero exit");
        for (const auto& s : series.samples) {
            require(s.wall_ms >= 0.0 && s.user_ms >= 0.0 && s.sys_ms >= 0.0,
                    "negative timing recorded");
            require(s.exit_code == 0, "expected exit code 0");
        }
    });

    run_test("runner_handles_nonzero_exit_codes", [] {
        bench::RunOptions strict;
        strict.warmup = 0;
        strict.runs = 2;
        strict.allow_nonzero = false;

        bool threw = false;
        try {
            bench::run_benchmark("fail", {"/bin/false"}, strict);
        } catch (const std::runtime_error&) {
            threw = true;
        }
        require(threw, "strict mode must reject nonzero exit");

        bench::RunOptions tolerant = strict;
        tolerant.allow_nonzero = true;
        auto series = bench::run_benchmark("fail", {"/bin/false"}, tolerant);
        require(series.samples.size() == 2, "expected 2 recorded samples");
        require(series.nonzero_count == 2, "expected nonzero_count == 2");
        require(series.samples[0].exit_code == 1, "expected exit code 1");
    });

    run_test("runner_reports_missing_executable", [] {
        bool threw = false;
        try {
            bench::execute_once({"/nonexistent/command-xyz-123"}, true);
        } catch (const std::runtime_error& ex) {
            threw = true;
            std::string msg = ex.what();
            require(msg.find("failed to execute") != std::string::npos,
                    "unexpected exec error: " + msg);
        }
        require(threw, "missing binary must throw");
    });

    run_test("json_roundtrip_preserves_series", [] {
        auto original = make_series("algo \"v1\", fast",
                                    {12.1, 12.5, 11.9, 12.3, 12.0});
        original.samples[2].exit_code = 2;
        original.nonzero_count = 1;
        auto summary = bench::compute_summary(original.wall_times());
        std::string json = bench::format_json(original, summary);

        auto parsed = bench::parse_series_json(json);
        require(parsed.name == original.name, "name roundtrip mismatch");
        require(parsed.warmup_runs == original.warmup_runs,
                "warmup roundtrip mismatch");
        require(parsed.nonzero_count == 1, "nonzero_count roundtrip mismatch");
        require(parsed.samples.size() == original.samples.size(),
                "sample count mismatch");
        require(approx(parsed.samples[2].wall_ms, 11.9, 1e-4),
                "sample wall_ms mismatch");
        require(parsed.samples[2].exit_code == 2, "sample exit_code mismatch");
    });

    run_test("json_compare_exports_ascii_markdown_json_csv", [] {
        TempDir tmp("benchstat-cmp");
        auto s1 = make_series("baseline", {15.0, 15.2, 14.9, 15.1, 15.3, 15.0});
        auto s2 = make_series("candidate", {9.0, 9.2, 8.9, 9.1, 9.3, 9.0});

        fs::path p1 = tmp.path / "base.json";
        fs::path p2 = tmp.path / "cand.json";
        {
            std::ofstream out(p1);
            out << bench::format_json(s1, bench::compute_summary(s1.wall_times()));
        }
        {
            std::ofstream out(p2);
            out << bench::format_json(s2, bench::compute_summary(s2.wall_times()));
        }

        auto l1 = bench::load_series_json(p1);
        auto l2 = bench::load_series_json(p2);
        auto cmp = bench::compare_series(l1.name, l1.wall_times(), l2.name,
                                         l2.wall_times());

        std::string ascii = bench::format_comparison_ascii(cmp);
        std::string md = bench::format_comparison_markdown(cmp);
        std::string json = bench::format_comparison_json(cmp);
        std::string csv = bench::format_comparison_csv(l1, l2);

        require(ascii.find("Mann-Whitney U") != std::string::npos,
                "ascii missing MWU line");
        require(md.find("| Median (ms) |") != std::string::npos,
                "markdown missing median row");
        require(json.find("\"p_value\"") != std::string::npos,
                "json missing p_value");
        require(csv.find("baseline,baseline,1,") != std::string::npos &&
                    csv.find("candidate,candidate,1,") != std::string::npos,
                "csv missing series rows");

        std::string single_ascii =
            bench::format_ascii(s1, bench::compute_summary(s1.wall_times()));
        require(single_ascii.find("Distribution (wall ms)") != std::string::npos,
                "single ascii report missing histogram");
    });

    run_test("malformed_json_and_escaping", [] {
        bool threw = false;
        try {
            bench::parse_series_json("{bad json");
        } catch (const std::runtime_error&) {
            threw = true;
        }
        require(threw, "malformed JSON must throw");

        auto s = make_series("a|b, \"c\"", {5.0, 5.0, 5.0});
        auto summary = bench::compute_summary(s.wall_times());
        std::string md = bench::format_markdown(s, summary);
        std::string csv = bench::format_csv(s);
        require(md.find("a\\|b") != std::string::npos, "markdown pipe escape missing");
        require(csv.find("\"a|b, \"\"c\"\"\"") != std::string::npos,
                "csv quoting mismatch");
    });

    std::cout << "\nResult: " << g_passed << " passed, " << g_failed
              << " failed\n";
    return g_failed == 0 ? 0 : 1;
}
