// P1 rule-layer micro-benchmark in the QA five.bench/1 archive format.
//
// Workloads (single-threaded, fixed seeds): legal move generation on a fixed
// midgame position, Zobrist position hash recompute, Position copy, and random
// playout games. Build metadata (commit/branch/dirty, compiler, CMake/Ninja)
// is injected by CMake at configure time; host info is queried at runtime.
//
// Usage: five_core_bench [--out PATH] [--repeats N] [--seed S]

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <intrin.h>
#else
#  include <unistd.h>
#  if defined(__x86_64__) || defined(__i386__)
#    include <cpuid.h>
#  endif
#endif

#include "five/core/game.hpp"
#include "five/core/position.hpp"
#include "five/core/rule_config.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "five/version.hpp"

#ifndef FIVE_GIT_COMMIT
#  define FIVE_GIT_COMMIT "unknown"
#endif
#ifndef FIVE_GIT_SHORT
#  define FIVE_GIT_SHORT "unknown"
#endif
#ifndef FIVE_GIT_BRANCH
#  define FIVE_GIT_BRANCH "unknown"
#endif
#ifndef FIVE_GIT_DIRTY
#  define FIVE_GIT_DIRTY "unknown"
#endif
#ifndef FIVE_BUILD_PRESET
#  define FIVE_BUILD_PRESET "custom"
#endif
#ifndef FIVE_BUILD_TYPE
#  define FIVE_BUILD_TYPE "unknown"
#endif
#ifndef FIVE_COMPILER
#  define FIVE_COMPILER "unknown"
#endif
#ifndef FIVE_CMAKE_VERSION
#  define FIVE_CMAKE_VERSION "unknown"
#endif
#ifndef FIVE_NINJA_VERSION
#  define FIVE_NINJA_VERSION "unknown"
#endif
#ifndef FIVE_BUILD_FLAGS
#  define FIVE_BUILD_FLAGS "unknown"
#endif

