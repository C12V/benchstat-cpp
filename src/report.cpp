#include "bench/report.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>
#include <variant>

namespace bench {

namespace {

std::string json_escape(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 2);
    for (unsigned char c : input) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (c < 0x20) {
                std::ostringstream oss;
                oss << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                    << static_cast<int>(c);
                out += oss.str();
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return out;
}

std::string csv_escape(const std::string& input) {
    bool needs_quote = false;
    for (char c : input) {
        if (c == ',' || c == '"' || c == '\n' || c == '\r') {
            needs_quote = true;
            break;
        }
    }
    if (!needs_quote) {
        return input;
    }
    std::string out = "\"";
    for (char c : input) {
        if (c == '"') {
            out += "\"\"";
        } else {
            out.push_back(c);
        }
    }
    out.push_back('"');
    return out;
}

std::string md_escape(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    for (char c : input) {
        if (c == '|') {
            out += "\\|";
        } else if (c == '\n' || c == '\r') {
            out.push_back(' ');
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::string fmt(double v, int precision = 3) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(precision) << v;
    return oss.str();
}

std::string fmt_signed(double v, int precision = 3) {
    std::ostringstream oss;
    oss << std::showpos << std::fixed << std::setprecision(precision) << v;
    return oss.str();
}

void write_summary_json(std::ostringstream& oss, const SummaryStats& s) {
    oss << "{\n"
        << "    \"count\": " << s.count << ",\n"
        << "    \"min_ms\": " << std::setprecision(6) << s.min << ",\n"
        << "    \"max_ms\": " << s.max << ",\n"
        << "    \"mean_ms\": " << s.mean << ",\n"
        << "    \"stddev_ms\": " << s.stddev << ",\n"
        << "    \"median_ms\": " << s.median << ",\n"
        << "    \"p50_ms\": " << s.p50 << ",\n"
        << "    \"p90_ms\": " << s.p90 << ",\n"
        << "    \"p95_ms\": " << s.p95 << ",\n"
        << "    \"p99_ms\": " << s.p99 << ",\n"
        << "    \"q1_ms\": " << s.q1 << ",\n"
        << "    \"q3_ms\": " << s.q3 << ",\n"
        << "    \"iqr_ms\": " << s.iqr << ",\n"
        << "    \"outlier_count\": " << s.outliers.size() << ",\n"
        << "    \"ci_low_ms\": " << s.ci_low << ",\n"
        << "    \"ci_high_ms\": " << s.ci_high << "\n"
        << "  }";
}

struct JsonValue {
    using Object = std::map<std::string, JsonValue>;
    using Array = std::vector<JsonValue>;
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> data;

    bool is_object() const { return std::holds_alternative<Object>(data); }
    bool is_array() const { return std::holds_alternative<Array>(data); }
    bool is_string() const { return std::holds_alternative<std::string>(data); }
    bool is_number() const { return std::holds_alternative<double>(data); }
    bool is_bool() const { return std::holds_alternative<bool>(data); }

    const Object& as_object() const {
        if (!is_object()) {
            throw std::runtime_error("JSON field is not an object");
        }
        return std::get<Object>(data);
    }

    const Array& as_array() const {
        if (!is_array()) {
            throw std::runtime_error("JSON field is not an array");
        }
        return std::get<Array>(data);
    }

    const std::string& as_string() const {
        if (!is_string()) {
            throw std::runtime_error("JSON field is not a string");
        }
        return std::get<std::string>(data);
    }

    double as_number() const {
        if (!is_number()) {
            throw std::runtime_error("JSON field is not a number");
        }
        return std::get<double>(data);
    }

    bool as_bool() const {
        if (!is_bool()) {
            throw std::runtime_error("JSON field is not a boolean");
        }
        return std::get<bool>(data);
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& text) : text_(text) {}

    JsonValue parse() {
        skip_ws();
        JsonValue val = parse_value();
        skip_ws();
        if (pos_ != text_.size()) {
            throw std::runtime_error("unexpected trailing characters in JSON");
        }
        return val;
    }

private:
    const std::string& text_;
    std::size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < text_.size() &&
               std::isspace(static_cast<unsigned char>(text_[pos_]))) {
            ++pos_;
        }
    }

    char peek() const {
        if (pos_ >= text_.size()) {
            throw std::runtime_error("unexpected end of JSON input");
        }
        return text_[pos_];
    }

    JsonValue parse_value() {
        skip_ws();
        char c = peek();
        if (c == '{') {
            return parse_object();
        }
        if (c == '[') {
            return parse_array();
        }
        if (c == '"') {
            return JsonValue{parse_string()};
        }
        if (c == 't') {
            expect_literal("true");
            return JsonValue{true};
        }
        if (c == 'f') {
            expect_literal("false");
            return JsonValue{false};
        }
        if (c == 'n') {
            expect_literal("null");
            return JsonValue{nullptr};
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            return JsonValue{parse_number()};
        }
        throw std::runtime_error("unexpected character in JSON");
    }

    void expect_literal(const char* lit) {
        for (const char* p = lit; *p != '\0'; ++p) {
            if (pos_ >= text_.size() || text_[pos_] != *p) {
                throw std::runtime_error("invalid JSON literal");
            }
            ++pos_;
        }
    }

    std::string parse_string() {
        if (peek() != '"') {
            throw std::runtime_error("expected '\"'");
        }
        ++pos_;
        std::string out;
        while (pos_ < text_.size()) {
            char c = text_[pos_++];
            if (c == '"') {
                return out;
            }
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (pos_ >= text_.size()) {
                throw std::runtime_error("unterminated JSON escape");
            }
            char esc = text_[pos_++];
            switch (esc) {
            case '"':
                out.push_back('"');
                break;
            case '\\':
                out.push_back('\\');
                break;
            case '/':
                out.push_back('/');
                break;
            case 'b':
                out.push_back('\b');
                break;
            case 'f':
                out.push_back('\f');
                break;
            case 'n':
                out.push_back('\n');
                break;
            case 'r':
                out.push_back('\r');
                break;
            case 't':
                out.push_back('\t');
                break;
            case 'u': {
                if (pos_ + 4 > text_.size()) {
                    throw std::runtime_error("truncated \\u escape in JSON");
                }
                unsigned int code = 0;
                for (int i = 0; i < 4; ++i) {
                    char h = text_[pos_++];
                    code <<= 4;
                    if (h >= '0' && h <= '9') {
                        code |= static_cast<unsigned int>(h - '0');
                    } else if (h >= 'a' && h <= 'f') {
                        code |= static_cast<unsigned int>(10 + h - 'a');
                    } else if (h >= 'A' && h <= 'F') {
                        code |= static_cast<unsigned int>(10 + h - 'A');
                    } else {
                        throw std::runtime_error("invalid \\u escape in JSON");
                    }
                }
                out.push_back(static_cast<char>(code < 128 ? code : '?'));
                break;
            }
            default:
                throw std::runtime_error("invalid escape sequence in JSON");
            }
        }
        throw std::runtime_error("unterminated JSON string");
    }

    double parse_number() {
        std::size_t start = pos_;
        if (text_[pos_] == '-') {
            ++pos_;
        }
        if (pos_ >= text_.size() ||
            !std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
            throw std::runtime_error("invalid JSON number");
        }
        while (pos_ < text_.size() &&
               std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
            ++pos_;
        }
        if (pos_ < text_.size() && text_[pos_] == '.') {
            ++pos_;
            if (pos_ >= text_.size() ||
                !std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
                throw std::runtime_error("invalid JSON fraction");
            }
            while (pos_ < text_.size() &&
                   std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
                ++pos_;
            }
        }
        if (pos_ < text_.size() &&
            (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < text_.size() &&
                (text_[pos_] == '+' || text_[pos_] == '-')) {
                ++pos_;
            }
            if (pos_ >= text_.size() ||
                !std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
                throw std::runtime_error("invalid JSON exponent");
            }
            while (pos_ < text_.size() &&
                   std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
                ++pos_;
            }
        }
        std::string token = text_.substr(start, pos_ - start);
        std::size_t consumed = 0;
        double value = std::stod(token, &consumed);
        if (consumed != token.size()) {
            throw std::runtime_error("failed to parse JSON number");
        }
        return value;
    }

    JsonValue parse_array() {
        ++pos_;
        JsonValue::Array arr;
        skip_ws();
        if (peek() == ']') {
            ++pos_;
            return JsonValue{std::move(arr)};
        }
        while (true) {
            arr.push_back(parse_value());
            skip_ws();
            char c = peek();
            if (c == ']') {
                ++pos_;
                return JsonValue{std::move(arr)};
            }
            if (c != ',') {
                throw std::runtime_error("expected ',' or ']' in JSON array");
            }
            ++pos_;
        }
    }

    JsonValue parse_object() {
        ++pos_;
        JsonValue::Object obj;
        skip_ws();
        if (peek() == '}') {
            ++pos_;
            return JsonValue{std::move(obj)};
        }
        while (true) {
            skip_ws();
            std::string key = parse_string();
            skip_ws();
            if (peek() != ':') {
                throw std::runtime_error("expected ':' in JSON object");
            }
            ++pos_;
            obj[std::move(key)] = parse_value();
            skip_ws();
            char c = peek();
            if (c == '}') {
                ++pos_;
                return JsonValue{std::move(obj)};
            }
            if (c != ',') {
                throw std::runtime_error("expected ',' or '}' in JSON object");
            }
            ++pos_;
        }
    }
};

}

std::vector<HistogramBin> build_histogram(const std::vector<double>& values,
                                          std::size_t bins) {
    if (values.empty() || bins == 0) {
        return {};
    }
    auto [min_it, max_it] = std::minmax_element(values.begin(), values.end());
    double lo = *min_it;
    double hi = *max_it;

    if (hi <= lo) {
        return {HistogramBin{lo, hi, values.size()}};
    }

    std::vector<HistogramBin> hist(bins);
    double width = (hi - lo) / static_cast<double>(bins);
    for (std::size_t i = 0; i < bins; ++i) {
        hist[i].low = lo + static_cast<double>(i) * width;
        hist[i].high = (i + 1 == bins) ? hi : hist[i].low + width;
    }

    for (double v : values) {
        auto idx = static_cast<std::size_t>((v - lo) / width);
        if (idx >= bins) {
            idx = bins - 1;
        }
        ++hist[idx].count;
    }
    return hist;
}

std::string format_ascii(const BenchmarkSeries& series,
                         const SummaryStats& stats) {
    std::ostringstream oss;
    oss << "Benchmark: " << series.name << '\n';
    if (!series.command.empty()) {
        oss << "Command:   " << join_command(series.command) << '\n';
    }
    oss << "Runs:      " << stats.count << " (warmup: " << series.warmup_runs
        << ", nonzero: " << series.nonzero_count << ")\n\n";

    oss << "Metric        Value (ms)\n"
        << "------------------------\n"
        << "Median (p50)  " << fmt(stats.median) << '\n'
        << "Mean          " << fmt(stats.mean) << '\n'
        << "Stddev        " << fmt(stats.stddev) << '\n'
        << "Min / Max     " << fmt(stats.min) << " / " << fmt(stats.max) << '\n'
        << "IQR (Q1-Q3)   " << fmt(stats.iqr) << " (" << fmt(stats.q1) << " - "
        << fmt(stats.q3) << ")\n"
        << "p90 / p95     " << fmt(stats.p90) << " / " << fmt(stats.p95) << '\n'
        << "p99           " << fmt(stats.p99) << '\n'
        << "95% CI (med)  [" << fmt(stats.ci_low) << ", " << fmt(stats.ci_high)
        << "]\n"
        << "Outliers      " << stats.outliers.size() << '\n'
        << "CPU user/sys  " << fmt(series.mean_user_ms()) << " / "
        << fmt(series.mean_sys_ms()) << '\n';

    auto hist = build_histogram(series.wall_times(), 8);
    if (!hist.empty()) {
        std::size_t max_count = 0;
        for (const auto& b : hist) {
            max_count = std::max(max_count, b.count);
        }
        oss << "\nDistribution (wall ms)\n";
        for (const auto& b : hist) {
            std::size_t bar_len =
                max_count > 0 ? (b.count * 24 + max_count - 1) / max_count : 0;
            oss << "  [" << std::setw(8) << fmt(b.low) << ", " << std::setw(8)
                << fmt(b.high) << "] " << std::setw(4) << b.count << " |"
                << std::string(bar_len, '#') << '\n';
        }
    }
    return oss.str();
}

std::string format_markdown(const BenchmarkSeries& series,
                            const SummaryStats& stats) {
    std::ostringstream oss;
    oss << "### " << md_escape(series.name) << "\n\n"
        << "| Metric | Value |\n"
        << "|---|---|\n"
        << "| Runs | " << stats.count << " (warmup: " << series.warmup_runs
        << ") |\n"
        << "| Median (p50) | " << fmt(stats.median) << " ms |\n"
        << "| Mean | " << fmt(stats.mean) << " ms |\n"
        << "| Stddev | " << fmt(stats.stddev) << " ms |\n"
        << "| Min / Max | " << fmt(stats.min) << " / " << fmt(stats.max)
        << " ms |\n"
        << "| IQR | " << fmt(stats.iqr) << " ms |\n"
        << "| p90 / p95 / p99 | " << fmt(stats.p90) << " / " << fmt(stats.p95)
        << " / " << fmt(stats.p99) << " ms |\n"
        << "| 95% Bootstrap CI | [" << fmt(stats.ci_low) << ", "
        << fmt(stats.ci_high) << "] ms |\n"
        << "| Outliers (1.5*IQR) | " << stats.outliers.size() << " |\n"
        << "| CPU user / sys | " << fmt(series.mean_user_ms()) << " / "
        << fmt(series.mean_sys_ms()) << " ms |\n";
    return oss.str();
}

std::string format_json(const BenchmarkSeries& series,
                        const SummaryStats& stats) {
    std::ostringstream oss;
    oss << "{\n"
        << "  \"name\": \"" << json_escape(series.name) << "\",\n"
        << "  \"warmup_runs\": " << series.warmup_runs << ",\n"
        << "  \"nonzero_count\": " << series.nonzero_count << ",\n"
        << "  \"command\": [";
    for (std::size_t i = 0; i < series.command.size(); ++i) {
        if (i > 0) {
            oss << ", ";
        }
        oss << '"' << json_escape(series.command[i]) << '"';
    }
    oss << "],\n"
        << "  \"summary\": ";
    write_summary_json(oss, stats);
    oss << ",\n"
        << "  \"samples\": [\n";
    for (std::size_t i = 0; i < series.samples.size(); ++i) {
        const auto& s = series.samples[i];
        oss << "    {\"wall_ms\": " << std::setprecision(6) << s.wall_ms
            << ", \"user_ms\": " << s.user_ms << ", \"sys_ms\": " << s.sys_ms
            << ", \"exit_code\": " << s.exit_code
            << ", \"signaled\": " << (s.signaled ? "true" : "false")
            << ", \"signal_num\": " << s.signal_num << "}";
        if (i + 1 < series.samples.size()) {
            oss << ',';
        }
        oss << '\n';
    }
    oss << "  ]\n}\n";
    return oss.str();
}

std::string format_csv(const BenchmarkSeries& series) {
    std::ostringstream oss;
    oss << "name,run,wall_ms,user_ms,sys_ms,exit_code\n";
    for (std::size_t i = 0; i < series.samples.size(); ++i) {
        const auto& s = series.samples[i];
        oss << csv_escape(series.name) << ',' << (i + 1) << ','
            << std::setprecision(6) << s.wall_ms << ',' << s.user_ms << ','
            << s.sys_ms << ',' << s.exit_code << '\n';
    }
    return oss.str();
}

std::string format_comparison_ascii(const ComparisonResult& comp) {
    std::ostringstream oss;
    oss << "Comparison: " << comp.baseline_name << " vs " << comp.candidate_name
        << "\n\n"
        << std::left << std::setw(18) << "Metric" << std::setw(22) << "Baseline"
        << std::setw(22) << "Candidate" << '\n'
        << std::string(62, '-') << '\n'
        << std::setw(18) << "Runs" << std::setw(22) << comp.baseline.count
        << std::setw(22) << comp.candidate.count << '\n'
        << std::setw(18) << "Median (ms)" << std::setw(22)
        << fmt(comp.baseline.median) << std::setw(22)
        << fmt(comp.candidate.median) << '\n'
        << std::setw(18) << "Mean (ms)" << std::setw(22)
        << fmt(comp.baseline.mean) << std::setw(22) << fmt(comp.candidate.mean)
        << '\n'
        << std::setw(18) << "Stddev (ms)" << std::setw(22)
        << fmt(comp.baseline.stddev) << std::setw(22)
        << fmt(comp.candidate.stddev) << '\n'
        << std::setw(18) << "IQR (ms)" << std::setw(22)
        << fmt(comp.baseline.iqr) << std::setw(22) << fmt(comp.candidate.iqr)
        << '\n'
        << std::setw(18) << "p95 (ms)" << std::setw(22)
        << fmt(comp.baseline.p95) << std::setw(22) << fmt(comp.candidate.p95)
        << '\n'
        << std::setw(18) << "p99 (ms)" << std::setw(22)
        << fmt(comp.baseline.p99) << std::setw(22) << fmt(comp.candidate.p99)
        << '\n'
        << std::setw(18) << "95% CI (ms)" << std::setw(22)
        << ("[" + fmt(comp.baseline.ci_low) + ", " + fmt(comp.baseline.ci_high) +
            "]")
        << std::setw(22)
        << ("[" + fmt(comp.candidate.ci_low) + ", " +
            fmt(comp.candidate.ci_high) + "]")
        << '\n'
        << std::setw(18) << "Outliers" << std::setw(22)
        << comp.baseline.outliers.size() << std::setw(22)
        << comp.candidate.outliers.size() << '\n';

    oss << "\nDelta (median): " << fmt_signed(comp.delta_median_ms)
        << " ms (" << fmt_signed(comp.delta_median_pct, 2) << "%)"
        << "  speedup=" << fmt(comp.speedup, 3) << "x\n"
        << "Mann-Whitney U: U=" << fmt(comp.mwu.u_stat, 1)
        << " z=" << fmt(comp.mwu.z_score, 3)
        << " p=" << std::setprecision(4) << comp.mwu.p_value
        << (comp.mwu.exact ? " (exact)" : " (approx)") << " -> "
        << (comp.significant ? "statistically significant (p < 0.05)"
                             : "no significant difference")
        << '\n';
    return oss.str();
}

std::string format_comparison_markdown(const ComparisonResult& comp) {
    std::ostringstream oss;
    oss << "| Metric | " << md_escape(comp.baseline_name) << " | "
        << md_escape(comp.candidate_name) << " |\n"
        << "|---|---:|---:|\n"
        << "| Runs | " << comp.baseline.count << " | " << comp.candidate.count
        << " |\n"
        << "| Median (ms) | " << fmt(comp.baseline.median) << " | "
        << fmt(comp.candidate.median) << " |\n"
        << "| Mean (ms) | " << fmt(comp.baseline.mean) << " | "
        << fmt(comp.candidate.mean) << " |\n"
        << "| Stddev (ms) | " << fmt(comp.baseline.stddev) << " | "
        << fmt(comp.candidate.stddev) << " |\n"
        << "| IQR (ms) | " << fmt(comp.baseline.iqr) << " | "
        << fmt(comp.candidate.iqr) << " |\n"
        << "| p95 / p99 (ms) | " << fmt(comp.baseline.p95) << " / "
        << fmt(comp.baseline.p99) << " | " << fmt(comp.candidate.p95) << " / "
        << fmt(comp.candidate.p99) << " |\n"
        << "| 95% CI (ms) | [" << fmt(comp.baseline.ci_low) << ", "
        << fmt(comp.baseline.ci_high) << "] | [" << fmt(comp.candidate.ci_low)
        << ", " << fmt(comp.candidate.ci_high) << "] |\n"
        << "| Outliers | " << comp.baseline.outliers.size() << " | "
        << comp.candidate.outliers.size() << " |\n\n"
        << "Delta: " << fmt_signed(comp.delta_median_pct, 2) << "%"
        << " (speedup " << fmt(comp.speedup, 3)
        << "x), Mann-Whitney U p=" << std::setprecision(4) << comp.mwu.p_value
        << " (" << (comp.significant ? "significant" : "not significant")
        << ").\n";
    return oss.str();
}

std::string format_comparison_json(const ComparisonResult& comp) {
    std::ostringstream oss;
    oss << "{\n"
        << "  \"baseline_name\": \"" << json_escape(comp.baseline_name)
        << "\",\n"
        << "  \"candidate_name\": \"" << json_escape(comp.candidate_name)
        << "\",\n"
        << "  \"baseline\": ";
    write_summary_json(oss, comp.baseline);
    oss << ",\n"
        << "  \"candidate\": ";
    write_summary_json(oss, comp.candidate);
    oss << ",\n"
        << "  \"delta_median_ms\": " << std::setprecision(6)
        << comp.delta_median_ms << ",\n"
        << "  \"delta_median_pct\": " << comp.delta_median_pct << ",\n"
        << "  \"speedup\": " << comp.speedup << ",\n"
        << "  \"mann_whitney_u\": " << comp.mwu.u_stat << ",\n"
        << "  \"z_score\": " << comp.mwu.z_score << ",\n"
        << "  \"p_value\": " << comp.mwu.p_value << ",\n"
        << "  \"exact\": " << (comp.mwu.exact ? "true" : "false") << ",\n"
        << "  \"significant\": " << (comp.significant ? "true" : "false")
        << "\n}\n";
    return oss.str();
}

std::string format_comparison_csv(const BenchmarkSeries& baseline,
                                  const BenchmarkSeries& candidate) {
    std::ostringstream oss;
    oss << "series,name,run,wall_ms,user_ms,sys_ms,exit_code\n";
    for (std::size_t i = 0; i < baseline.samples.size(); ++i) {
        const auto& s = baseline.samples[i];
        oss << "baseline," << csv_escape(baseline.name) << ',' << (i + 1) << ','
            << std::setprecision(6) << s.wall_ms << ',' << s.user_ms << ','
            << s.sys_ms << ',' << s.exit_code << '\n';
    }
    for (std::size_t i = 0; i < candidate.samples.size(); ++i) {
        const auto& s = candidate.samples[i];
        oss << "candidate," << csv_escape(candidate.name) << ',' << (i + 1)
            << ',' << std::setprecision(6) << s.wall_ms << ',' << s.user_ms
            << ',' << s.sys_ms << ',' << s.exit_code << '\n';
    }
    return oss.str();
}

BenchmarkSeries parse_series_json(const std::string& json_text) {
    JsonParser parser(json_text);
    JsonValue root = parser.parse();
    const auto& obj = root.as_object();

    BenchmarkSeries series;
    if (auto it = obj.find("name"); it != obj.end()) {
        series.name = it->second.as_string();
    }
    if (auto it = obj.find("warmup_runs"); it != obj.end()) {
        series.warmup_runs = static_cast<std::size_t>(it->second.as_number());
    }
    if (auto it = obj.find("nonzero_count"); it != obj.end()) {
        series.nonzero_count = static_cast<std::size_t>(it->second.as_number());
    }
    if (auto it = obj.find("command"); it != obj.end()) {
        for (const auto& elem : it->second.as_array()) {
            series.command.push_back(elem.as_string());
        }
    }

    auto samples_it = obj.find("samples");
    if (samples_it == obj.end()) {
        throw std::runtime_error("benchmark JSON missing 'samples' array");
    }
    for (const auto& elem : samples_it->second.as_array()) {
        const auto& sobj = elem.as_object();
        RunSample s;
        if (auto it = sobj.find("wall_ms"); it != sobj.end()) {
            s.wall_ms = it->second.as_number();
        } else {
            throw std::runtime_error("sample missing 'wall_ms'");
        }
        if (auto it = sobj.find("user_ms"); it != sobj.end()) {
            s.user_ms = it->second.as_number();
        }
        if (auto it = sobj.find("sys_ms"); it != sobj.end()) {
            s.sys_ms = it->second.as_number();
        }
        if (auto it = sobj.find("exit_code"); it != sobj.end()) {
            s.exit_code = static_cast<int>(it->second.as_number());
        }
        if (auto it = sobj.find("signaled"); it != sobj.end()) {
            s.signaled = it->second.as_bool();
        }
        if (auto it = sobj.find("signal_num"); it != sobj.end()) {
            s.signal_num = static_cast<int>(it->second.as_number());
        }
        series.samples.push_back(s);
    }

    if (series.samples.empty()) {
        throw std::runtime_error("benchmark JSON contains no samples");
    }
    return series;
}

BenchmarkSeries load_series_json(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("failed to open JSON file: " + path.string());
    }
    std::ostringstream oss;
    oss << in.rdbuf();
    return parse_series_json(oss.str());
}

}
