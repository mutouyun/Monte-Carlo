// Pure (no ONNX Runtime dependency) OnnxNNEvaluator contract tests using an
// injected fake InferenceBackend: batch handling, legal mask + softmax,
// value passthrough, identity/capabilities, invalid requests and cancellation.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "five/core/position.hpp"
#include "five/core/rule_config.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "five/search/mocks.hpp"
#include "five/search/onnx_evaluator.hpp"
#include "p2_test_client.hpp"

using namespace five;

namespace {

std::shared_ptr<const core::RuleSet> make_ruleset() {
    auto result = core::RuleRegistry::builtin().create_ruleset("freestyle-gomoku", 1, core::RuleConfig{});
    if (result.is_err()) throw std::runtime_error("cannot create ruleset");
    return std::shared_ptr<const core::RuleSet>(std::move(result.value()));
}

class FakeBackend final : public search::InferenceBackend {
public:
    using InferFn = std::function<Result<search::InferenceOutput, search::InferenceError>(
        Span<const float>, std::uint32_t)>;
    explicit FakeBackend(InferFn fn) : fn_(std::move(fn)) {
        caps_.backend_id = "fake-backend";
        caps_.backend_version = "1.2.3";
        caps_.input_encoding_version = 1;
        caps_.action_space_size = 225;
        caps_.thread_safe = true;
        caps_.deterministic = true;
    }
    search::InferenceBackendCapabilities capabilities() const override { return caps_; }
    Result<search::InferenceOutput, search::InferenceError> infer(
        Span<const float> features, std::uint32_t batch_size, search::JobContext& ctx) override {
        ++calls;
        if (record_features) last_features.assign(features.begin(), features.end());
        if (ctx.cancelled()) {
            return Result<search::InferenceOutput, search::InferenceError>::err(
                search::InferenceError{search::inference_error_code::kCancelled, "cancelled"});
        }
        return fn_(features, batch_size);
    }
    mutable std::atomic<int> calls{0};
    bool record_features = true;
    mutable std::vector<float> last_features;
    search::InferenceBackendCapabilities caps_;
    InferFn fn_;
};

class CancelContext final : public search::JobContext {
public:
    explicit CancelContext(bool cancelled) : cancelled_(cancelled) {}
    bool cancelled() const noexcept override { return cancelled_; }
    std::optional<search::IClock::TimePoint> deadline() const noexcept override { return std::nullopt; }

private:
    bool cancelled_;
};

std::unique_ptr<search::OnnxNNEvaluator> make_evaluator(std::shared_ptr<FakeBackend> backend) {
    search::OnnxNNEvaluatorIdentity identity;
    identity.model_id = "fake-model";
    identity.model_version = "v9";
    identity.model_sha256 = std::string(64, 'a');
    identity.backend_id = "fake-backend";
    identity.backend_version = "1.2.3";
    identity.opset = 17;
    identity.ir_version = 8;
    return std::make_unique<search::OnnxNNEvaluator>(std::move(backend), identity);
}

void test_contract_batch_mask_softmax() {
    auto rules = make_ruleset();
    const core::Position p0 = rules->initial_position();
    core::Move center = core::Move::from_xy(7, 7, rules->geometry());
    auto applied = rules->apply(p0, center);
    if (applied.is_err()) throw std::runtime_error("center move illegal");
    const core::Position p1 = applied.value();
    auto legal0 = rules->legal_moves(p0);
    auto legal1 = rules->legal_moves(p1);
    FIVE_CHECK(legal0.is_ok() && legal1.is_ok());
    const std::vector<core::Move>& l0 = legal0.value();

    auto backend = std::make_shared<FakeBackend>([&legal1](Span<const float>, std::uint32_t batch) {
        FIVE_CHECK(batch == 2);
        search::InferenceOutput out;
        out.batch_size = 2;
        out.policy_logits.assign(2 * 225, 0.0f);
        out.value = {0.25f, -0.75f};
        // Item 0: only legal moves 0 and 1 carry (known) logits; all other
        // entries (including illegal actions) get huge values that must be
        // ignored by the legal mask. Expected: 0.25 / 0.75 on moves 0 / 1.
        out.policy_logits[0 * 225 + 0] = 0.0f;
        out.policy_logits[0 * 225 + 1] = static_cast<float>(std::log(3.0));
        for (std::uint32_t i = 2; i < 225; ++i) out.policy_logits[0 * 225 + i] = -1000.0f;
        // Item 1: all legal logits equal -> uniform over legal moves, illegal
        // actions set to +1000 to prove they are masked.
        for (std::uint32_t i = 0; i < 225; ++i) out.policy_logits[1 * 225 + i] = 1000.0f;
        for (const core::Move& move : legal1.value()) out.policy_logits[1 * 225 + move.index] = 2.0f;
        return Result<search::InferenceOutput, search::InferenceError>::ok(std::move(out));
    });
    auto evaluator = make_evaluator(backend);
    const search::EvaluatorCapabilities caps = evaluator->capabilities();
    FIVE_CHECK(caps.evaluator_id == "onnx-nn" && caps.evaluator_version == "1.0.0");
    FIVE_CHECK(caps.has_policy && caps.has_value && caps.supports_batch);
    FIVE_CHECK(caps.thread_safe && caps.deterministic);
    FIVE_CHECK(caps.input_encoding_version == 1 && caps.action_space_size == 225);
    FIVE_CHECK(caps.policy_semantics == "priors_masked_normalized");
    FIVE_CHECK(caps.value_perspective == "side_to_move");
    FIVE_CHECK(evaluator->identity().model_id == "fake-model" &&
               evaluator->identity().model_version == "v9" && evaluator->identity().opset == 17);

    // The fake backend indexes legal1 inside its lambda; make sure the two
    // first-legal actions selected for item 0 are actually legal for p0.
    // (Moves 0 and 1 are both legal at the empty 15x15 root.)
    FIVE_CHECK(l0[0].index == 0 && l0[1].index == 1);
    search::EvalRequest r0;
    r0.position = &p0;
    r0.rules = rules.get();
    r0.legal_moves = Span<const core::Move>(l0.data(), l0.size());
    r0.request_tag = 7;
    search::EvalRequest r1;
    r1.position = &p1;
    r1.rules = rules.get();
    r1.legal_moves = Span<const core::Move>(legal1.value().data(), legal1.value().size());
    r1.request_tag = 42;
    std::vector<search::EvalRequest> requests{r0, r1};
    search::NullJobContext ctx;
    auto result = evaluator->evaluate_batch(Span<const search::EvalRequest>(requests.data(), requests.size()), ctx);
    FIVE_CHECK(result.is_ok());
    if (result.is_err()) return;
    FIVE_CHECK(backend->calls.load() == 1);
    FIVE_CHECK(static_cast<std::uint32_t>(backend->last_features.size()) == 2u * 4u * 225u);
    const search::EvalBatchResult& batch = result.value();
    FIVE_CHECK(batch.items.size() == 2);
    FIVE_CHECK(batch.items[0].request_tag == 7 && batch.items[1].request_tag == 42);
    FIVE_CHECK(std::fabs(batch.items[0].value - 0.25f) < 1e-6f);
    FIVE_CHECK(std::fabs(batch.items[1].value + 0.75f) < 1e-6f);
    // Item 0: only moves 0 and 1 have non-zero probability, ratio 1:3.
    FIVE_CHECK(std::fabs(batch.items[0].priors[0] - 0.25f) < 1e-6f);
    FIVE_CHECK(std::fabs(batch.items[0].priors[1] - 0.75f) < 1e-6f);
    double sum0 = 0.0;
    for (std::uint32_t i = 0; i < 225; ++i) {
        sum0 += batch.items[0].priors[i];
        if (i >= 2) FIVE_CHECK(batch.items[0].priors[i] == 0.0f);
    }
    FIVE_CHECK(std::fabs(sum0 - 1.0) < 1e-5);
    // Item 1: uniform over exactly the legal moves, illegal entries exactly 0.
    double sum1 = 0.0;
    const float expected = 1.0f / static_cast<float>(legal1.value().size());
    for (const core::Move& move : legal1.value()) {
        FIVE_CHECK(std::fabs(batch.items[1].priors[move.index] - expected) < 1e-5f);
    }
    for (std::uint32_t i = 0; i < 225; ++i) sum1 += batch.items[1].priors[i];
    FIVE_CHECK(std::fabs(sum1 - 1.0) < 1e-5);
    // Features: encoding v1 puts black stones (side to move at p0) in plane 0
    // and last move one-hot in plane 2 for p1; empty root has all zeros.
    FIVE_CHECK(backend->last_features[0] == 0.0f);
    const std::uint32_t center_index = center.index;
    FIVE_CHECK(backend->last_features[4u * 225u + 1u * 225u + center_index] == 1.0f);  // p1: opponent (black) stone
    FIVE_CHECK(backend->last_features[4u * 225u + 2u * 225u + center_index] == 1.0f);  // p1: last move
}

void test_invalid_requests_and_errors() {
    auto rules = make_ruleset();
    const core::Position root = rules->initial_position();
    auto legal = rules->legal_moves(root);
    FIVE_CHECK(legal.is_ok());
    const std::vector<core::Move>& moves = legal.value();
    auto make_backend = [](search::InferenceBackendCapabilities caps_override) {
        auto backend = std::make_shared<FakeBackend>([](Span<const float>, std::uint32_t batch) {
            search::InferenceOutput out;
            out.batch_size = batch;
            out.policy_logits.assign(batch * 225, 0.0f);
            out.value.assign(batch, 0.0f);
            return Result<search::InferenceOutput, search::InferenceError>::ok(std::move(out));
        });
        backend->caps_ = caps_override;
        return backend;
    };
    search::InferenceBackendCapabilities caps;
    caps.backend_id = "fake-backend";
    caps.input_encoding_version = 1;
    caps.action_space_size = 225;
    auto backend = make_backend(caps);
    auto evaluator = make_evaluator(backend);
    search::NullJobContext ok_ctx;
    CancelContext cancelled(true);
    FIVE_CHECK(evaluator->evaluate_batch(Span<const search::EvalRequest>(), ok_ctx).is_ok());

    auto expect_code = [&](search::EvalRequest req, search::JobContext& ctx, const char* code) {
        std::vector<search::EvalRequest> one{req};
        auto r = evaluator->evaluate_batch(Span<const search::EvalRequest>(one.data(), one.size()), ctx);
        FIVE_CHECK(r.is_err() && r.error().code == code);
    };
    search::EvalRequest good;
    good.position = &root;
    good.rules = rules.get();
    good.legal_moves = Span<const core::Move>(moves.data(), moves.size());
    expect_code(search::EvalRequest{}, ok_ctx, search::eval_error_code::kInvalidRequest);
    expect_code(good, cancelled, search::eval_error_code::kCancelled);
    {
        search::EvalRequest bad = good;
        bad.legal_moves = Span<const core::Move>();
        expect_code(bad, ok_ctx, search::eval_error_code::kInvalidRequest);
    }
    {
        search::EvalRequest bad = good;
        std::vector<core::Move> dup{moves[0], moves[0]};
        bad.legal_moves = Span<const core::Move>(dup.data(), dup.size());
        expect_code(bad, ok_ctx, search::eval_error_code::kInvalidRequest);
    }
    {
        search::EvalRequest bad = good;
        std::vector<core::Move> occupied{core::Move(7u * 15u + 7u)};  // on p1 this is occupied
        core::Move center = core::Move::from_xy(7, 7, rules->geometry());
        auto p1 = rules->apply(root, center);
        FIVE_CHECK(p1.is_ok());
        const core::Position p1_pos = p1.value();
        auto l1 = rules->legal_moves(p1_pos);
        FIVE_CHECK(l1.is_ok());
        bad.position = &p1_pos;
        bad.legal_moves = Span<const core::Move>(occupied.data(), occupied.size());
        expect_code(bad, ok_ctx, search::eval_error_code::kInvalidRequest);
    }
    {
        // Different geometry (19x19) must be rejected before inference.
        const core::Position p19 = core::Position::initial(core::BoardGeometry(19));
        search::EvalRequest bad = good;
        bad.position = &p19;
        expect_code(bad, ok_ctx, search::eval_error_code::kEncodingMismatch);
    }
    {
        // Terminal position must be rejected.
        core::Position p = root;
        const std::uint32_t blacks[5][2] = {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}};
        const std::uint32_t whites[4][2] = {{0, 1}, {1, 1}, {2, 1}, {3, 1}};
        for (int i = 0; i < 5; ++i) {
            auto b = rules->apply(p, core::Move::from_xy(blacks[i][0], blacks[i][1], rules->geometry()));
            if (b.is_err()) throw std::runtime_error("terminal setup failed");
            p = b.value();
            if (i < 4) {
                auto a = rules->apply(p, core::Move::from_xy(whites[i][0], whites[i][1], rules->geometry()));
                if (a.is_err()) throw std::runtime_error("terminal setup failed");
                p = a.value();
            }
        }
        FIVE_CHECK(rules->terminal(p).is_terminal());
        auto p_legal = rules->legal_moves(p);
        FIVE_CHECK(p_legal.is_ok() && p_legal.value().empty());
        std::vector<core::Move> fake_legal{core::Move(14u * 15u + 14u)};
        search::EvalRequest bad = good;
        bad.position = &p;
        bad.rules = rules.get();
        bad.legal_moves = Span<const core::Move>(fake_legal.data(), fake_legal.size());
        expect_code(bad, ok_ctx, search::eval_error_code::kInvalidRequest);
    }
    {
        // Backend error mapping (cancelled / unavailable / fallback failed).
        auto err_backend = std::make_shared<FakeBackend>([](Span<const float>, std::uint32_t)
            -> Result<search::InferenceOutput, search::InferenceError> {
            return Result<search::InferenceOutput, search::InferenceError>::err(search::InferenceError{
                search::inference_error_code::kBackendUnavailable, "no backend"});
        });
        err_backend->caps_ = caps;
        auto err_eval = make_evaluator(err_backend);
        std::vector<search::EvalRequest> one{good};
        auto r = err_eval->evaluate_batch(Span<const search::EvalRequest>(one.data(), one.size()), ok_ctx);
        FIVE_CHECK(r.is_err() && r.error().code == search::eval_error_code::kBackendUnavailable);
    }
    {
        // Malformed backend outputs: wrong shape / NaN / value out of range.
        auto bad_shape = std::make_shared<FakeBackend>([](Span<const float>, std::uint32_t batch) {
            search::InferenceOutput out;
            out.batch_size = batch;
            out.policy_logits.assign(1, 0.0f);
            out.value.assign(batch, 0.0f);
            return Result<search::InferenceOutput, search::InferenceError>::ok(std::move(out));
        });
        bad_shape->caps_ = caps;
        auto e = make_evaluator(bad_shape);
        std::vector<search::EvalRequest> one{good};
        auto r = e->evaluate_batch(Span<const search::EvalRequest>(one.data(), one.size()), ok_ctx);
        FIVE_CHECK(r.is_err() && r.error().code == search::eval_error_code::kInferenceFailed);
        auto bad_nan = std::make_shared<FakeBackend>([](Span<const float>, std::uint32_t batch) {
            search::InferenceOutput out;
            out.batch_size = batch;
            out.policy_logits.assign(batch * 225, 0.0f);
            out.policy_logits[0] = std::numeric_limits<float>::quiet_NaN();
            out.value.assign(batch, 0.0f);
            return Result<search::InferenceOutput, search::InferenceError>::ok(std::move(out));
        });
        bad_nan->caps_ = caps;
        e = make_evaluator(bad_nan);
        r = e->evaluate_batch(Span<const search::EvalRequest>(one.data(), one.size()), ok_ctx);
        FIVE_CHECK(r.is_err() && r.error().code == search::eval_error_code::kInferenceFailed);
        auto bad_value = std::make_shared<FakeBackend>([](Span<const float>, std::uint32_t batch) {
            search::InferenceOutput out;
            out.batch_size = batch;
            out.policy_logits.assign(batch * 225, 0.0f);
            out.value.assign(batch, 1.5f);
            return Result<search::InferenceOutput, search::InferenceError>::ok(std::move(out));
        });
        bad_value->caps_ = caps;
        e = make_evaluator(bad_value);
        r = e->evaluate_batch(Span<const search::EvalRequest>(one.data(), one.size()), ok_ctx);
        FIVE_CHECK(r.is_err() && r.error().code == search::eval_error_code::kInferenceFailed);
    }
}

