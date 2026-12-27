// P1 config / registry / version / GameSpec / GameRecord tests (ctest: rules.config).
#include <algorithm>
#include <cstdint>
#include <string>

#include "five/core/game.hpp"
#include "five/core/game_record.hpp"
#include "five/core/rule_config.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "five/core/sha256.hpp"
#include "support/test_harness.hpp"
#include "support/test_util.hpp"

using namespace five::core;
using five::Result;
using five_test::check;
using five_test::idx;

namespace {

const char* kDefaultCanonical =
    "{\"board_size\":15,\"draw\":\"full_board\",\"first_player\":\"black\",\"forbidden\":\"none\","
    "\"opening\":\"none\",\"overline_win\":false,\"schema_version\":1,\"win_length\":5}";
const char* kDefaultHash =
    "sha256-cjson-v1:cea0901168d5b27f10f501bb4391df663dd27224f473978bea52eb4d632d110e";
const char* kOverlineTrueHash =
    "sha256-cjson-v1:a931af14715f39abee631c3775c1f0cc202283401cb00074b8a6ea035a9f8cc6";

void test_sha256_vectors() {
    std::printf("== sha256 vectors ==\n");
    check(sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          "sha256(\"abc\") standard vector");
    check(sha256_hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
          "sha256(\"\") standard vector");
    check(sha256_cjson_v1(kDefaultCanonical) == kDefaultHash,
          "sha256-cjson-v1 prefix + canonical config bytes (pinned vector)");
}

void test_rule_config() {
    std::printf("== RuleConfig canonical JSON / hash / parsing ==\n");
    RuleConfig def;
    check(def.canonical_json() == kDefaultCanonical,
          "default canonical JSON: sorted keys, compact separators, defaults instantiated");
    check(def.config_hash() == kDefaultHash, "default config_hash pinned vector");
    check(def.canonical_json().find("four_terminal") == std::string::npos,
          "four_terminal is not part of canonical v1 config/hash");
    check(def.overline_win == false && def.schema_version == 1 && def.board_size == 15 &&
              def.win_length == 5 && def.first_player == "black" && def.draw == "full_board" &&
              def.forbidden == "none" && def.opening == "none",
          "default RuleConfig values (15x15, win=5, black first, full-board draw, no forbidden/opening)");

    auto parsed = RuleConfig::from_json("{}");
    check(parsed.is_ok() && parsed.value() == def && parsed.value().config_hash() == kDefaultHash,
          "omitted fields take defaults; hash equals explicit default");

    auto reordered = RuleConfig::from_json(
        "{\n  \"win_length\": 5, \"schema_version\": 1, \"overline_win\": false, \"board_size\": 15,\n"
        "  \"opening\": \"none\", \"first_player\": \"black\", \"forbidden\": \"none\", \"draw\": \"full_board\"\n}");
    check(reordered.is_ok() && reordered.value() == def && reordered.value().config_hash() == kDefaultHash,
          "different key order / whitespace / explicit defaults -> same canonical JSON + hash");

    auto overline = RuleConfig::from_json("{\"overline_win\":true}");
    check(overline.is_ok() && overline.value().overline_win && overline.value().config_hash() == kOverlineTrueHash &&
              overline.value().config_hash() != kDefaultHash,
          "changing overline_win=true changes config_hash (pinned vector)");

    auto unknown = RuleConfig::from_json("{\"four_terminal\":true}");
    check(unknown.is_err() && unknown.error().code == rule_error_code::kUnknownField &&
              unknown.error().field == "four_terminal",
          "four_terminal rejected as unknown RuleConfig field");
    auto unknown2 = RuleConfig::from_json("{\"bogus\":1}");
    check(unknown2.is_err() && unknown2.error().code == rule_error_code::kUnknownField,
          "unknown RuleConfig field rejected");
    auto bad_size = RuleConfig::from_json("{\"board_size\":20}");
    check(bad_size.is_err() && bad_size.error().code == rule_error_code::kInvalidConfigValue &&
              bad_size.error().field == "board_size",
          "board_size=20 rejected at schema level (geometry range is 5..19)");
    auto schema_14 = RuleConfig::from_json("{\"board_size\":14}");
    check(schema_14.is_ok() && schema_14.value().board_size == 14,
          "RuleConfig schema accepts board_size=14 (semantic support is decided by the rule plugin)");
    auto bad_type = RuleConfig::from_json("{\"board_size\":\"15\"}");
    check(bad_type.is_err() && bad_type.error().code == rule_error_code::kInvalidConfigValue,
          "wrong JSON type rejected");
    auto bad_win = RuleConfig::from_json("{\"win_length\":16}");
    check(bad_win.is_err() && bad_win.error().code == rule_error_code::kInvalidConfigValue &&
              bad_win.error().field == "win_length",
          "win_length > board_size rejected at schema level");
    auto bad_schema = RuleConfig::from_json("{\"schema_version\":2}");
    check(bad_schema.is_err() && bad_schema.error().code == rule_error_code::kInvalidConfigValue &&
              bad_schema.error().field == "schema_version",
          "unsupported config schema_version rejected");
    auto malformed = RuleConfig::from_json("{bad");
    check(malformed.is_err() && malformed.error().code == rule_error_code::kInvalidJson,
          "malformed JSON -> invalid_json");
    auto not_object = RuleConfig::from_json("[]");
    check(not_object.is_err() && not_object.error().code == rule_error_code::kInvalidJson,
          "non-object JSON rejected");
}

void test_registry_and_plugin() {
    std::printf("== RuleRegistry / RulePlugin metadata / errors ==\n");
    RuleRegistry& registry = RuleRegistry::builtin();
    const auto plugins = registry.list();
    bool has_builtin = false;
    for (const auto& info : plugins) {
        if (info.rule_id == "freestyle-gomoku" && info.rule_version == 1) {
            has_builtin = true;
            check(info.display_name == "Freestyle Gomoku", "builtin plugin display_name");
            check(info.capabilities.min_board_size == 15 && info.capabilities.max_board_size == 15 &&
                      info.capabilities.min_win_length == 5 && info.capabilities.max_win_length == 5,
                  "builtin capabilities: board 15, win_length 5");
            check(info.capabilities.configurable_overline_win && !info.capabilities.has_forbidden &&
                      !info.capabilities.has_opening && info.capabilities.supports_draw,
                  "builtin capabilities: overline configurable, no forbidden/opening, draws supported");
            check(info.capabilities.symmetry_group == "D4" && info.capabilities.action_kind == "place_stone",
                  "builtin capabilities: D4 symmetry, place_stone action kind");
            check(info.default_config == RuleConfig{} && info.default_config_hash == kDefaultHash,
                  "builtin default_config + default_config_hash");
        }
    }
    check(has_builtin, "registry lists freestyle-gomoku v1");
    const RulePlugin* plugin = registry.find("freestyle-gomoku", 1);
    check(plugin != nullptr, "registry.find(freestyle-gomoku, 1)");
    check(registry.find("freestyle-gomoku", 2) == nullptr, "registry.find unknown version returns null");
    check(registry.has_rule("freestyle-gomoku") && !registry.has_rule("nope"), "RuleRegistry::has_rule");

    check(plugin != nullptr && plugin->validate_config(RuleConfig{}).is_ok(), "plugin validate default config");
    RuleConfig legacy;
    legacy.four_terminal = true;
    auto legacy_result = plugin != nullptr ? plugin->validate_config(legacy)
                                           : Result<RuleConfig, RuleError>::err(RuleError{"test", "", ""});
    check(legacy_result.is_err() && legacy_result.error().code == rule_error_code::kUnsupportedRuleFeature &&
              legacy_result.error().field == "four_terminal",
          "four_terminal=true rejected by freestyle v1 (legacy-only)");
    RuleConfig big;
    big.board_size = 19;
    auto big_result = plugin != nullptr ? plugin->validate_config(big)
                                        : Result<RuleConfig, RuleError>::err(RuleError{"test", "", "board_size"});
    check(big_result.is_err() && big_result.error().code == rule_error_code::kInvalidConfigValue &&
              big_result.error().field == "board_size",
          "freestyle v1 rejects board_size=19 (reserved for future rule plugins)");
    RuleConfig bad_forbidden;
    bad_forbidden.forbidden = "renju-black";
    auto forbidden_result = plugin != nullptr ? plugin->validate_config(bad_forbidden)
                                              : Result<RuleConfig, RuleError>::err(RuleError{"test", "", "forbidden"});
    check(forbidden_result.is_err() && forbidden_result.error().field == "forbidden",
          "freestyle v1 rejects forbidden != none");
    RuleConfig fourteen;
    fourteen.board_size = 14;
    auto fourteen_result = plugin != nullptr ? plugin->validate_config(fourteen)
                                             : Result<RuleConfig, RuleError>::err(RuleError{"test", "", "board_size"});
    check(fourteen_result.is_err() && fourteen_result.error().code == rule_error_code::kInvalidConfigValue &&
              fourteen_result.error().field == "board_size",
          "freestyle v1 rejects board_size=14 (plugin-level semantic validation)");
    RuleConfig win_six;
    win_six.win_length = 6;
    auto win_six_result = plugin != nullptr ? plugin->validate_config(win_six)
                                            : Result<RuleConfig, RuleError>::err(RuleError{"test", "", "win_length"});
    check(win_six_result.is_err() && win_six_result.error().code == rule_error_code::kInvalidConfigValue &&
              win_six_result.error().field == "win_length",
          "freestyle v1 rejects win_length=6 (only exactly win_length=5 supported in v1)");

    auto not_found = registry.create_ruleset("does-not-exist", 1, RuleConfig{});
    check(not_found.is_err() && not_found.error().code == rule_error_code::kRuleNotFound,
          "unknown rule -> rule_not_found (no silent fallback)");
    auto bad_version = registry.create_ruleset("freestyle-gomoku", 2, RuleConfig{});
    check(bad_version.is_err() && bad_version.error().code == rule_error_code::kRuleVersionUnsupported,
          "unknown rule version -> rule_version_unsupported");

    RuleRegistry local;
    register_builtin_rules(local);
    std::string error;
    check(!local.register_plugin(nullptr, &error), "null plugin registration rejected");
    register_builtin_rules(local);
    check(local.register_plugin(nullptr, &error) == false && local.list().size() == 1,
          "re-registering builtin plugin is rejected as duplicate");
    auto minimal = local.create_ruleset("freestyle-gomoku", 1, RuleConfig{});
    check(minimal.is_ok(), "explicit local registry create_ruleset works");
    if (minimal.is_ok()) {
        const RuleInfo info = minimal.value()->info();
        check(info.rule_id == "freestyle-gomoku" && info.rule_version == 1 && info.config_hash == kDefaultHash &&
                  info.config_hash_alg == "cjson-v1+sha256" && info.hash_version == five::kHashVersion &&
                  info.api_version == five::kCoreApiVersion && info.config_schema_version == 1,
              "RuleInfo carries rule_id/rule_version/config_hash/hash_version/api_version");
    }
    RuleConfig o;
    o.overline_win = true;
    auto overline_rules = registry.create_ruleset("freestyle-gomoku", 1, o);
    check(overline_rules.is_ok() && overline_rules.value()->info().config.overline_win &&
              overline_rules.value()->info().config_hash == kOverlineTrueHash,
          "overline_win=true config accepted and reflected in RuleInfo/config_hash");
}

void test_game_spec_and_record() {
    std::printf("== GameSpec / GameRecord round-trip / replay ==\n");
    RuleRegistry& registry = RuleRegistry::builtin();
    auto rules_result = registry.create_ruleset("freestyle-gomoku", 1, RuleConfig{});
    check(rules_result.is_ok(), "create default RuleSet");
    if (rules_result.is_err()) return;
    const RuleSet& rules = *rules_result.value();

    GameSpec spec = GameSpec::from_rule(rules);
    check(spec.schema_version == 1 && spec.rule_id == "freestyle-gomoku" && spec.rule_version == 1 &&
              spec.rule_config == RuleConfig{} && spec.config_hash == kDefaultHash &&
              spec.hash_version == 1 && spec.input_encoding_version == 1 && spec.api_version == 1,
          "GameSpec::from_rule freezes rule/version/config_hash/hash_version/encoding version");
    auto spec_round = GameSpec::from_json(spec.to_json());
    check(spec_round.is_ok() && spec_round.value() == spec, "GameSpec JSON round-trip");
    {
        std::string bad = spec.to_json();
        const auto pos = bad.find(kDefaultHash);
        if (pos != std::string::npos) bad.replace(pos + std::string("sha256-cjson-v1:").size(), 4, "0000");
        auto parsed = GameSpec::from_json(bad);
        check(parsed.is_err() && parsed.error().code == rule_error_code::kConfigRuleMismatch,
              "GameSpec with tampered config_hash rejected");
    }

    // Unfinished record round-trip + replay.
    Game game(rules);
    for (const std::uint32_t index : {112u, 113u, 127u, 128u, 97u, 98u}) {
        check(game.play(Move{index}).is_ok(), "fixture move " + std::to_string(index) + " accepted");
    }
    check(!game.terminal().is_terminal(), "6-move fixture is not terminal");
    GameRecordMeta meta;
    meta.game_id = "game-1";
    meta.dataset_id = "p1-test";
    meta.game_index = 7;
    meta.seed = 12345;
    meta.engine_id = "mock-p1";
    meta.engine_version = "1.0.0";
    meta.evaluator_id = "uniform-v1";
    meta.evaluator_version = "1.0.0";
    GameRecord record = make_game_record(rules, game, meta);
    check(record.schema_version == 1 && record.game_id == "game-1" && record.dataset_id == "p1-test" &&
              record.game_index == 7 && record.seed.has_value() && *record.seed == 12345 &&
              record.moves.size() == 6 && record.final_hash == game.position().position_hash() &&
              record.hash_version == 1 && record.result.status == "unfinished" &&
              record.result.winner.empty() && record.result.plies == 6 &&
              record.engine_id == "mock-p1" && record.spec == spec,
          "make_game_record fills spec/moves/result/final_hash/identity (unfinished)");
    const std::string record_json = record.to_json();
    check(record_json.find("\"moves\":[{\"move\":112}") != std::string::npos,
          "GameRecord moves serialize as {\"move\":idx} entries");

    auto record_round = GameRecord::from_json(record_json);
    check(record_round.is_ok(), "GameRecord JSON parse");
    if (record_round.is_ok()) {
        const GameRecord& back = record_round.value();
        check(back.schema_version == record.schema_version && back.game_id == record.game_id &&
                  back.dataset_id == record.dataset_id && back.game_index == record.game_index &&
                  back.seed == record.seed && back.spec == record.spec && back.moves == record.moves &&
                  back.result == record.result && back.final_hash == record.final_hash &&
                  back.hash_version == record.hash_version && back.engine_id == record.engine_id &&
                  back.evaluator_id == record.evaluator_id && back.model_sha256 == record.model_sha256,
              "GameRecord JSON round-trip preserves all fields");
        auto replayed = replay_game_record(rules, back);
        check(replayed.is_ok() && replayed.value() == game.position() &&
                  replayed.value().position_hash() == game.position().position_hash(),
              "replay_game_record reproduces final Position/hash");
    }

    {
        GameRecord bad = record;
        bad.moves[3] = bad.moves[0];  // occupied cell
        auto replayed = replay_game_record(rules, bad);
        check(replayed.is_err() && replayed.error().code == rule_error_code::kIllegalMove,
              "replay rejects an occupied move (illegal_move)");
    }
    {
        GameRecord bad = record;
        bad.result.winner = "white";
        auto replayed = replay_game_record(rules, bad);
        check(replayed.is_err() && replayed.error().code == rule_error_code::kInvalidPosition,
              "replay rejects result that contradicts terminal state");
    }
    {
        GameRecord bad = record;
        bad.final_hash ^= 1ULL;
        auto replayed = replay_game_record(rules, bad);
        check(replayed.is_err() && replayed.error().code == rule_error_code::kInvalidPosition,
              "replay rejects final_hash mismatch");
    }
    {
        GameRecord bad = record;
        bad.spec.rule_id = "unknown-rule";
        auto replayed = replay_game_record(rules, bad);
        check(replayed.is_err() && replayed.error().code == rule_error_code::kRuleNotFound,
              "replay rejects unknown rule_id (no fallback)");
    }
    {
        GameRecord bad = record;
        bad.spec.rule_version = 2;
        auto replayed = replay_game_record(rules, bad);
        check(replayed.is_err() && replayed.error().code == rule_error_code::kRuleVersionUnsupported,
              "replay rejects unknown rule_version");
    }
    {
        GameRecord bad = record;
        bad.spec.config_hash = "sha256-cjson-v1:0000000000000000000000000000000000000000000000000000000000000000";
        auto replayed = replay_game_record(rules, bad);
        check(replayed.is_err() && replayed.error().code == rule_error_code::kConfigRuleMismatch,
              "replay rejects config_hash mismatch");
    }

    // Finished record: black exact five on row 7 (x=1..5), white dummies on row 14.
    auto finished_rules = registry.create_ruleset("freestyle-gomoku", 1, RuleConfig{});
    const RuleSet& fr = *finished_rules.value();
    Game win_game(fr);
    const std::uint32_t win_moves[] = {idx(1, 7), idx(0, 14), idx(2, 7), idx(1, 14), idx(3, 7),
                                       idx(2, 14), idx(4, 7), idx(3, 14), idx(5, 7)};
    bool all_ok = true;
    for (const std::uint32_t index : win_moves) all_ok = all_ok && win_game.play(Move{index}).is_ok();
    check(all_ok && win_game.terminal().status == GameStatus::Win && win_game.terminal().winner.has_value() &&
              *win_game.terminal().winner == Player::Black && win_game.terminal().reason == TerminalReason::Five,
          "fixture exact-five game ends with Win/Black/Five");
    GameRecordMeta win_meta = meta;
    win_meta.game_id = "game-win";
    GameRecord win_record = make_game_record(fr, win_game, win_meta);
    check(win_record.result.status == "finished" && win_record.result.winner == "black" &&
              win_record.result.reason == "five" && win_record.result.plies == 9,
          "finished GameRecord result fields (finished/black/five/9)");
    auto win_back = GameRecord::from_json(win_record.to_json());
    check(win_back.is_ok() && win_back.value().result == win_record.result &&
              replay_game_record(fr, win_back.value()).is_ok(),
          "finished GameRecord round-trip + replay succeeds");
    auto winning_a = fr.terminal(win_game.position());
    auto winning_b = fr.terminal(win_game.position());
    (void)winning_a;
    (void)winning_b;
}

}  // namespace

int main() {
    test_sha256_vectors();
    test_rule_config();
    test_registry_and_plugin();
    test_game_spec_and_record();
    return five_test::summary("five_core_config_test");
}
