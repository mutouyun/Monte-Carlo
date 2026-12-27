// P0 benchmark harness for the legacy `five` engine.
//
// For a fixed starting position it runs five_calc_next() under several budgets
// (timeout loops and/or rollout soft limit) and records, per run:
//   wall time, callbacks, rollouts (last callback total), rollouts/s,
//   process memory (working set / private bytes) and thread count samples,
//   process CPU time.
//
// Legacy semantics being measured (not changed here):
//   timeout = N   -> do_calc loops N+1 times (~N+1 s), callback each loop
//   limit         -> rollout soft cap checked once per ~1 s loop
//   no thread-count parameter (pool size = hardware_concurrency)
//
// The engine is randomized (thread_local mt19937-seeded default_random_engine
// via random_device; unordered_map iteration order), so run with repeats and
// compare medians. The harness adds exactly one sampling thread during calls.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <mutex>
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
#  include <psapi.h>
#  include <tlhelp32.h>
#endif

#include "five.h"

namespace {

using Clock = std::chrono::steady_clock;
constexpr unsigned kNoMove = 15;
constexpr std::size_t kUnlimited = std::size_t(-1);

struct ProcSample {
    unsigned threads = 0;
    unsigned long long ws_kb = 0;
    unsigned long long private_kb = 0;
    unsigned long long cpu_ms = 0;
    unsigned long long ws_process_peak_kb = 0;
};

#ifdef _WIN32
unsigned count_process_threads() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    THREADENTRY32 te{};
    te.dwSize = sizeof(te);
    const DWORD pid = GetCurrentProcessId();
    unsigned n = 0;
    if (Thread32First(snap, &te)) {
        do {
            if (te.th32OwnerProcessID == pid) ++n;
        } while (Thread32Next(snap, &te));
    }
    CloseHandle(snap);
    return n;
}

unsigned long long filetime_to_ms(const FILETIME& ft) {
    ULARGE_INTEGER u{};
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return static_cast<unsigned long long>(u.QuadPart / 10000ull);
}

ProcSample sample_process() {
    ProcSample s;
    s.threads = count_process_threads();
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (GetProcessMemoryInfo(GetCurrentProcess(),
                             reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc),
                             sizeof(pmc))) {
        s.ws_kb = static_cast<unsigned long long>(pmc.WorkingSetSize / 1024);
        s.private_kb = static_cast<unsigned long long>(pmc.PrivateUsage / 1024);
        s.ws_process_peak_kb = static_cast<unsigned long long>(pmc.PeakWorkingSetSize / 1024);
    }
    FILETIME creation{}, exit{}, kernel{}, user{};
    if (GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user)) {
        s.cpu_ms = filetime_to_ms(kernel) + filetime_to_ms(user);
    }
    return s;
}
#else
ProcSample sample_process() { return {}; }
#endif

struct Monitor {
    std::atomic<bool> stop{false};
    std::thread thread;
    std::mutex mutex;
    ProcSample peak{};

    void start() {
        stop.store(false, std::memory_order_relaxed);
        peak = sample_process();
        thread = std::thread([this] {
            while (!stop.load(std::memory_order_relaxed)) {
                const ProcSample s = sample_process();
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    peak.threads = std::max(peak.threads, s.threads);
                    peak.ws_kb = std::max(peak.ws_kb, s.ws_kb);
                    peak.private_kb = std::max(peak.private_kb, s.private_kb);
                    peak.cpu_ms = std::max(peak.cpu_ms, s.cpu_ms);
                    peak.ws_process_peak_kb = std::max(peak.ws_process_peak_kb, s.ws_process_peak_kb);
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        });
    }

    ProcSample finish() {
        stop.store(true, std::memory_order_relaxed);
        if (thread.joinable()) thread.join();
        ProcSample s = sample_process();
        std::lock_guard<std::mutex> lock(mutex);
        peak.threads = std::max(peak.threads, s.threads);
        peak.ws_kb = std::max(peak.ws_kb, s.ws_kb);
        peak.private_kb = std::max(peak.private_kb, s.private_kb);
        peak.cpu_ms = std::max(peak.cpu_ms, s.cpu_ms);
        peak.ws_process_peak_kb = std::max(peak.ws_process_peak_kb, s.ws_process_peak_kb);
        return peak;
    }
};

struct BenchCb {
    Clock::time_point start{};
    int callbacks = 0;
    long long first_cb_ms = -1;
    long long last_cb_ms = -1;
    std::size_t last_total = 0;
    std::size_t last_children = 0;
    bool invalid = false;
};

void bench_on_progress(void* p, std::size_t t, st_info* l, std::size_t s) {
    auto* cb = static_cast<BenchCb*>(p);
    if (cb == nullptr) return;
    const long long ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - cb->start).count();
    ++cb->callbacks;
    if (cb->callbacks == 1) cb->first_cb_ms = ms;
    cb->last_cb_ms = ms;
    if (t < cb->last_total) cb->invalid = true;
    cb->last_total = t;
    cb->last_children = s;
    if (s > 0 && l == nullptr) cb->invalid = true;
}

