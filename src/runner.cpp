#include "bench/runner.hpp"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <sstream>
#include <stdexcept>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

namespace bench {

namespace {

double timeval_to_ms(const timeval& tv) {
    return static_cast<double>(tv.tv_sec) * 1000.0 +
           static_cast<double>(tv.tv_usec) / 1000.0;
}

void close_fd(int fd) {
    while (::close(fd) == -1 && errno == EINTR) {
    }
}

void redirect_to_devnull(int target_fd, int flags) {
    int null_fd = ::open("/dev/null", flags);
    if (null_fd >= 0) {
        if (null_fd != target_fd) {
            ::dup2(null_fd, target_fd);
            close_fd(null_fd);
        }
    }
}

void write_errno_and_exit(int pipe_fd, int err) {
    ssize_t written = ::write(pipe_fd, &err, sizeof(err));
    (void)written;
    close_fd(pipe_fd);
    ::_exit(127);
}

int read_child_errno(int pipe_fd) {
    int err = 0;
    std::size_t got = 0;
    auto* dst = reinterpret_cast<char*>(&err);
    while (got < sizeof(err)) {
        ssize_t n = ::read(pipe_fd, dst + got, sizeof(err) - got);
        if (n > 0) {
            got += static_cast<std::size_t>(n);
        } else if (n == 0) {
            break;
        } else if (errno != EINTR) {
            break;
        }
    }
    return got == sizeof(err) ? err : 0;
}

}

std::vector<double> BenchmarkSeries::wall_times() const {
    std::vector<double> out;
    out.reserve(samples.size());
    for (const auto& s : samples) {
        out.push_back(s.wall_ms);
    }
    return out;
}

double BenchmarkSeries::mean_user_ms() const {
    if (samples.empty()) {
        return 0.0;
    }
    double total = 0.0;
    for (const auto& s : samples) {
        total += s.user_ms;
    }
    return total / static_cast<double>(samples.size());
}

double BenchmarkSeries::mean_sys_ms() const {
    if (samples.empty()) {
        return 0.0;
    }
    double total = 0.0;
    for (const auto& s : samples) {
        total += s.sys_ms;
    }
    return total / static_cast<double>(samples.size());
}

std::string join_command(const std::vector<std::string>& argv) {
    std::ostringstream oss;
    for (std::size_t i = 0; i < argv.size(); ++i) {
        if (i > 0) {
            oss << ' ';
        }
        oss << argv[i];
    }
    return oss.str();
}

RunSample execute_once(const std::vector<std::string>& argv, bool quiet) {
    if (argv.empty() || argv[0].empty()) {
        throw std::invalid_argument("command argv must not be empty");
    }

    int err_pipe[2] = {-1, -1};
    if (::pipe2(err_pipe, O_CLOEXEC) != 0) {
        throw std::runtime_error(std::string("pipe2 failed: ") +
                                 std::strerror(errno));
    }

    std::vector<char*> cargv;
    cargv.reserve(argv.size() + 1);
    for (const auto& arg : argv) {
        cargv.push_back(const_cast<char*>(arg.c_str()));
    }
    cargv.push_back(nullptr);

    auto start = std::chrono::steady_clock::now();
    pid_t pid = ::fork();
    if (pid < 0) {
        int saved = errno;
        close_fd(err_pipe[0]);
        close_fd(err_pipe[1]);
        throw std::runtime_error(std::string("fork failed: ") +
                                 std::strerror(saved));
    }

    if (pid == 0) {
        close_fd(err_pipe[0]);
        redirect_to_devnull(STDIN_FILENO, O_RDONLY);
        if (quiet) {
            redirect_to_devnull(STDOUT_FILENO, O_WRONLY);
            redirect_to_devnull(STDERR_FILENO, O_WRONLY);
        }
        ::execvp(cargv[0], cargv.data());
        write_errno_and_exit(err_pipe[1], errno);
    }

    close_fd(err_pipe[1]);
    int status = 0;
    rusage ru{};
    while (::wait4(pid, &status, 0, &ru) == -1) {
        if (errno != EINTR) {
            int saved = errno;
            close_fd(err_pipe[0]);
            throw std::runtime_error(std::string("wait4 failed: ") +
                                     std::strerror(saved));
        }
    }
    auto end = std::chrono::steady_clock::now();

    // Non-empty pipe means execvp failed before O_CLOEXEC closed the write end.
    int exec_err = read_child_errno(err_pipe[0]);
    close_fd(err_pipe[0]);
    if (exec_err != 0) {
        throw std::runtime_error("failed to execute '" + argv[0] + "': " +
                                 std::strerror(exec_err));
    }

    RunSample sample;
    sample.wall_ms =
        std::chrono::duration<double, std::milli>(end - start).count();
    sample.user_ms = timeval_to_ms(ru.ru_utime);
    sample.sys_ms = timeval_to_ms(ru.ru_stime);

    if (WIFEXITED(status)) {
        sample.exit_code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        sample.signaled = true;
        sample.signal_num = WTERMSIG(status);
        sample.exit_code = 128 + sample.signal_num;
    }
    return sample;
}

BenchmarkSeries run_benchmark(const std::string& name,
                              const std::vector<std::string>& argv,
                              const RunOptions& opts) {
    if (opts.runs == 0) {
        throw std::invalid_argument("runs must be greater than zero");
    }

    for (std::size_t w = 0; w < opts.warmup; ++w) {
        RunSample s = execute_once(argv, opts.quiet);
        if (s.exit_code != 0 && !opts.allow_nonzero) {
            throw std::runtime_error(
                "warmup run exited with code " + std::to_string(s.exit_code));
        }
    }

    BenchmarkSeries series;
    series.name = name.empty() ? join_command(argv) : name;
    series.command = argv;
    series.warmup_runs = opts.warmup;
    series.samples.reserve(opts.runs);

    for (std::size_t i = 0; i < opts.runs; ++i) {
        RunSample s = execute_once(argv, opts.quiet);
        if (s.exit_code != 0) {
            ++series.nonzero_count;
            if (!opts.allow_nonzero) {
                throw std::runtime_error("run " + std::to_string(i + 1) +
                                         " exited with code " +
                                         std::to_string(s.exit_code));
            }
        }
        series.samples.push_back(s);
    }
    return series;
}

}
