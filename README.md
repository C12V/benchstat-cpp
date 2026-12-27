# benchstat-cpp

## NAME

benchstat-cpp - benchmark runner and statistical comparison tool

## SYNOPSIS

```sh
benchstat-cpp run [options] -- <command> [args...]
benchstat-cpp compare [options] <baseline.json> <candidate.json>
```

## DESCRIPTION

`benchstat-cpp` executes target commands directly via `fork(2)`, `execvp(3)`, and `wait4(2)` without spawning a shell. Wall time is measured with `std::chrono::steady_clock`; user and system CPU time come from `rusage`.

After discarding warmup iterations, it computes median, mean, sample standard deviation, interquartile range (IQR), outliers using the `1.5 * IQR` Tukey fence rule, interpolated percentiles (`p50`, `p90`, `p95`, `p99`), and a deterministic 95% bootstrap confidence interval for the median (1000 resamples).

When comparing two series, it runs a two-sided Mann-Whitney U test (exact dynamic programming for untied small samples with `n1 + n2 <= 40` and `n1 * n2 <= 400`, tie-corrected normal approximation with continuity correction otherwise).

## OPTIONS

`-n`, `--runs N`
    Number of measured iterations (default: `20`).

`-w`, `--warmup N`
    Number of discarded warmup iterations (default: `3`).

`--name LABEL`
    Label stored in reports and JSON output. Defaults to the joined command.

`-f`, `--format FMT`
    Output format: `ascii`, `markdown`, `json`, or `csv` (default: `ascii`).

`-o`, `--output FILE`
    Write output to `FILE` instead of stdout.

`--seed N`
    64-bit seed for deterministic bootstrap resampling.

`--allow-nonzero`
    Keep recording samples when a command exits non-zero instead of aborting.

`--verbose`
    Inherit stdout and stderr from the child process instead of redirecting them to `/dev/null`.

`-h`, `--help`
    Print usage and exit.

## READING THE P-VALUE

The Mann-Whitney U test evaluates the null hypothesis that values from baseline and candidate come from the same distribution without assuming normality.

- `p < 0.01`: strong evidence of a real timing shift between the two runs.
- `0.01 <= p < 0.05`: moderate evidence of a difference (marked significant).
- `p >= 0.05`: insufficient evidence; observed delta may be run-to-run noise.

Always inspect the p-value alongside the median delta, speedup ratio, and 95% bootstrap confidence interval. A tiny delta can still be statistically significant with low variance, and a large delta with wide overlapping CIs may not be reliable.

## EXAMPLES

Run a command with 5 warmup iterations and 30 measured runs, emitting an ASCII table with histogram:

```sh
./build/benchstat-cpp run -w 5 -n 30 --name parser-v1 -- ./parser input.dat
```

Save baseline and candidate results as JSON and compare them in Markdown:

```sh
./build/benchstat-cpp run -n 25 --name baseline -f json -o base.json -- ./app_old
./build/benchstat-cpp run -n 25 --name candidate -f json -o cand.json -- ./app_new
./build/benchstat-cpp compare -f markdown base.json cand.json
```

Export raw timings as CSV for external inspection:

```sh
./build/benchstat-cpp run -n 15 -f csv -o timings.csv -- /usr/bin/gzip -c sample.bin
```

## BUILD AND TEST

```sh
make
make test
make clean
```

Builds with `g++ -std=c++20 -O2 -Wall -Wextra` and zero external dependencies.

## EXIT STATUS

`0` on success, `1` on runtime or command failure (including non-zero child exit unless `--allow-nonzero` is set), `2` on invalid CLI usage.

## LICENSE

MIT. See `LICENSE`.