namespace {

using Clock = std::chrono::steady_clock;
using namespace five::core;

volatile std::uint64_t g_sink = 0;

struct Rng {
    std::uint64_t state;
    explicit Rng(std::uint64_t seed) noexcept : state(seed) {}
    std::uint64_t next() noexcept {
        std::uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }
};

struct RunRecord {
    double elapsed_ms = 0.0;
    double iterations = 0.0;
    double plies = 0.0;
    double throughput_per_sec = 0.0;
    double plies_per_sec = 0.0;
};

struct Aggregate {
    double median = 0.0;
    double min = 0.0;
    double max = 0.0;
    double dispersion = 0.0;  // (max - min) / median
};

struct CaseRecord {
    std::string case_id;
    std::string budget_type;
    double budget_value = 0.0;
    std::uint64_t seed = 0;
    bool playout = false;
    std::string notes;
    std::vector<RunRecord> runs;
};

Aggregate aggregate_of(const std::vector<RunRecord>& runs, double RunRecord::*member) {
    std::vector<double> values;
    values.reserve(runs.size());
    for (const auto& run : runs) values.push_back(run.*member);
    std::sort(values.begin(), values.end());
    Aggregate a;
    if (values.empty()) return a;
    const std::size_t n = values.size();
    a.median = (n % 2 == 1) ? values[n / 2] : (values[n / 2 - 1] + values[n / 2]) / 2.0;
    a.min = values.front();
    a.max = values.back();
    a.dispersion = a.median != 0.0 ? (a.max - a.min) / a.median : 0.0;
    return a;
}

double ms_between(Clock::time_point a, Clock::time_point b) {
    return std::chrono::duration<double, std::milli>(b - a).count();
}

Position make_fixed_position(const RuleSet& rules) {
    Position position = rules.initial_position();
    const std::uint32_t moves[] = {112, 113, 127, 128, 97, 98};  // (7,7) (8,7) (7,8) (8,8) (7,6) (8,6)
    for (const std::uint32_t index : moves) {
        auto next = rules.apply(position, Move{index});
        if (next.is_err()) {
            std::fprintf(stderr, "fixture move %u rejected: %s\n", index, next.error().message.c_str());
            std::exit(1);
        }
        position = next.value();
    }
    return position;
}

CaseRecord run_legal_moves(const RuleSet& rules, const Position& position, int repeats) {
    CaseRecord out;
    out.case_id = "legal_moves_generation";
    out.budget_type = "fixed_iterations";
    out.budget_value = 100000;
    out.seed = 0;
    out.notes = "RuleSet::legal_moves() on a fixed 6-stone midgame position; returns a 219-element vector (counted each call).";
    const std::uint64_t iterations = 100000;
    for (int w = 0; w < 2; ++w) {
        std::uint64_t checksum = 0;
        for (std::uint64_t i = 0; i < 500; ++i) checksum += rules.legal_moves(position).value().size();
        g_sink = checksum;
    }
    for (int r = 0; r < repeats; ++r) {
        std::uint64_t checksum = 0;
        const auto t0 = Clock::now();
        for (std::uint64_t i = 0; i < iterations; ++i) {
            const auto legal = rules.legal_moves(position);
            checksum += legal.value().size();
            g_sink = checksum;
        }
        const auto t1 = Clock::now();
        RunRecord run;
        run.elapsed_ms = ms_between(t0, t1);
        run.iterations = static_cast<double>(iterations);
        run.throughput_per_sec = run.iterations * 1000.0 / run.elapsed_ms;
        out.runs.push_back(run);
        g_sink = checksum;
    }
    return out;
}

CaseRecord run_hash(const Position& position, int repeats) {
    CaseRecord out;
    out.case_id = "position_hash_recompute";
    out.budget_type = "fixed_iterations";
    out.budget_value = 1000000;
    out.seed = 0;
    out.notes = "compute_position_hash() full recompute (Zobrist 64-bit, hash_version=1) on the fixed midgame position.";
    const std::uint64_t iterations = 1000000;
    for (int w = 0; w < 2; ++w) {
        std::uint64_t checksum = 0;
        for (std::uint64_t i = 0; i < 2000; ++i) checksum ^= compute_position_hash(position);
        g_sink = checksum;
    }
    for (int r = 0; r < repeats; ++r) {
        std::uint64_t checksum = 0;
        const auto t0 = Clock::now();
        for (std::uint64_t i = 0; i < iterations; ++i) {
            checksum ^= compute_position_hash(position);
            g_sink = checksum;
        }
        const auto t1 = Clock::now();
        RunRecord run;
        run.elapsed_ms = ms_between(t0, t1);
        run.iterations = static_cast<double>(iterations);
        run.throughput_per_sec = run.iterations * 1000.0 / run.elapsed_ms;
        out.runs.push_back(run);
    }
    return out;
}

CaseRecord run_copy(const Position& position, int repeats) {
    CaseRecord out;
    out.case_id = "position_copy";
    out.budget_type = "fixed_iterations";
    out.budget_value = 2000000;
    out.seed = 0;
    out.notes = "Position value copy (19x19 max storage + metadata) on the fixed midgame position.";
    const std::uint64_t iterations = 2000000;
    for (int w = 0; w < 2; ++w) {
        std::uint64_t checksum = 0;
        for (std::uint64_t i = 0; i < 5000; ++i) {
            const Position copy = position;
            checksum ^= copy.move_count();
        }
        g_sink = checksum;
    }
    for (int r = 0; r < repeats; ++r) {
        std::uint64_t checksum = 0;
        const auto t0 = Clock::now();
        for (std::uint64_t i = 0; i < iterations; ++i) {
            const Position copy = position;
            checksum ^= copy.position_hash();
            g_sink = checksum;
        }
        const auto t1 = Clock::now();
        RunRecord run;
        run.elapsed_ms = ms_between(t0, t1);
        run.iterations = static_cast<double>(iterations);
        run.throughput_per_sec = run.iterations * 1000.0 / run.elapsed_ms;
        out.runs.push_back(run);
    }
    return out;
}

CaseRecord run_random_playout(const RuleSet& rules, std::uint64_t seed, int repeats) {
    CaseRecord out;
    out.case_id = "random_playout";
    out.budget_type = "fixed_games";
    out.budget_value = 300;
    out.seed = seed;
    out.playout = true;
    out.notes = "Random legal-move self-play through Game/RuleSet (uniform RNG); fixed seeds derived from --seed and repeat index.";
    const int games = 300;
    for (int w = 0; w < 2; ++w) {
        Rng rng(seed ^ 0xAAAAAAAAAAAAAAAAULL);
        for (int g = 0; g < 3; ++g) {
            Game game(rules);
            while (!game.terminal().is_terminal()) {
                const auto legal = rules.legal_moves(game.position());
                const Move move = legal.value()[rng.next() % legal.value().size()];
                if (game.play(move).is_err()) break;
            }
        }
    }
    for (int r = 0; r < repeats; ++r) {
        Rng rng(seed ^ (static_cast<std::uint64_t>(r + 1) * 0x9E3779B97F4A7C15ULL));
        std::uint64_t plies = 0;
        const auto t0 = Clock::now();
        for (int g = 0; g < games; ++g) {
            Game game(rules);
            while (!game.terminal().is_terminal()) {
                const auto legal = rules.legal_moves(game.position());
                if (legal.is_err() || legal.value().empty()) {
                    std::fprintf(stderr, "playout invariant failure\n");
                    std::exit(1);
                }
                const Move move = legal.value()[rng.next() % legal.value().size()];
                auto applied = game.play(move);
                if (applied.is_err()) {
                    std::fprintf(stderr, "playout move rejected: %s\n", applied.error().message.c_str());
                    std::exit(1);
                }
                ++plies;
            }
        }
        const auto t1 = Clock::now();
        RunRecord run;
        run.elapsed_ms = ms_between(t0, t1);
        run.iterations = games;
        run.plies = static_cast<double>(plies);
        run.throughput_per_sec = run.iterations * 1000.0 / run.elapsed_ms;
        run.plies_per_sec = run.plies * 1000.0 / run.elapsed_ms;
        out.runs.push_back(run);
    }
    return out;
}

std::string json_escape(const std::string& s) {
    std::string out;
    for (const char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default: out += c; break;
        }
    }
    return out;
}

