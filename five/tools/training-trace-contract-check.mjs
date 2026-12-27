#!/usr/bin/env node
// Dependency-free checker for the P4A A1 training trace contract (AI v0.4).
// Usage: node training-trace-contract-check.mjs <dataset_dir>
//
// Asserts on generated games.jsonl + manifest.json:
//   - manifest.trace_contract carries the seven fixed v0.4 declarations;
//   - moves[i].root_visits is complete, non-empty, strictly ascending by
//     action_index, counts >= 1, and sums to moves[i].simulations;
//   - moves[i].visits keeps P2 candidate order (visits descending, then
//     action_index ascending), <= 225 entries, and is a same-count subset of
//     root_visits (same set when the full root support fits in 225);
//   - every move has trace_scope="full_root".
import { readFileSync } from "node:fs";
import { join } from "node:path";

const ACTION_SPACE = 225;
const EXPECTED_CONTRACT = {
  training_scope: "full_root",
  root_visits_field: "root_visits",
  trace_scope_field: "trace_scope",
  root_visits_order: "action_index_ascending",
  p2_candidate_field: "visits",
  p2_candidate_order: "visits_desc_action_index_asc",
  per_move_field: "moves[i]",
};
const rootDir = process.argv[2];
if (!rootDir) {
  console.error("usage: node training-trace-contract-check.mjs <dataset_dir>");
  process.exit(2);
}
const errors = [];
const manifest = JSON.parse(readFileSync(join(rootDir, "manifest.json"), "utf8"));
const contract = manifest.trace_contract;
if (contract === null || typeof contract !== "object" || Array.isArray(contract)) {
  errors.push("manifest.trace_contract: missing or not an object");
} else {
  for (const [key, want] of Object.entries(EXPECTED_CONTRACT)) {
    if (contract[key] !== want) errors.push(`manifest.trace_contract.${key}: expected ${JSON.stringify(want)}, got ${JSON.stringify(contract[key])}`);
  }
}
const gamesLines = readFileSync(join(rootDir, "games.jsonl"), "utf8").split(/\r?\n/).filter((line) => line.length > 0);
if (gamesLines.length < 1) errors.push("games.jsonl: no games");
let movesChecked = 0;
let reorderedVisits = 0;
let tieBreakWitnesses = 0;
let truncatedCandidates = 0;
function checkPairs(value, path, order) {
  if (!Array.isArray(value) || value.length === 0) {
    errors.push(`${path}: must be a non-empty array`);
    return null;
  }
  const map = new Map();
  let prev = null;
  for (let j = 0; j < value.length; ++j) {
    const pair = value[j];
    if (!Array.isArray(pair) || pair.length !== 2 || !Number.isInteger(pair[0]) || !Number.isInteger(pair[1]) ||
        pair[0] < 0 || pair[0] >= ACTION_SPACE || pair[1] < 1) {
      errors.push(`${path}[${j}]: must be [action_index in 0..224, count >= 1]`);
      continue;
    }
    const [idx, cnt] = pair;
    if (map.has(idx)) errors.push(`${path}[${j}]: duplicate action_index ${idx}`);
    map.set(idx, cnt);
    const key = order === "candidates" ? [-cnt, idx] : [idx];
    if (prev !== null) {
      const ordered = key[0] > prev[0] || (key[0] === prev[0] && key[1] > prev[1]);
      if (!ordered) {
        errors.push(order === "candidates"
          ? `${path}: must be in P2 candidate order (visits desc, action_index asc)`
          : `${path}: must be strictly ascending by action_index`);
      }
    }
    prev = key;
  }
  return map;
}
gamesLines.forEach((line, gi) => {
  let game;
  try { game = JSON.parse(line); } catch (e) { errors.push(`games[${gi}]: invalid JSON: ${e.message}`); return; }
  if (!Array.isArray(game.moves)) { errors.push(`games[${gi}].moves: missing`); return; }
  game.moves.forEach((move, mi) => {
    const p = `games[${gi}].moves[${mi}]`;
    ++movesChecked;
    if (move.trace_scope !== "full_root") errors.push(`${p}.trace_scope: expected "full_root", got ${JSON.stringify(move.trace_scope)}`);
    const root = checkPairs(move.root_visits, `${p}.root_visits`, "ascending");
    const visits = checkPairs(move.visits, `${p}.visits`, "candidates");
    if (!root || !visits) return;
    if (visits.size > ACTION_SPACE) errors.push(`${p}.visits: more than max_candidates=225 entries`);
    if (root.size > ACTION_SPACE) errors.push(`${p}.root_visits: more entries than the action space`);
    if (Array.isArray(move.visits) && move.visits.length > ACTION_SPACE) errors.push(`${p}.visits: exceeds 225 entries`);
    let sum = 0;
    for (const cnt of root.values()) sum += cnt;
    if (!Number.isInteger(move.simulations) || move.simulations < 1) errors.push(`${p}.simulations: missing/invalid`);
    else if (sum !== move.simulations) errors.push(`${p}.root_visits: count sum ${sum} != simulations ${move.simulations}`);
    for (const [idx, cnt] of visits) {
      if (root.get(idx) !== cnt) errors.push(`${p}.visits: action ${idx} (${cnt}) is not a same-count member of root_visits`);
    }
    if (visits.size === root.size) {
      for (const idx of root.keys()) if (!visits.has(idx)) errors.push(`${p}.visits: missing action ${idx} from full-root set`);
    }
    if (visits.size < root.size) ++truncatedCandidates;
    // Count witnesses that the two fields really use different orders.
    const rootOrder = [...root.keys()].join(",");
    const candOrder = [...visits.keys()].join(",");
    if (rootOrder !== candOrder) ++reorderedVisits;
    for (let j = 1; j < move.visits.length; ++j) {
      if (move.visits[j][1] === move.visits[j - 1][1]) { ++tieBreakWitnesses; break; }
    }
  });
});
if (errors.length > 0) {
  for (const error of errors.slice(0, 50)) console.error(`FAIL ${error}`);
  console.error(`TRAINING_TRACE_CONTRACT_CHECK FAIL games=${gamesLines.length} moves=${movesChecked} errors=${errors.length}`);
  process.exit(1);
}
console.log(`TRAINING_TRACE_CONTRACT_CHECK PASS games=${gamesLines.length} moves=${movesChecked} ` +
  `reordered_visits=${reorderedVisits} tie_break_witnesses=${tieBreakWitnesses} truncated_candidates=${truncatedCandidates}`);
