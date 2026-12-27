#!/usr/bin/env node
// CTest helper: generates 2 games in one process and as two offset shards,
// merges the shards and asserts the merged games/samples are byte-identical
// to the single-process run. Also checks the generated SHA256SUMS files.
// Usage: node training-shard-merge-smoke.mjs <five_train_gen> <work_dir>
import { spawnSync } from "node:child_process";
import { createHash } from "node:crypto";
import { mkdirSync, readFileSync, rmSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const [gen, workDir] = process.argv.slice(2);
if (!gen || !workDir) {
  console.error("usage: node training-shard-merge-smoke.mjs <five_train_gen> <work_dir>");
  process.exit(2);
}
const here = dirname(fileURLToPath(import.meta.url));
const sha256 = (data) => createHash("sha256").update(data).digest("hex");
function run(label, command, args) {
  const r = spawnSync(command, args, { encoding: "utf8" });
  if (r.status !== 0) {
    console.error(`${label} failed (exit ${r.status}): ${r.stderr || r.stdout}`);
    process.exit(1);
  }
  return r.stdout;
}
rmSync(workDir, { recursive: true, force: true });
mkdirSync(workDir, { recursive: true });
const common = ["--dataset-id", "five-train-shard-smoke", "--simulations", "8", "--seed", "20261227",
  "--threads", "1", "--rollout-policy", "tactical", "--move-selection", "argmax",
  "--created-at", "2026-12-27T00:00:00Z"];
run("full generation", gen, ["--out", join(workDir, "full"), "--games", "2", ...common]);
run("shard 0 generation", gen, ["--out", join(workDir, "s0"), "--games", "1", "--game-index-offset", "0", ...common]);
run("shard 1 generation", gen, ["--out", join(workDir, "s1"), "--games", "1", "--game-index-offset", "1", ...common]);
const mergedDir = join(workDir, "merged");
const merged = JSON.parse(run("shard merge", process.execPath,
  [join(here, "merge-training-shards.mjs"), "--out", mergedDir, join(workDir, "s1"), join(workDir, "s0")]).trim());
for (const name of ["games.jsonl", "samples.jsonl"]) {
  const full = readFileSync(join(workDir, "full", name));
  const part = readFileSync(join(mergedDir, name));
  if (!full.equals(part)) {
    console.error(`TRAINING_SHARD_MERGE_SMOKE FAIL: merged ${name} differs from single-process output`);
    process.exit(1);
  }
}
for (const dir of [join(workDir, "full"), join(workDir, "s0"), join(workDir, "s1"), mergedDir]) {
  const sums = readFileSync(join(dir, "SHA256SUMS.txt"), "utf8").trim().split(/\r?\n/);
  for (const line of sums) {
    const m = /^([0-9a-f]{64})  (\S+)$/.exec(line);
    if (!m || sha256(readFileSync(join(dir, m[2]))) !== m[1]) {
      console.error(`TRAINING_SHARD_MERGE_SMOKE FAIL: bad SHA256SUMS line in ${dir}: ${line}`);
      process.exit(1);
    }
  }
}
const manifest = JSON.parse(readFileSync(join(mergedDir, "manifest.json"), "utf8"));
if (manifest.counts.games !== 2 || manifest.shard_composition?.length !== 2 ||
    manifest.shard_composition[0].game_index_offset !== 0 ||
    manifest.shard_composition[1].game_index_offset !== 1) {
  console.error("TRAINING_SHARD_MERGE_SMOKE FAIL: merged manifest composition is wrong");
  process.exit(1);
}
console.log(`TRAINING_SHARD_MERGE_SMOKE PASS games=2 positions=${manifest.counts.positions} ` +
  `games_sha256=${merged.games_sha256} manifest_sha256=${merged.manifest_sha256}`);