std::string utc_now() {
    const std::time_t now = std::time(nullptr);
    std::tm tmv{};
#ifdef _WIN32
    gmtime_s(&tmv, &now);
#else
    gmtime_r(&now, &tmv);
#endif
    char buffer[32]{};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tmv);
    return buffer;
}

std::string host_name() {
#ifdef _WIN32
    char buffer[256]{};
    DWORD size = sizeof(buffer);
    if (GetComputerNameA(buffer, &size)) return buffer;
    return "unknown";
#else
    char buffer[256]{};
    if (gethostname(buffer, sizeof(buffer)) == 0) return buffer;
    return "unknown";
#endif
}

std::string os_string() {
#ifdef _WIN32
    using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
    const HMODULE ntdll = GetModuleHandleA("ntdll.dll");
    if (ntdll != nullptr) {
        const auto fn = reinterpret_cast<RtlGetVersionFn>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion")));
        if (fn != nullptr) {
            RTL_OSVERSIONINFOW info{};
            info.dwOSVersionInfoSize = sizeof(info);
            if (fn(&info) == 0) {
                return "Windows " + std::to_string(info.dwMajorVersion) + "." + std::to_string(info.dwMinorVersion) +
                       "." + std::to_string(info.dwBuildNumber) + (sizeof(void*) == 8 ? " x64" : " x86");
            }
        }
    }
    return "Windows (version unknown)";
#else
    return "non-Windows (uname not queried)";
#endif
}

std::string cpu_brand() {
#if defined(_WIN32) || defined(__x86_64__) || defined(__i386__)
    int regs[4]{};
    char brand[49]{};
#  ifdef _WIN32
    __cpuid(regs, static_cast<int>(0x80000000u));
    if (static_cast<unsigned>(regs[0]) >= 0x80000004u) {
        for (int i = 0; i < 3; ++i) {
            __cpuid(regs, static_cast<int>(0x80000002u + i));
            std::memcpy(brand + i * 16, regs, 16);
        }
    }
#  elif defined(__x86_64__) || defined(__i386__)
    unsigned int eax = 0, ebx = 0, ecx = 0, edx = 0;
    __get_cpuid(0x80000000u, &eax, &ebx, &ecx, &edx);
    if (eax >= 0x80000004u) {
        for (unsigned int i = 0; i < 3; ++i) {
            __get_cpuid(0x80000002u + i, &eax, &ebx, &ecx, &edx);
            const unsigned int values[4] = {eax, ebx, ecx, edx};
            std::memcpy(brand + i * 16, values, 16);
        }
    }
#  endif
    std::string text(brand);
    const auto first = text.find_first_not_of(' ');
    if (first != std::string::npos) text.erase(0, first);
    const auto last = text.find_last_not_of(' ');
    if (last != std::string::npos) text.erase(last + 1);
    if (!text.empty()) return text;
#endif
    return "unknown";
}