struct Scenario {
    std::string name;
    std::string kind;  // "time" or "limit"
    std::size_t limit = kUnlimited;
    std::size_t timeout = 0;
    int repeats = 1;
};

struct Row {
    std::string scenario;
    std::string kind;
    std::string position;
    std::size_t limit = kUnlimited;
    std::size_t timeout = 0;
    int repeat = 0;
    long long wall_ms = 0;
    int callbacks = 0;
    long long cb_first_ms = -1;
    long long cb_last_ms = -1;
    std::size_t rollouts = 0;
    std::size_t returned_visits = 0;
    unsigned best_x = 0;
    unsigned best_y = 0;
    double rollouts_per_s = 0.0;
    unsigned threads_before = 0;
    unsigned threads_peak_raw = 0;
    unsigned threads_peak_search = 0;
    unsigned threads_after = 0;
    unsigned long long ws_before_kb = 0;
    unsigned long long ws_peak_kb = 0;
    unsigned long long ws_after_kb = 0;
    unsigned long long private_peak_kb = 0;
    unsigned long long ws_process_peak_kb = 0;
    unsigned long long cpu_ms = 0;
    double cpu_percent = 0.0;
    bool invalid = false;
};

struct Summary {
    std::string scenario;
    std::string kind;
    std::size_t limit = kUnlimited;
    std::size_t timeout = 0;
    int repeats = 0;
    double wall_med = 0, wall_min = 0, wall_max = 0;
    double rollouts_med = 0, rollouts_min = 0, rollouts_max = 0;
    double rps_med = 0, rps_min = 0, rps_max = 0;
    unsigned threads_peak_search = 0;
    unsigned long long ws_peak_max = 0;
    unsigned long long private_peak_max = 0;
    double cpu_percent_med = 0;
    double callbacks_med = 0;
};

double median(std::vector<double> v) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    const std::size_t n = v.size();
    return (n % 2 == 1) ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0;
}

std::string json_escape(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 8);
    for (const char c : in) {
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

std::string num_or_unlimited(std::size_t v) {
    return v == kUnlimited ? "unlimited" : std::to_string(v);
}

std::string utc_now() {
    const std::time_t now = std::time(nullptr);
    std::tm tmv{};
#ifdef _WIN32
    gmtime_s(&tmv, &now);
#else
    gmtime_r(&now, &tmv);
#endif
    char buf[32]{};
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tmv);
    return buf;
}

