// P1 RulePlugin contract test: builtin + mock plugin registered into one
// registry and exercised by the same suite (ctest: rules.contract_plugin).
#include <memory>
#include <string>

#include "five/core/position.hpp"
#include "five/core/rule_plugin.hpp"
#include "support/mock_rules.hpp"
#include "support/rule_contract_suite.hpp"
#include "support/test_harness.hpp"

using namespace five::core;
using five_test::check;
using five_test::MockGomokuPlugin;
using five_test::run_rule_contract_suite;

int main() {
    std::printf("five_core_contract_test: RulePlugin registry + shared contract suite\n");
    RuleRegistry registry;
    register_builtin_rules(registry);
    std::string error;
    check(registry.register_plugin(std::make_shared<MockGomokuPlugin>(), &error),
          "register mock RulePlugin explicitly (mock-gomoku v7)");
    check(!registry.register_plugin(std::make_shared<MockGomokuPlugin>(), &error),
          "duplicate mock registration rejected");

    const auto plugins = registry.list();
    check(plugins.size() == 2, "registry lists builtin + mock plugins (sorted)");
    bool freestyle_listed = false;
    bool mock_listed = false;
    for (const auto& info : plugins) {
        if (info.rule_id == "freestyle-gomoku" && info.rule_version == 1) freestyle_listed = true;
        if (info.rule_id == "mock-gomoku" && info.rule_version == 7) mock_listed = true;
    }
    check(freestyle_listed && mock_listed, "both rule ids/versions discoverable via list()");
    check(registry.find("mock-gomoku", 7) != nullptr && registry.find("mock-gomoku", 1) == nullptr,
          "find() resolves mock-gomoku v7 only");

    // The mock plugin is created purely via registry + plugin factory: no
    // caller side switch on the rule id exists anywhere in the suite.
    RuleConfig mock_requested;
    mock_requested.overline_win = true;
    auto mock_rules = registry.create_ruleset("mock-gomoku", 7, mock_requested);
    check(mock_rules.is_ok(), "create_ruleset(mock-gomoku, 7) via registry");
    if (mock_rules.is_ok()) {
        const RuleInfo info = mock_rules.value()->info();
        check(info.rule_id == "mock-gomoku" && info.rule_version == 7 && info.config.overline_win == true &&
                  info.config_hash == mock_rules.value()->info().config.config_hash() &&
                  info.config_hash != RuleConfig{}.config_hash(),
              "mock with overline_win=true has its own config_hash (differs from freestyle default)");
    }
    const RulePlugin* mock_plugin = registry.find("mock-gomoku", 7);
    const RulePlugin* builtin_plugin = registry.find("freestyle-gomoku", 1);
    check(mock_plugin != nullptr && builtin_plugin != nullptr, "find builtin + mock plugins");
    if (mock_plugin != nullptr) run_rule_contract_suite(*mock_plugin, "mock-gomoku v7", true);
    if (builtin_plugin != nullptr) run_rule_contract_suite(*builtin_plugin, "freestyle-gomoku v1", false);

    // Unknown plugin errors stay explicit in a mixed registry too.
    auto unknown = registry.create_ruleset("no-such-rule", 1, RuleConfig{});
    check(unknown.is_err() && unknown.error().code == rule_error_code::kRuleNotFound,
          "mixed registry: unknown rule -> rule_not_found");
    auto bad_version = registry.create_ruleset("mock-gomoku", 8, RuleConfig{});
    check(bad_version.is_err() && bad_version.error().code == rule_error_code::kRuleVersionUnsupported,
          "mixed registry: wrong version -> rule_version_unsupported");
    // Registry instances are independent (no global registration leakage).
    RuleRegistry isolated;
    check(isolated.list().empty() && isolated.find("mock-gomoku", 7) == nullptr,
          "local registry is isolated; builtin() singleton is explicit");
    return five_test::summary("five_core_contract_test");
}