double memory_gb() {
#ifdef _WIN32
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status)) {
        return static_cast<double>(status.ullTotalPhys) / (1024.0 * 1024.0 * 1024.0);
    }
#endif
    return 0.0;
}

std::string join_command(int argc, char** argv) {
    std::string out;
    for (int i = 0; i < argc; ++i) {
        if (i != 0) out.push_back(' ');
        out += argv[i];
    }
    return out;
}

void emit_aggregate(std::ostream& out, const std::string& key, const Aggregate& a) {
    out << "\"" << key << "\": {\"median\": " << a.median << ", \"min\": " << a.min << ", \"max\": "
        << a.max << ", \"relative_dispersion\": " << a.dispersion << "}";
}

void emit_json(std::ostream& out, const std::string& command, const std::vector<CaseRecord>& cases,
               const RuleInfo& info) {
    const unsigned cores = std::thread::hardware_concurrency();
    out << "{\n";
    out << "  \"schema_version\": \"five.bench/1\",\n";
    out << "  \"created_at_utc\": \"" << utc_now() << "\",\n";
    out << "  \"repo\": {\"url\": \"https://github.com/mutouyun/Monte-Carlo.git\", \"commit\": \""
        << FIVE_GIT_COMMIT << "\", \"commit_short\": \"" << FIVE_GIT_SHORT << "\", \"branch\": \""
        << FIVE_GIT_BRANCH << "\", \"dirty\": " << (FIVE_GIT_DIRTY ? "true" : "false")
        << ", \"describe\": \"\", \"project_subdir\": \"five\"},\n";
    out << "  \"build\": {\"preset\": \"" << FIVE_BUILD_PRESET << "\", \"build_type\": \"" << FIVE_BUILD_TYPE
        << "\", \"compiler\": \"" << FIVE_COMPILER << "\", \"cmake\": \"" << FIVE_CMAKE_VERSION
        << "\", \"ninja\": \"" << FIVE_NINJA_VERSION << "\", \"cxx_standard\": \"17\", \"flags\": \""
        << FIVE_BUILD_FLAGS << "\"},\n";
    out << "  \"host\": {\"name\": \"" << json_escape(host_name()) << "\", \"os\": \"" << json_escape(os_string())
        << "\", \"cpu\": \"" << json_escape(cpu_brand()) << "\", \"logical_cores\": " << cores
        << ", \"memory_gb\": " << memory_gb()
        << ", \"power_plan\": \"unknown\", \"notes\": \"single-threaded rule-layer microbench; no NN/GPU; shared dev machine (other bots may run concurrently)\"},\n";
    out << "  \"cases\": [\n";
    for (std::size_t c = 0; c < cases.size(); ++c) {
        const CaseRecord& cse = cases[c];
        out << "    {\n";
        out << "      \"case_id\": \"" << cse.case_id << "\",\n";
        out << "      \"tool\": \"five_core_bench\",\n";
        out << "      \"command\": \"" << json_escape(command) << "\",\n";
        out << "      \"engine\": \"five_core rules (" << json_escape(info.rule_id) << " v" << info.rule_version
            << ", hash_version=" << info.hash_version << ", encoding_version=" << five::kInputEncodingVersion << ")\",\n";
        out << "      \"budget\": {\"type\": \"" << cse.budget_type << "\", \"value\": " << cse.budget_value
            << ", \"seed\": " << (cse.seed == 0 ? std::string("null") : std::to_string(cse.seed))
            << ", \"threads\": 1},\n";
        out << "      \"repeats\": " << cse.runs.size() << ",\n";
        out << "      \"runs\": [\n";
        for (std::size_t r = 0; r < cse.runs.size(); ++r) {
            const RunRecord& run = cse.runs[r];
            out << "        {\"elapsed_ms\": " << run.elapsed_ms << ", \"iterations\": " << static_cast<std::uint64_t>(run.iterations)
                << ", \"throughput_per_sec\": " << run.throughput_per_sec;
            if (cse.playout) {
                out << ", \"games\": " << static_cast<std::uint64_t>(run.iterations)
                    << ", \"plies\": " << static_cast<std::uint64_t>(run.plies)
                    << ", \"plies_per_sec\": " << run.plies_per_sec;
            }
            out << "}" << (r + 1 < cse.runs.size() ? "," : "") << "\n";
        }
        out << "      ],\n";
        out << "      \"aggregate\": {\n";
        out << "        "; emit_aggregate(out, "elapsed_ms", aggregate_of(cse.runs, &RunRecord::elapsed_ms)); out << ",\n";
        if (cse.playout) {
            out << "        "; emit_aggregate(out, "games_per_sec", aggregate_of(cse.runs, &RunRecord::throughput_per_sec)); out << ",\n";
            out << "        "; emit_aggregate(out, "plies_per_sec", aggregate_of(cse.runs, &RunRecord::plies_per_sec)); out << "\n";
        } else {
            out << "        "; emit_aggregate(out, "throughput_per_sec", aggregate_of(cse.runs, &RunRecord::throughput_per_sec)); out << "\n";
        }
        out << "      },\n";
        out << "      \"notes\": \"" << json_escape(cse.notes) << "\"\n";
        out << "    }" << (c + 1 < cases.size() ? "," : "") << "\n";
    }
    out << "  ],\n";
    out << "  \"verdict\": {\"stage\": \"P1\", \"gate\": \"rule-microbench (QA baseline-archive-format: W/recorded for P1)\", "
           "\"result\": \"recorded\", \"compared_to\": \"P0 legacy five_bench rollout baseline is not semantically comparable; "
           "this is the P1 first-version rule-layer baseline\", \"summary\": \"Deterministic workloads with fixed seeds; "
           "throughput numbers are time-class (W) and noisy on a shared 4-core machine.\"}\n";
    out << "}\n";
}

}  // namespace