std::vector<std::size_t> parse_list(const char* text) {
    std::vector<std::size_t> out;
    std::string s = text;
    std::size_t pos = 0;
    while (pos <= s.size()) {
        const std::size_t comma = s.find(',', pos);
        const std::string item = s.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
        if (!item.empty()) out.push_back(static_cast<std::size_t>(std::strtoull(item.c_str(), nullptr, 10)));
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return out;
}

Row run_once(const Scenario& sc, const std::string& position, int repeat) {
    Row row;
    row.scenario = sc.name;
    row.kind = sc.kind;
    row.position = position;
    row.limit = sc.limit;
    row.timeout = sc.timeout;
    row.repeat = repeat;

    five_start_game();

    const ProcSample before = sample_process();
    row.threads_before = before.threads;
    row.ws_before_kb = before.ws_kb;

    Monitor mon;
    mon.start();

    BenchCb cb;
    cb.start = Clock::now();
    five_prepare(&bench_on_progress, sc.limit, sc.timeout, &cb);
    unsigned x = position == "center" ? 7u : kNoMove;
    unsigned y = position == "center" ? 7u : kNoMove;
    const auto t0 = Clock::now();
    row.returned_visits = five_calc_next(&x, &y);
    const auto t1 = Clock::now();
    const ProcSample peak = mon.finish();
    const ProcSample after = sample_process();

    row.wall_ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
    row.callbacks = cb.callbacks;
    row.cb_first_ms = cb.first_cb_ms;
    row.cb_last_ms = cb.last_cb_ms;
    row.rollouts = cb.last_total;
    row.best_x = x;
    row.best_y = y;
    row.rollouts_per_s =
        row.wall_ms > 0 ? (static_cast<double>(row.rollouts) * 1000.0 / static_cast<double>(row.wall_ms)) : 0.0;
    row.invalid = cb.invalid;
    row.threads_peak_raw = peak.threads;
    row.threads_peak_search = peak.threads > 0 ? peak.threads - 1 : 0;  // minus harness sampler
    row.threads_after = after.threads;
    row.ws_peak_kb = peak.ws_kb;
    row.private_peak_kb = peak.private_kb;
    row.ws_after_kb = after.ws_kb;
    row.ws_process_peak_kb = after.ws_process_peak_kb;
    row.cpu_ms = after.cpu_ms >= before.cpu_ms ? after.cpu_ms - before.cpu_ms : 0;
    row.cpu_percent = row.wall_ms > 0 ? static_cast<double>(row.cpu_ms) * 100.0 / static_cast<double>(row.wall_ms) : 0.0;
    return row;
}

void usage(const char* argv0) {
    std::printf(
        "five_bench - P0 benchmark harness for the legacy five engine\n"
        "\n"
        "Usage: %s [options]\n"
        "  --position center|empty   center (default): player at (7,7), engine replies;\n"
        "                            empty: engine moves first on an empty board\n"
        "  --timeouts LIST           comma-separated timeout params (default 0,1,2,5);\n"
        "                            each runs timeout+1 loops (~timeout+1 seconds)\n"
        "  --limits LIST             comma-separated rollout limits (default 1000,10000,50000)\n"
        "  --repeats N               repeats per time scenario (default 3)\n"
        "  --only all|time|limit     run only one budget family (default all)\n"
        "  --include-31s             also run timeout=30 once (~31 s; the legacy UI setting)\n"
        "  --no-warmup               skip the 1 s warmup call\n"
        "  --json PATH               write all runs + summaries as JSON\n"
        "  --csv PATH                write all runs as CSV\n"
        "  --help                    show this help\n"
        "\n"
        "Notes: limit is a soft cap checked once per ~1 s loop; threads_peak_search\n"
        "excludes the single harness sampling thread; memory is sampled every 50 ms.\n",
        argv0);
}

}  // namespace

