// P1 rules/self-play/encoding CLI for five_core.
//
// Commands:
//   version
//   rules list
//   rules describe <rule_id> [--version N]
//   rules validate --rule-id <id> [--version N] [--config JSON | --config-file PATH]
//   selfplay --games N --seed S [--rule-id id] [--rule-version N] [--config JSON | --config-file PATH] [--json PATH]
//   encoding --moves <idx,idx,...>
//
// Exit code 0 on success, 1 on rule/invariant failure, 2 on bad usage.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "five/core/encoding.hpp"
#include "five/core/game.hpp"
#include "five/core/position.hpp"
#include "five/core/rule_config.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "five/core/sha256.hpp"
#include "five/version.hpp"

namespace {

using namespace five::core;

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

void print_error(const RuleError& error) {
    std::cerr << "error: " << error.code << ": " << error.message;
    if (!error.field.empty()) std::cerr << " [field=" << error.field << "]";
    std::cerr << "\n";
}

bool read_file(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    out = buffer.str();
    return true;
}

bool parse_u32(const char* text, std::uint32_t& out) {
    if (text == nullptr || *text == '\0') return false;
    std::size_t used = 0;
    try {
        const std::string s(text);
        const unsigned long v = std::stoul(s, &used, 10);
        if (used != s.size() || v > 0xFFFFFFFFul) return false;
        out = static_cast<std::uint32_t>(v);
        return true;
    } catch (...) {
        return false;
    }
}

bool parse_u64(const char* text, std::uint64_t& out) {
    if (text == nullptr || *text == '\0') return false;
    std::size_t used = 0;
    try {
        const std::string s(text);
        const unsigned long long v = std::stoull(s, &used, 10);
        if (used != s.size()) return false;
        out = static_cast<std::uint64_t>(v);
        return true;
    } catch (...) {
        return false;
    }
}

struct GlobalArgs {
    std::string rule_id = "freestyle-gomoku";
    std::uint32_t rule_version = 1;
    bool has_version = false;
    std::string config_json = "{}";
    std::string json_path;
};

int cmd_version() {
    std::cout << "five_core api_version=" << five::kCoreApiVersion
              << " search_api_version=" << five::kSearchApiVersion
              << " hash_version=" << five::kHashVersion
              << " rule_config_schema_version=" << five::kRuleConfigSchemaVersion
              << " input_encoding_version=" << five::kInputEncodingVersion
              << " game_spec_schema_version=" << five::kGameSpecSchemaVersion
              << " game_record_schema_version=" << five::kGameRecordSchemaVersion << "\n";
    return 0;
}

int cmd_rules_list() {
    const auto plugins = RuleRegistry::builtin().list();
    std::cout << "rule_id\trule_version\tdisplay_name\tboard_size\twin_length\toverlines\tsymmetry\tdefault_config_hash\n";
    for (const auto& plugin : plugins) {
        std::cout << plugin.rule_id << '\t' << plugin.rule_version << '\t' << plugin.display_name << '\t'
                  << plugin.capabilities.min_board_size << ".." << plugin.capabilities.max_board_size << '\t'
                  << plugin.capabilities.min_win_length << ".." << plugin.capabilities.max_win_length << '\t'
                  << (plugin.capabilities.configurable_overline_win ? "configurable" : "fixed") << '\t'
                  << plugin.capabilities.symmetry_group << '\t' << plugin.default_config_hash << "\n";
    }
    return 0;
}

const RulePlugin* find_plugin(const GlobalArgs& args, std::uint32_t& version_out) {
    const RuleRegistry& registry = RuleRegistry::builtin();
    std::vector<std::uint32_t> versions;
    for (const auto& info : registry.list()) {
        if (info.rule_id == args.rule_id) versions.push_back(info.rule_version);
    }
    if (versions.empty()) {
        print_error(make_rule_error(rule_error_code::kRuleNotFound,
                                    "rule " + args.rule_id + " is not registered"));
        return nullptr;
    }
    std::uint32_t version = args.rule_version;
    if (!args.has_version) {
        version = *std::max_element(versions.begin(), versions.end());
    }
    const RulePlugin* plugin = registry.find(args.rule_id, version);
    if (plugin == nullptr) {
        print_error(make_rule_error(rule_error_code::kRuleVersionUnsupported,
                                    "rule " + args.rule_id + " version " + std::to_string(version) +
                                        " is not registered"));
        return nullptr;
    }
    version_out = version;
    return plugin;
}

int cmd_rules_describe(const GlobalArgs& args) {
    std::uint32_t version = 0;
    const RulePlugin* plugin = find_plugin(args, version);
    if (plugin == nullptr) return 1;
    const RulePluginInfo info = plugin->info();
    std::cout << "rule_id=" << info.rule_id << "\n"
              << "rule_version=" << info.rule_version << "\n"
              << "display_name=" << info.display_name << "\n"
              << "description=" << info.description << "\n"
              << "config_schema_version=" << info.config_schema_version << "\n"
              << "api_version=" << info.api_version << "\n"
              << "default_config=" << info.default_config.canonical_json() << "\n"
              << "default_config_hash=" << info.default_config_hash << "\n"
              << "capabilities: board_size=" << info.capabilities.min_board_size << ".."
              << info.capabilities.max_board_size << " win_length=" << info.capabilities.min_win_length
              << ".." << info.capabilities.max_win_length
              << " overline_win_configurable=" << (info.capabilities.configurable_overline_win ? "true" : "false")
              << " forbidden=" << (info.capabilities.has_forbidden ? "true" : "false")
              << " opening=" << (info.capabilities.has_opening ? "true" : "false")
              << " draw=" << (info.capabilities.supports_draw ? "true" : "false")
              << " symmetry_group=" << info.capabilities.symmetry_group
              << " action_kind=" << info.capabilities.action_kind << "\n";
    return 0;
}

int cmd_rules_validate(const GlobalArgs& args) {
    std::uint32_t version = 0;
    const RulePlugin* plugin = find_plugin(args, version);
    if (plugin == nullptr) return 1;
    auto parsed = RuleConfig::from_json(args.config_json);
    if (parsed.is_err()) {
        print_error(parsed.error());
        return 1;
    }
    auto validated = plugin->validate_config(parsed.value());
    if (validated.is_err()) {
        print_error(validated.error());
        return 1;
    }
    auto rules = plugin->create(validated.value());
    if (rules.is_err()) {
        print_error(rules.error());
        return 1;
    }
    const RuleInfo info = rules.value()->info();
    std::cout << "effective_config=" << info.config.canonical_json() << "\n"
              << "config_hash=" << info.config_hash << "\n"
              << "config_hash_alg=" << info.config_hash_alg << "\n"
              << "rule_id=" << info.rule_id << "\n"
              << "rule_version=" << info.rule_version << "\n"
              << "hash_version=" << info.hash_version << "\n"
              << "ok\n";
    return 0;
}

int cmd_selfplay(const GlobalArgs& args, int games, std::uint64_t master_seed) {
    std::uint32_t version = 0;
    const RulePlugin* plugin = find_plugin(args, version);
    if (plugin == nullptr) return 1;
    auto parsed = RuleConfig::from_json(args.config_json);
    if (parsed.is_err()) {
        print_error(parsed.error());
        return 1;
    }
    auto validated = plugin->validate_config(parsed.value());
    if (validated.is_err()) {
        print_error(validated.error());
        return 1;
    }
    auto rules_result = plugin->create(validated.value());
    if (rules_result.is_err()) {
        print_error(rules_result.error());
        return 1;
    }
    const RuleSet& rules = *rules_result.value();
    const RuleInfo info = rules.info();
    const BoardGeometry geometry = rules.geometry();

    std::uint64_t black_wins = 0, white_wins = 0, draws = 0, total_plies = 0;
    std::uint64_t min_plies = UINT64_MAX, max_plies = 0, illegal = 0;
    bool ok = true;
    auto fail = [&](const std::string& message) {
        ok = false;
        ++illegal;
        std::cerr << "[FAIL] " << message << "\n";
    };

    for (int game_index = 0; game_index < games && ok; ++game_index) {
        Rng rng(static_cast<std::uint64_t>(master_seed) ^
                (static_cast<std::uint64_t>(game_index) * 0x9E3779B97F4A7C15ULL));
        Game game(rules);
        std::uint32_t steps = 0;
        while (!game.terminal().is_terminal()) {
            auto legal = rules.legal_moves(game.position());
            if (legal.is_err()) {
                fail("legal_moves error: " + legal.error().message);
                break;
            }
            if (legal.value().empty()) {
                fail("non-terminal position with no legal moves");
                break;
            }
            const Move move = legal.value()[rng.next() % legal.value().size()];
            const Position before = game.position();
            const TerminalState before_terminal = game.terminal();
            auto applied = game.play(move);
            if (applied.is_err()) {
                fail("random legal move rejected: " + applied.error().code + ": " + applied.error().message);
                break;
            }
            const Position& after = game.position();
            if (after.move_count() != before.move_count() + 1) fail("move_count did not increment by 1");
            if (after.side_to_move() == before.side_to_move()) fail("side_to_move did not toggle");
            if (!after.last_move().has_value() || *after.last_move() != move) fail("last_move not updated");
            if (!after.last_move().has_value() || after.stone_at(move.index) == Stone::Empty) {
                fail("placed stone missing at move index");
            }
            if (compute_position_hash(after) != after.position_hash()) fail("incremental hash != full recompute");
            if (before_terminal.is_terminal()) fail("played a move after a terminal position");
            // Undo/hash restore on the first move of every game (property test does it for every move).
            if (steps == 0) {
                auto undone = game.undo();
                if (undone.is_err() || undone.value() != before ||
                    undone.value().position_hash() != before.position_hash()) {
                    fail("undo did not restore the exact previous Position/hash");
                    break;
                }
                auto replayed = game.play(move);
                if (replayed.is_err() || replayed.value() != after ||
                    replayed.value().position_hash() != after.position_hash()) {
                    fail("replaying the same move after undo produced a different Position/hash");
                    break;
                }
            }
            if (++steps > geometry.action_space_size()) {
                fail("game exceeded the number of board cells");
                break;
            }
        }
        if (!ok) break;
        const TerminalState terminal = game.terminal();
        auto legal = rules.legal_moves(game.position());
        if (legal.is_err() || !legal.value().empty()) fail("terminal position must have no legal moves");
        if (terminal.is_terminal()) {
            if (game.position().move_count() != game.moves().size()) fail("move_count != moves().size()");
            if (terminal.status == GameStatus::Win) {
                if (!terminal.winner.has_value()) {
                    fail("win without winner");
                } else {
                    const Move last = game.moves().back();
                    if (player_of(game.position().stone_at(last.index)) != *terminal.winner) {
                        fail("winner is not the player who made the last move");
                    }
                    if (*terminal.winner == Player::Black) ++black_wins;
                    else ++white_wins;
                }
                if (terminal.reason != TerminalReason::Five) fail("win reason is not Five");
            } else if (terminal.status == GameStatus::Draw) {
                ++draws;
                if (terminal.reason != TerminalReason::DrawFullBoard) fail("draw reason is not DrawFullBoard");
                if (game.position().move_count() != geometry.action_space_size()) {
                    fail("draw occurred before the board was full");
                }
                if (terminal.winner.has_value()) fail("draw must not have a winner");
            }
            // Applying any move after the end must be rejected with game_over.
            auto after_end = rules.apply(game.position(), Move{0});
            if (after_end.is_err()) {
                if (after_end.error().code != rule_error_code::kGameOver) {
                    fail("post-terminal apply error code is not game_over");
                }
            } else {
                fail("apply after terminal unexpectedly succeeded");
            }
        }
        const std::uint64_t plies = game.moves().size();
        total_plies += plies;
        min_plies = std::min(min_plies, plies);
        max_plies = std::max(max_plies, plies);
    }
    if (games == 0) {
        min_plies = 0;
        max_plies = 0;
    }
    const double avg_plies = games > 0 ? static_cast<double>(total_plies) / games : 0.0;
    std::cout << "selfplay rule_id=" << info.rule_id << " rule_version=" << info.rule_version
              << " config_hash=" << info.config_hash << " seed=" << master_seed << " games=" << games
              << " black_wins=" << black_wins << " white_wins=" << white_wins << " draws=" << draws
              << " total_plies=" << total_plies << " min_plies=" << min_plies << " max_plies=" << max_plies
              << " avg_plies=" << avg_plies << " illegal=" << illegal << "\n";
    if (!args.json_path.empty()) {
        std::ofstream out(args.json_path);
        if (!out) {
            std::cerr << "cannot write " << args.json_path << "\n";
            return 1;
        }
        out << "{\"seed\":" << master_seed << ",\"games\":" << games
            << ",\"black_wins\":" << black_wins << ",\"white_wins\":" << white_wins
            << ",\"draws\":" << draws << ",\"total_plies\":" << total_plies
            << ",\"min_plies\":" << min_plies << ",\"max_plies\":" << max_plies
            << ",\"avg_plies\":" << avg_plies << ",\"rule_id\":\"" << info.rule_id
            << "\",\"rule_version\":" << info.rule_version << ",\"config_hash\":\"" << info.config_hash
            << "\",\"hash_version\":" << info.hash_version
            << ",\"input_encoding_version\":" << five::kInputEncodingVersion
            << ",\"illegal\":" << illegal << "}\n";
    }
    std::cout << (ok ? "SELFPLAY PASS\n" : "SELFPLAY FAIL\n");
    return ok ? 0 : 1;
}

int cmd_encoding(const std::string& moves_csv) {
    auto rules_result = RuleRegistry::builtin().create_ruleset("freestyle-gomoku", 1, RuleConfig{});
    if (rules_result.is_err()) {
        print_error(rules_result.error());
        return 1;
    }
    const RuleSet& rules = *rules_result.value();
    Position position = rules.initial_position();
    std::vector<std::uint32_t> indices;
    if (!moves_csv.empty()) {
        std::stringstream ss(moves_csv);
        std::string item;
        while (std::getline(ss, item, ',')) {
            if (item.empty()) continue;
            std::uint32_t idx = 0;
            if (!parse_u32(item.c_str(), idx)) {
                std::cerr << "bad move index: " << item << "\n";
                return 2;
            }
            auto applied = rules.apply(position, Move{idx});
            if (applied.is_err()) {
                print_error(applied.error());
                return 1;
            }
            position = applied.value();
            indices.push_back(idx);
        }
    }
    auto features = encode_features_v1(position);
    if (features.is_err()) {
        print_error(features.error());
        return 1;
    }
    const std::string digest = sha256_hex(features.value().data(), features.value().size() * sizeof(float));
    std::cout << "input_encoding_version=" << five::kInputEncodingVersion
              << " action_space_size=" << kEncodingV1ActionSpace << " planes=" << kEncodingV1Planes
              << " shape=[4,15,15] dtype=float32 little_endian_sha256=" << digest << "\n";
    std::cout << "{\"encoding_version\":" << five::kInputEncodingVersion
              << ",\"action_space_size\":" << kEncodingV1ActionSpace << ",\"moves\":[";
    for (std::size_t i = 0; i < indices.size(); ++i) {
        if (i != 0) std::cout << ',';
        std::cout << indices[i];
    }
    std::cout << "],\"features_sha256\":\"" << digest << "\"}\n";
    return 0;
}

void usage(const char* argv0) {
    std::cout << "five_core_cli - P1 five_core rules/selfplay/encoding CLI\n"
              << "usage:\n"
              << "  " << argv0 << " version\n"
              << "  " << argv0 << " rules list\n"
              << "  " << argv0 << " rules describe <rule_id> [--version N]\n"
              << "  " << argv0 << " rules validate --rule-id <id> [--version N] [--config JSON | --config-file PATH]\n"
              << "  " << argv0 << " selfplay --games N --seed S [--rule-id id] [--rule-version N] [--config JSON | --config-file PATH] [--json PATH]\n"
              << "  " << argv0 << " encoding --moves <idx,idx,...>\n";
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        usage(argv[0]);
        return 2;
    }
    try {
        const std::string command = argv[1];
        if (command == "--help" || command == "-h" || command == "help") {
            usage(argv[0]);
            return 0;
        }
        if (command == "version") return cmd_version();
        if (command == "encoding") {
            std::string moves_csv;
            for (int i = 2; i < argc; ++i) {
                const std::string arg = argv[i];
                if (arg == "--moves" && i + 1 < argc) moves_csv = argv[++i];
                else {
                    std::cerr << "unknown/incomplete option: " << arg << "\n";
                    return 2;
                }
            }
            return cmd_encoding(moves_csv);
        }
        if (command == "rules") {
            if (argc < 3) {
                usage(argv[0]);
                return 2;
            }
            const std::string sub = argv[2];
            if (sub == "list") return cmd_rules_list();
            GlobalArgs args;
            if (sub == "describe") {
                if (argc >= 4 && argv[3][0] != '-') args.rule_id = argv[3];
                else {
                    std::cerr << "rules describe requires <rule_id>\n";
                    return 2;
                }
                for (int i = 4; i < argc; ++i) {
                    const std::string arg = argv[i];
                    if (arg == "--version" && i + 1 < argc) {
                        if (!parse_u32(argv[++i], args.rule_version)) return 2;
                        args.has_version = true;
                    } else {
                        std::cerr << "unknown option: " << arg << "\n";
                        return 2;
                    }
                }
                return cmd_rules_describe(args);
            }
            if (sub == "validate") {
                for (int i = 3; i < argc; ++i) {
                    const std::string arg = argv[i];
                    if (arg == "--rule-id" && i + 1 < argc) {
                        args.rule_id = argv[++i];
                    } else if (arg == "--version" && i + 1 < argc) {
                        if (!parse_u32(argv[++i], args.rule_version)) return 2;
                        args.has_version = true;
                    } else if (arg == "--config" && i + 1 < argc) {
                        args.config_json = argv[++i];
                    } else if (arg == "--config-file" && i + 1 < argc) {
                        if (!read_file(argv[++i], args.config_json)) {
                            std::cerr << "cannot read config file\n";
                            return 2;
                        }
                    } else {
                        std::cerr << "unknown/incomplete option: " << arg << "\n";
                        return 2;
                    }
                }
                return cmd_rules_validate(args);
            }
            std::cerr << "unknown rules subcommand: " << sub << "\n";
            return 2;
        }
        if (command == "selfplay") {
            GlobalArgs args;
            int games = 100;
            std::uint64_t seed = 1;
            for (int i = 2; i < argc; ++i) {
                const std::string arg = argv[i];
                if (arg == "--games" && i + 1 < argc) {
                    std::uint32_t value = 0;
                    if (!parse_u32(argv[++i], value)) return 2;
                    games = static_cast<int>(value);
                } else if (arg == "--seed" && i + 1 < argc) {
                    if (!parse_u64(argv[++i], seed)) return 2;
                } else if (arg == "--rule-id" && i + 1 < argc) {
                    args.rule_id = argv[++i];
                } else if (arg == "--rule-version" && i + 1 < argc) {
                    if (!parse_u32(argv[++i], args.rule_version)) return 2;
                    args.has_version = true;
                } else if (arg == "--config" && i + 1 < argc) {
                    args.config_json = argv[++i];
                } else if (arg == "--config-file" && i + 1 < argc) {
                    if (!read_file(argv[++i], args.config_json)) {
                        std::cerr << "cannot read config file\n";
                        return 2;
                    }
                } else if (arg == "--json" && i + 1 < argc) {
                    args.json_path = argv[++i];
                } else {
                    std::cerr << "unknown/incomplete option: " << arg << "\n";
                    return 2;
                }
            }
            return cmd_selfplay(args, games, seed);
        }
        std::cerr << "unknown command: " << command << "\n";
        usage(argv[0]);
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "fatal: " << e.what() << "\n";
        return 1;
    }
}
