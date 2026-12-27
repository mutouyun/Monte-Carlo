// P1 golden rule cases + fixed Zobrist hash vectors (ctest: rules.golden_cases).
#include <cstdint>
#include <string>
#include <vector>

#include "five/core/position.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "golden_vectors.hpp"
#include "support/test_harness.hpp"
#include "support/test_util.hpp"

using namespace five::core;
using five_test::check;

namespace {

std::uint64_t parse_hex(const char* text) {
    std::uint64_t value = 0;
    for (const char* p = text; *p != '\0'; ++p) {
        value <<= 4;
        if (*p >= '0' && *p <= '9') value |= static_cast<std::uint64_t>(*p - '0');
        else if (*p >= 'a' && *p <= 'f') value |= static_cast<std::uint64_t>(*p - 'a' + 10);
    }
    return value;
}

std::string status_of(const TerminalState& t) {
    switch (t.status) {
    case GameStatus::Win: return "win";
    case GameStatus::Draw: return "draw";
    default: return "ongoing";
    }
}

void run_case(const five_test::golden::RuleCase& golden) {
    RuleConfig config;
    config.overline_win = golden.overline_win;
    auto rules_result = RuleRegistry::builtin().create_ruleset("freestyle-gomoku", 1, config);
    check(rules_result.is_ok(), std::string(golden.id) + ": create ruleset");
    if (rules_result.is_err()) return;
    const RuleSet& rules = *rules_result.value();
    Position position = rules.initial_position();
    bool moves_ok = true;
    bool premature_terminal = false;
    for (std::size_t i = 0; i < golden.moves.size(); ++i) {
        auto next = rules.apply(position, Move{golden.moves[i]});
        if (next.is_err()) {
            moves_ok = false;
            break;
        }
        position = next.value();
        if (i + 1 < golden.moves.size() && rules.terminal(position).is_terminal()) {
            premature_terminal = true;
        }
    }
    check(moves_ok, std::string(golden.id) + ": all moves accepted");
    check(!premature_terminal, std::string(golden.id) + ": no terminal before the final move");
    const TerminalState terminal = rules.terminal(position);
    const std::string winner =
        terminal.winner.has_value() ? (terminal.status == GameStatus::Win ? to_string(*terminal.winner) : "") : "";
    const std::string actual_hash = position.to_json().substr(
        position.to_json().find("\"position_hash\":\"") + 17, 16);
    std::printf("    golden=%-28s status=%-7s expected_hash=%s actual_hash=%s\n", golden.id, status_of(terminal).c_str(),
                golden.position_hash, actual_hash.c_str());
    check(status_of(terminal) == golden.status, std::string(golden.id) + ": status");
    check(winner == golden.winner, std::string(golden.id) + ": winner");
    check(std::string(to_string(terminal.reason)) == golden.reason, std::string(golden.id) + ": reason");
    check(actual_hash == golden.position_hash, std::string(golden.id) + ": pinned Zobrist hash (hash_version=1)");
    check(parse_hex(actual_hash.c_str()) == compute_position_hash(position), std::string(golden.id) + ": cached == recomputed hash");
    check(rules.position_hash(position) == position.position_hash(), std::string(golden.id) + ": RuleSet::position_hash");
    auto round = Position::from_json(position.to_json());
    check(round.is_ok() && round.value() == position && round.value().position_hash() == position.position_hash(),
          std::string(golden.id) + ": Position JSON round-trip with hash");
    if (round.is_ok()) {
        check(round.value().to_json() == position.to_json(), std::string(golden.id) + ": canonical Position JSON stable");
    }
}

}  // namespace

int main() {
    std::printf("five_core_golden_test hash_version=%u api_version=%u\n", five::kHashVersion, five::kCoreApiVersion);
    check(five::kHashVersion == 1, "hash_version is pinned at 1 for these vectors");
    for (const auto& golden : five_test::golden::rule_cases()) run_case(golden);
    return five_test::summary("five_core_golden_test");
}
