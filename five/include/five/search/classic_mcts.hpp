#pragma once

#include <memory>

#include "five/search/search_engine.hpp"

namespace five::search {

// P2 classic MCTS baseline (engine_id "classic-mcts", version "1.0.0").
// UCT tree over RuleSet legal moves/terminal state, deterministic random
// rollouts through the same RuleSet, bounded worker threads joined before
// search() returns. No evaluator/NN required. See docs/p2-service-protocol.
class ClassicMctsEngine final : public ISearchEngine {
public:
    EngineCapabilities capabilities() const override;
    Result<SearchResult, SearchError> search(
        const core::Position& root,
        const SearchConfig& config,
        const SearchDependencies& deps,
        JobContext& ctx,
        IProgressSink* sink) override;
};

std::unique_ptr<ISearchEngine> make_classic_mcts_engine();

}  // namespace five::search