int main(int argc, char** argv) {
    std::string out_path;
    int repeats = 3;
    std::uint64_t seed = 20261227;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            std::printf("five_core_bench [--out PATH] [--repeats N] [--seed S]\n");
            return 0;
        } else if (arg == "--out" && i + 1 < argc) {
            out_path = argv[++i];
        } else if (arg == "--repeats" && i + 1 < argc) {
            repeats = std::atoi(argv[++i]);
            if (repeats < 1) {
                std::fprintf(stderr, "--repeats must be >= 1\n");
                return 2;
            }
        } else if (arg == "--seed" && i + 1 < argc) {
            seed = std::strtoull(argv[++i], nullptr, 10);
        } else {
            std::fprintf(stderr, "unknown/incomplete option: %s\n", arg.c_str());
            return 2;
        }
    }

    auto rules_result = RuleRegistry::builtin().create_ruleset("freestyle-gomoku", 1, RuleConfig{});
    if (rules_result.is_err()) {
        std::fprintf(stderr, "cannot create ruleset: %s\n", rules_result.error().message.c_str());
        return 1;
    }
    const RuleSet& rules = *rules_result.value();
    const RuleInfo info = rules.info();
    const Position position = make_fixed_position(rules);

    std::vector<CaseRecord> cases;
    cases.push_back(run_legal_moves(rules, position, repeats));
    cases.push_back(run_hash(position, repeats));
    cases.push_back(run_copy(position, repeats));
    cases.push_back(run_random_playout(rules, seed, repeats));

    for (const CaseRecord& cse : cases) {
        const Aggregate t = aggregate_of(cse.runs, &RunRecord::throughput_per_sec);
        std::printf("%-26s median_throughput=%.1f/s min=%.1f max=%.1f dispersion=%.3f elapsed_ms_median=%.2f\n",
                    cse.case_id.c_str(), t.median, t.min, t.max, t.dispersion,
                    aggregate_of(cse.runs, &RunRecord::elapsed_ms).median);
        if (cse.playout) {
            const Aggregate p = aggregate_of(cse.runs, &RunRecord::plies_per_sec);
            std::printf("%-26s plies_per_sec median=%.1f min=%.1f max=%.1f\n", "", p.median, p.min, p.max);
        }
    }

    const std::string command = join_command(argc, argv);
    if (!out_path.empty()) {
        std::ofstream file(out_path);
        if (!file) {
            std::fprintf(stderr, "cannot write %s\n", out_path.c_str());
            return 1;
        }
        emit_json(file, command, cases, info);
        std::printf("wrote five.bench/1 JSON: %s\n", out_path.c_str());
    } else {
        emit_json(std::cout, command, cases, info);
    }
    return 0;
}