int main(int argc, char** argv) {
    std::string position = "center";
    std::vector<std::size_t> timeouts{0, 1, 2, 5};
    std::vector<std::size_t> limits{1000, 10000, 50000};
    int repeats = 3;
    std::string only = "all";
    bool include_31s = false;
    bool warmup = true;
    std::string json_path;
    std::string csv_path;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&]() -> const char* {
            if (i + 1 >= argc) {
                std::printf("missing value for %s\n", arg.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (arg == "--help" || arg == "-h") {
            usage(argv[0]);
            return 0;
        } else if (arg == "--position") {
            position = value();
            if (position != "center" && position != "empty") {
                std::printf("bad --position (center|empty)\n");
                return 2;
            }
        } else if (arg == "--timeouts") {
            timeouts = parse_list(value());
        } else if (arg == "--limits") {
            limits = parse_list(value());
        } else if (arg == "--repeats") {
            repeats = std::atoi(value());
            if (repeats < 1) {
                std::printf("--repeats must be >= 1\n");
                return 2;
            }
        } else if (arg == "--only") {
            only = value();
            if (only != "all" && only != "time" && only != "limit") {
                std::printf("bad --only (all|time|limit)\n");
                return 2;
            }
        } else if (arg == "--include-31s") {
            include_31s = true;
        } else if (arg == "--no-warmup") {
            warmup = false;
        } else if (arg == "--json") {
            json_path = value();
        } else if (arg == "--csv") {
            csv_path = value();
        } else {
            std::printf("unknown option: %s\n", arg.c_str());
            usage(argv[0]);
            return 2;
        }
    }

    std::vector<Scenario> scenarios;
    if (only != "limit") {
        for (const std::size_t t : timeouts) {
            Scenario sc;
            sc.name = "time-timeout" + std::to_string(t);
            sc.kind = "time";
            sc.limit = kUnlimited;
            sc.timeout = t;
            sc.repeats = repeats;
            scenarios.push_back(sc);
        }
        if (include_31s) {
            Scenario sc;
            sc.name = "time-timeout30-legacy-ui";
            sc.kind = "time";
            sc.limit = kUnlimited;
            sc.timeout = 30;
            sc.repeats = 1;
            scenarios.push_back(sc);
        }
    }
    if (only != "time") {
        for (const std::size_t l : limits) {
            Scenario sc;
            sc.name = "limit-" + std::to_string(l);
            sc.kind = "limit";
            sc.limit = l;
            sc.timeout = 100000;  // large: the rollout limit is the binding budget
            sc.repeats = repeats;
            scenarios.push_back(sc);
        }
    }

    const unsigned hw = std::thread::hardware_concurrency();
    std::printf("five_bench: position=%s hardware_concurrency=%u repeats=%d\n", position.c_str(), hw, repeats);
    std::printf("columns: scenario repeat wall_ms callbacks rollouts rollouts_per_s threads(before/peak_search/after) "
                "ws_peak_kb private_peak_kb cpu%%\n");

    if (warmup) {
        five_start_game();
        BenchCb cb;
        cb.start = Clock::now();
        five_prepare(&bench_on_progress, kUnlimited, 0, &cb);
        unsigned x = 7, y = 7;
        const auto t0 = Clock::now();
        const std::size_t v = five_calc_next(&x, &y);
        const long long ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
        std::printf("warmup: wall_ms=%lld callbacks=%d rollouts=%zu result=(%u,%u) visits=%zu\n",
                    ms, cb.callbacks, cb.last_total, x, y, v);
        std::fflush(stdout);
    }

    std::vector<Row> rows;
    for (const Scenario& sc : scenarios) {
        for (int r = 1; r <= sc.repeats; ++r) {
            Row row = run_once(sc, position, r);
            std::printf("%s #%d %lldms cb=%d rollouts=%zu %.1f/s thr=%u/%u/%u ws_peak=%lluKB priv_peak=%lluKB cpu=%.0f%%%s\n",
                        row.scenario.c_str(), r, row.wall_ms, row.callbacks, row.rollouts,
                        row.rollouts_per_s, row.threads_before, row.threads_peak_search,
                        row.threads_after, row.ws_peak_kb, row.private_peak_kb, row.cpu_percent,
                        row.invalid ? " INVALID" : "");
            std::fflush(stdout);
            rows.push_back(row);
        }
    }

    std::vector<Summary> summaries;
    for (const Scenario& sc : scenarios) {
        std::vector<const Row*> rs;
        for (const Row& row : rows) {
            if (row.scenario == sc.name) rs.push_back(&row);
        }
        if (rs.empty()) continue;
        Summary s;
        s.scenario = sc.name;
        s.kind = sc.kind;
        s.limit = sc.limit;
        s.timeout = sc.timeout;
        s.repeats = static_cast<int>(rs.size());
        std::vector<double> walls, rollouts, rps, cpus, cbs;
        for (const Row* r : rs) {
            walls.push_back(static_cast<double>(r->wall_ms));
            rollouts.push_back(static_cast<double>(r->rollouts));
            rps.push_back(r->rollouts_per_s);
            cpus.push_back(r->cpu_percent);
            cbs.push_back(static_cast<double>(r->callbacks));
            s.threads_peak_search = std::max(s.threads_peak_search, r->threads_peak_search);
            s.ws_peak_max = std::max(s.ws_peak_max, r->ws_peak_kb);
            s.private_peak_max = std::max(s.private_peak_max, r->private_peak_kb);
        }
        s.wall_med = median(walls);
        s.wall_min = *std::min_element(walls.begin(), walls.end());
        s.wall_max = *std::max_element(walls.begin(), walls.end());
        s.rollouts_med = median(rollouts);
        s.rollouts_min = *std::min_element(rollouts.begin(), rollouts.end());
        s.rollouts_max = *std::max_element(rollouts.begin(), rollouts.end());
        s.rps_med = median(rps);
        s.rps_min = *std::min_element(rps.begin(), rps.end());
        s.rps_max = *std::max_element(rps.begin(), rps.end());
        s.cpu_percent_med = median(cpus);
        s.callbacks_med = median(cbs);
        summaries.push_back(s);
    }

    std::printf("\nsummary (median of repeats; min/max and memory are in the JSON/CSV):\n");
    std::printf("%-28s %6s %14s %16s %20s %10s %10s %10s\n", "scenario", "reps", "wall_ms",
                "rollouts", "rollouts/s", "cb", "thr_search", "cpu%");
    for (const Summary& s : summaries) {
        std::printf("%-28s %6d %14.0f %16.0f %20.1f %10.1f %10u %10.0f\n",
                    s.scenario.c_str(), s.repeats, s.wall_med, s.rollouts_med, s.rps_med,
                    s.callbacks_med, s.threads_peak_search, s.cpu_percent_med);
    }

    if (!csv_path.empty()) {
        std::ofstream f(csv_path);
        if (!f) {
            std::printf("cannot write CSV: %s\n", csv_path.c_str());
            return 3;
        }
        f << "scenario,kind,position,limit,timeout_param,repeat,wall_ms,callbacks,cb_first_ms,cb_last_ms,"
             "rollouts,returned_visits,best_x,best_y,rollouts_per_s,threads_before,threads_peak_raw,"
             "threads_peak_search,threads_after,ws_before_kb,ws_peak_kb,ws_after_kb,private_peak_kb,"
             "ws_process_peak_kb,cpu_ms,cpu_percent,callback_invalid\n";
        for (const Row& r : rows) {
            f << r.scenario << ',' << r.kind << ',' << r.position << ','
              << num_or_unlimited(r.limit) << ',' << r.timeout << ',' << r.repeat << ','
              << r.wall_ms << ',' << r.callbacks << ',' << r.cb_first_ms << ',' << r.cb_last_ms << ','
              << r.rollouts << ',' << r.returned_visits << ',' << r.best_x << ',' << r.best_y << ','
              << r.rollouts_per_s << ',' << r.threads_before << ',' << r.threads_peak_raw << ','
              << r.threads_peak_search << ',' << r.threads_after << ',' << r.ws_before_kb << ','
              << r.ws_peak_kb << ',' << r.ws_after_kb << ',' << r.private_peak_kb << ','
              << r.ws_process_peak_kb << ',' << r.cpu_ms << ',' << r.cpu_percent << ','
              << (r.invalid ? 1 : 0) << '\n';
        }
    }

    if (!json_path.empty()) {
        std::ofstream f(json_path);
        if (!f) {
            std::printf("cannot write JSON: %s\n", json_path.c_str());
            return 3;
        }
        f << "{\n  \"meta\": {\n";
        f << "    \"tool\": \"five_bench\",\n";
        f << "    \"generated_utc\": \"" << utc_now() << "\",\n";
        f << "    \"position\": \"" << json_escape(position) << "\",\n";
        f << "    \"hardware_concurrency\": " << hw << ",\n";
        f << "    \"warmup\": " << (warmup ? "true" : "false") << ",\n";
        f << "    \"compiler\": \"";
#ifdef _MSC_VER
        f << "MSVC _" << _MSC_VER;
#else
        f << "non-MSVC";
#endif
        f << "\",\n";
        f << "    \"note\": \"threads_peak_search = threads_peak_raw - 1 (harness sampling thread); memory sampled every 50 ms; rollouts = last callback total; timeout=N means N+1 loops.\"\n";
        f << "  },\n  \"runs\": [\n";
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const Row& r = rows[i];
            f << "    {\"scenario\": \"" << json_escape(r.scenario) << "\", \"kind\": \"" << r.kind
              << "\", \"position\": \"" << r.position << "\", \"limit\": \""
              << num_or_unlimited(r.limit) << "\", \"timeout_param\": " << r.timeout
              << ", \"repeat\": " << r.repeat << ", \"wall_ms\": " << r.wall_ms
              << ", \"callbacks\": " << r.callbacks << ", \"cb_first_ms\": " << r.cb_first_ms
              << ", \"cb_last_ms\": " << r.cb_last_ms << ", \"rollouts\": " << r.rollouts
              << ", \"returned_visits\": " << r.returned_visits << ", \"best_x\": " << r.best_x
              << ", \"best_y\": " << r.best_y << ", \"rollouts_per_s\": " << r.rollouts_per_s
              << ", \"threads_before\": " << r.threads_before << ", \"threads_peak_raw\": " << r.threads_peak_raw
              << ", \"threads_peak_search\": " << r.threads_peak_search << ", \"threads_after\": " << r.threads_after
              << ", \"ws_before_kb\": " << r.ws_before_kb << ", \"ws_peak_kb\": " << r.ws_peak_kb
              << ", \"ws_after_kb\": " << r.ws_after_kb << ", \"private_peak_kb\": " << r.private_peak_kb
              << ", \"ws_process_peak_kb\": " << r.ws_process_peak_kb << ", \"cpu_ms\": " << r.cpu_ms
              << ", \"cpu_percent\": " << r.cpu_percent << ", \"callback_invalid\": "
              << (r.invalid ? "true" : "false") << "}" << (i + 1 < rows.size() ? "," : "") << "\n";
        }
        f << "  ],\n  \"summary\": [\n";
        for (std::size_t i = 0; i < summaries.size(); ++i) {
            const Summary& s = summaries[i];
            f << "    {\"scenario\": \"" << json_escape(s.scenario) << "\", \"kind\": \"" << s.kind
              << "\", \"limit\": \"" << num_or_unlimited(s.limit) << "\", \"timeout_param\": " << s.timeout
              << ", \"repeats\": " << s.repeats << ", \"wall_ms_median\": " << s.wall_med
              << ", \"wall_ms_min\": " << s.wall_min << ", \"wall_ms_max\": " << s.wall_max
              << ", \"rollouts_median\": " << s.rollouts_med << ", \"rollouts_min\": " << s.rollouts_min
              << ", \"rollouts_max\": " << s.rollouts_max << ", \"rollouts_per_s_median\": " << s.rps_med
              << ", \"rollouts_per_s_min\": " << s.rps_min << ", \"rollouts_per_s_max\": " << s.rps_max
              << ", \"threads_peak_search\": " << s.threads_peak_search
              << ", \"ws_peak_kb_max\": " << s.ws_peak_max << ", \"private_peak_kb_max\": " << s.private_peak_max
              << ", \"cpu_percent_median\": " << s.cpu_percent_med
              << ", \"callbacks_median\": " << s.callbacks_med << "}"
              << (i + 1 < summaries.size() ? "," : "") << "\n";
        }
        f << "  ]\n}\n";
        if (!f) {
            std::printf("failed while writing JSON: %s\n", json_path.c_str());
            return 3;
        }
        std::printf("wrote JSON: %s\n", json_path.c_str());
    }
    if (!csv_path.empty()) {
        std::printf("wrote CSV: %s\n", csv_path.c_str());
    }

    bool any_invalid = false;
    for (const Row& r : rows) any_invalid = any_invalid || r.invalid;
    return any_invalid ? 1 : 0;
}
