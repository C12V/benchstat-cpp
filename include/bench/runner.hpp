#ifndef BENCH_RUNNER_HPP
#define BENCH_RUNNER_HPP

#include <cstddef>
#include <string>
#include <vector>

namespace bench {

struct RunSample {
    double wall_ms = 0.0;
    double user_ms = 0.0;
    double sys_ms = 0.0;
    int exit_code = 0;
    bool signaled = false;
    int signal_num = 0;
};

struct RunOptions {
    std::size_t warmup = 3;
    std::size_t runs = 20;
    bool quiet = true;
    bool allow_nonzero = false;
};

struct BenchmarkSeries {
    std::string name;
    std::vector<std::string> command;
    std::size_t warmup_runs = 0;
    std::vector<RunSample> samples;
    std::size_t nonzero_count = 0;

    std::vector<double> wall_times() const;
    double mean_user_ms() const;
    double mean_sys_ms() const;
};

RunSample execute_once(const std::vector<std::string>& argv, bool quiet = true);
BenchmarkSeries run_benchmark(const std::string& name,
                              const std::vector<std::string>& argv,
                              const RunOptions& opts = {});
std::string join_command(const std::vector<std::string>& argv);

}

#endif
