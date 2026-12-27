#pragma once

#include <memory>

#include "five/core/rule_plugin.hpp"

namespace five::core::detail {

std::shared_ptr<RulePlugin> make_freestyle_gomoku_plugin();

}  // namespace five::core::detail
