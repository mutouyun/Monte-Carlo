// input_encoding_version=1 golden feature planes (ctest: rules.golden_encoding).
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "five/core/encoding.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "five/core/sha256.hpp"
#include "golden_vectors.hpp"
#include "support/test_harness.hpp"
#include "support/test_util.hpp"

using namespace five::core;
using five_test::check;

namespace {

std::string features_sha256(const std::vector<float>& features) {
    return sha256_hex(features.data(), features.size() * sizeof(float));
}

}  // namespace

int main() {
    std::printf("five_encoding_test input_encoding_version=%u planes=%u action_space=%u\n",
                five::kInputEncodingVersion, kEncodingV1Planes, kEncodingV1ActionSpace);
    check(five::kInputEncodingVersion == 1, "input_encoding_version pinned at 1");
    check(kEncodingV1FeatureCount == 900, "feature tensor is 4 x 15 x 15 = 900 float32");

    auto rules_result = RuleRegistry::builtin().create_ruleset("freestyle-gomoku", 1, RuleConfig{});
    check(rules_result.is_ok(), "create default ruleset");
    if (rules_result.is_err()) return five_test::summary("five_encoding_test");
    const RuleSet& rules = *rules_result.value();

    // Structural checks on the empty board and one-stone board.
    {
        const Position empty = rules.initial_position();
        auto encoded = encode_features_v1(empty);
        check(encoded.is_ok() && encoded.value().size() == 900, "empty board encodes to 900 floats");
        if (encoded.is_ok()) {
            bool planes01_empty = true;
            bool last_empty = true;
            bool black_constant = true;
            for (std::uint32_t i = 0; i < 225; ++i) {
                planes01_empty = planes01_empty && encoded.value()[i] == 0.0f && encoded.value()[225 + i] == 0.0f;
                last_empty = last_empty && encoded.value()[450 + i] == 0.0f;
                black_constant = black_constant && encoded.value()[675 + i] == 1.0f;
            }
            check(planes01_empty, "empty board: planes 0/1 all zero");
            check(last_empty, "empty board: last-move plane all zero");
            check(black_constant, "empty board: Black-to-move plane 3 is all 1.0");
        }
    }
    {
        auto applied = rules.apply(rules.initial_position(), Move{112});
        check(applied.is_ok(), "apply center move");
        if (applied.is_ok()) {
            auto encoded = encode_features_v1(applied.value());
            check(encoded.is_ok(), "encode after center move");
            if (encoded.is_ok()) {
                const auto& f = encoded.value();
                // Side to move is White -> plane 0 (own) has no White stones, plane 1 has Black center,
                // plane 2 has last move 112, plane 3 is all 0.
                bool ok = f[112] == 0.0f && f[225 + 112] == 1.0f && f[450 + 112] == 1.0f;
                std::uint32_t plane0 = 0, plane1 = 0, plane2 = 0, plane3 = 0;
                for (std::uint32_t i = 0; i < 225; ++i) {
                    plane0 += f[i] == 1.0f ? 1u : 0u;
                    plane1 += f[225 + i] == 1.0f ? 1u : 0u;
                    plane2 += f[450 + i] == 1.0f ? 1u : 0u;
                    plane3 += f[675 + i] == 1.0f ? 1u : 0u;
                }
                check(ok && plane0 == 0 && plane1 == 1 && plane2 == 1 && plane3 == 0,
                      "after center move (White to move): own=0, opponent=1@112, last=112, Black-plane=0");
            }
        }
    }

    for (const auto& golden : five_test::golden::encoding_cases()) {
        Position position = rules.initial_position();
        bool ok = true;
        for (const std::uint32_t index : golden.moves) {
            auto next = rules.apply(position, Move{index});
            if (next.is_err()) {
                ok = false;
                break;
            }
            position = next.value();
        }
        check(ok, std::string(golden.id) + ": fixture moves accepted");
        if (!ok) continue;
        auto encoded = encode_features_v1(position);
        check(encoded.is_ok(), std::string(golden.id) + ": encode ok");
        if (encoded.is_err()) continue;
        const std::string actual = features_sha256(encoded.value());
        std::printf("    encoding golden=%-24s expected_sha256=%s actual_sha256=%s\n", golden.id,
                    golden.features_sha256, actual.c_str());
        check(actual == golden.features_sha256,
              std::string(golden.id) + ": features sha256 matches pinned Golden (float32 LE)");
        bool only_zero_one = true;
        for (const float v : encoded.value()) only_zero_one = only_zero_one && (v == 0.0f || v == 1.0f);
        check(only_zero_one, std::string(golden.id) + ": features are bit-exact 0.0f/1.0f");
        // Count invariants: plane0 + plane1 == move_count; plane2 one-hot iff last move exists; plane3 all 0/1.
        std::uint32_t plane0 = 0, plane1 = 0, plane2 = 0, plane3 = 0;
        for (std::uint32_t i = 0; i < 225; ++i) {
            plane0 += encoded.value()[i] == 1.0f ? 1u : 0u;
            plane1 += encoded.value()[225 + i] == 1.0f ? 1u : 0u;
            plane2 += encoded.value()[450 + i] == 1.0f ? 1u : 0u;
            plane3 += encoded.value()[675 + i] == 1.0f ? 1u : 0u;
        }
        check(plane0 + plane1 == position.move_count(), std::string(golden.id) + ": plane0+plane1 == move_count");
        check(plane2 == (position.last_move().has_value() ? 1u : 0u),
              std::string(golden.id) + ": plane2 is one-hot on last_move (or empty)");
        check(plane3 == (position.side_to_move() == Player::Black ? 225u : 0u),
              std::string(golden.id) + ": plane3 = 225 iff Black to move");
    }

    {
        const Position wrong_size = Position::initial(BoardGeometry(19));
        auto encoded = encode_features_v1(wrong_size);
        check(encoded.is_err() && encoded.error().code == rule_error_code::kInvalidPosition,
              "encoding v1 rejects non-15x15 positions");
    }
    return five_test::summary("five_encoding_test");
}