void test_concurrent_evaluate() {
    auto rules = make_ruleset();
    const core::Position root = rules->initial_position();
    auto legal = rules->legal_moves(root);
    FIVE_CHECK(legal.is_ok());
    const std::vector<core::Move>& moves = legal.value();
    auto backend = std::make_shared<FakeBackend>([](Span<const float>, std::uint32_t batch) {
        search::InferenceOutput out;
        out.batch_size = batch;
        out.policy_logits.assign(batch * 225, 0.0f);
        out.value.assign(batch, 0.0f);
        return Result<search::InferenceOutput, search::InferenceError>::ok(std::move(out));
    });
    backend->record_features = false;
    auto evaluator = make_evaluator(backend);
    search::EvalRequest req;
    req.position = &root;
    req.rules = rules.get();
    req.legal_moves = Span<const core::Move>(moves.data(), moves.size());
    req.request_tag = 9;
    std::vector<std::thread> threads;
    constexpr int kThreads = 4;
    constexpr int kIters = 25;
    std::vector<int> ok(kThreads, 0);
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&, t] {
            for (int i = 0; i < kIters; ++i) {
                search::NullJobContext ctx;
                std::vector<search::EvalRequest> one{req};
                auto r = evaluator->evaluate_batch(Span<const search::EvalRequest>(one.data(), one.size()), ctx);
                if (r.is_ok() && r.value().items.size() == 1 && r.value().items[0].priors.size() == 225 &&
                    std::fabs(r.value().items[0].priors[moves[0].index] - 1.0f / moves.size()) < 1e-6f) {
                    ++ok[t];
                }
            }
        });
    }
    for (auto& thread : threads) thread.join();
    for (int t = 0; t < kThreads; ++t) FIVE_CHECK(ok[t] == kIters);
    FIVE_CHECK(backend->calls.load() == kThreads * kIters);
}

}  // namespace

int main() {
    try {
        test_contract_batch_mask_softmax();
        test_invalid_requests_and_errors();
        test_concurrent_evaluate();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FATAL: %s\n", e.what());
        return 2;
    }
    if (five::test::failures != 0) {
        std::fprintf(stderr, "onnx_evaluator_test FAILED: %d check(s)\n", five::test::failures);
        return 1;
    }
    std::printf("onnx_evaluator_test PASS\n");
    return 0;
}
