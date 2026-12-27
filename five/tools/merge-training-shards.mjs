#!/usr/bin/env node
// Low-level byte-level merge for contiguous shards produced by five_train_gen.
// Usage: node merge-training-shards.mjs --out DIR <shardDir> <shardDir> [...]
//
// Every shard must have been generated with the same --dataset-id, --seed,
// --created-at and search options, with disjoint contiguous game_index ranges
// (--game-index-offset) covering 0..N-1. The merged games.jsonl and
// samples.jsonl are the byte concatenation of the shards in game_index order,
// which is identical to a single five_train_gen process for the same total
// game count. The merged manifest is rebuilt from the shard manifests and
// records the composition (offsets + shard file hashes).
import { createHash } from "node:crypto";
import { existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { join, resolve } from "node:path";

const args = process.argv.slice(2);
let outDir = null;
const shardDirs = [];
for (let i = 0; i < args.length; ++i) {
  if (args[i] === "--out") {
    outDir = args[++i];
  } else if (args[i] === "--help" || args[i] === "-h") {
    console.log("usage: node merge-training-shards.mjs --out DIR <shardDir> <shardDir> [...]");
    process.exit(0);
  } else if (args[i].startsWith("--")) {
    console.error("unknown option: " + args[i]);
    process.exit(2);
  } else {
    shardDirs.push(args[i]);
  }
}
if (!outDir || shardDirs.length < 2) {
  console.error("usage: node merge-training-shards.mjs --out DIR <shardDir> <shardDir> [...]");
  process.exit(2);
}
const sha256 = (data) => createHash("sha256").update(data).digest("hex");
const die = (message) => { console.error("MERGE_TRAINING_SHARDS FAIL: " + message); process.exit(1); };
const stable = (value) => JSON.stringify(value);
const outAbs = resolve(outDir);
if (shardDirs.some((dir) => resolve(dir) === outAbs)) die("--out must differ from every shard directory");

function readShard(dir) {
  const manifestPath = join(dir, "manifest.json");
  const gamesPath = join(dir, "games.jsonl");
  const samplesPath = join(dir, "samples.jsonl");
  for (const p of [manifestPath, gamesPath, samplesPath]) {
    if (!existsSync(p)) die("missing " + p);
  }
  const manifestRaw = readFileSync(manifestPath);
  const gamesRaw = readFileSync(gamesPath);
  const samplesRaw = readFileSync(samplesPath);
  let manifest;
  try { manifest = JSON.parse(manifestRaw.toString("utf8")); } catch (e) { die("invalid manifest JSON in " + dir + ": " + e.message); }
  for (const kind of ["games", "samples"]) {
    const entry = (manifest.shards || []).find((s) => s.kind === kind);
    if (!entry) die(dir + ": manifest.shards has no " + kind + " entry");
    const raw = kind === "games" ? gamesRaw : samplesRaw;
    if (entry.bytes !== raw.length) die(`${dir}: ${kind} bytes ${raw.length} != manifest ${entry.bytes}`);
    if (entry.sha256 !== sha256(raw)) die(`${dir}: ${kind} sha256 mismatch`);
  }
  const games = gamesRaw.toString("utf8").split(/\r?\n/).filter((l) => l.length > 0).map((line, i) => {
    try { return JSON.parse(line); } catch (e) { die(`${dir}: invalid games.jsonl line ${i + 1}: ${e.message}`); }
  });
  const samples = samplesRaw.toString("utf8").split(/\r?\n/).filter((l) => l.length > 0);
  if (!Number.isInteger(manifest.counts?.games) || manifest.counts.games !== games.length) {
    die(`${dir}: manifest.counts.games ${manifest.counts?.games} != ${games.length}`);
  }
  if (!Number.isInteger(manifest.counts?.positions) || manifest.counts.positions !== samples.length) {
    die(`${dir}: manifest.counts.positions ${manifest.counts?.positions} != ${samples.length}`);
  }
  for (const game of games) {
    if (!Number.isInteger(game.game_index) || game.game_index < 0) die(`${dir}: invalid game_index`);
    if (game.dataset_id !== manifest.dataset_id) die(`${dir}: game ${game.game_index} dataset_id mismatch`);
  }
  const indices = games.map((g) => g.game_index);
  const first = Math.min(...indices);
  const last = Math.max(...indices);
  if (last - first + 1 !== indices.length) die(`${dir}: game_index range is not contiguous`);
  if (new Set(indices).size !== indices.length) die(`${dir}: duplicate game_index`);
  if (indices.some((v, i) => i > 0 && v <= indices[i - 1])) die(`${dir}: games are not ordered by ascending game_index`);
  if (manifest.shard) {
    if (manifest.shard.game_index_offset !== first || manifest.shard.games !== games.length) {
      die(`${dir}: manifest.shard does not match the games file`);
    }
  }
  if (samplesRaw.length > 0 && samplesRaw[samplesRaw.length - 1] !== 0x0a) die(`${dir}: samples.jsonl lacks final newline`);
  if (gamesRaw.length > 0 && gamesRaw[gamesRaw.length - 1] !== 0x0a) die(`${dir}: games.jsonl lacks final newline`);
  for (const key of ["validation_game_indices", "test_game_indices"]) {
    const list = manifest.splits?.[key];
    if (Array.isArray(list) && list.length > 0) die(`${dir}: non-empty splits.${key} are not supported by the shard merge`);
  }
  return { dir, manifest, manifestRaw, gamesRaw, samplesRaw, gameCount: games.length, first, last };
}

const shards = shardDirs.map(readShard).sort((a, b) => a.first - b.first);
const base = shards[0].manifest;
const sameKeys = ["dataset_id", "created_at", "producer", "rules", "encoding", "search", "trace_contract"];
for (const shard of shards.slice(1)) {
  for (const key of sameKeys) {
    if (stable(shard.manifest[key]) !== stable(base[key])) {
      die(`shard ${shard.dir} differs in manifest.${key} from ${shards[0].dir}`);
    }
  }
}
let expected = 0;
for (const shard of shards) {
  if (shard.first !== expected) die(`shard ${shard.dir} starts at game_index ${shard.first}, expected ${expected} (gap/overlap)`);
  expected = shard.last + 1;
}
const totalGames = shards.reduce((n, s) => n + s.gameCount, 0);

const merged = JSON.parse(JSON.stringify(base));
delete merged.shard;
const counts = { games: 0, positions: 0, black_wins: 0, white_wins: 0, draws: 0, unfinished: 0 };
for (const shard of shards) {
  for (const key of Object.keys(counts)) counts[key] += shard.manifest.counts[key] ?? 0;
}
merged.counts = counts;
merged.splits = { validation_game_indices: [] };
merged.shards = (base.shards || []).map((entry) => {
  const raw = entry.kind === "games"
    ? Buffer.concat(shards.map((s) => s.gamesRaw))
    : Buffer.concat(shards.map((s) => s.samplesRaw));
  return { ...entry, path: entry.path, sha256: sha256(raw), bytes: raw.length };
});
merged.shard_composition = shards.map((shard) => ({
  game_index_offset: shard.first,
  games: shard.gameCount,
  games_sha256: sha256(shard.gamesRaw),
  samples_sha256: sha256(shard.samplesRaw),
  manifest_sha256: sha256(shard.manifestRaw),
}));
merged.notes = (base.notes ? base.notes + " " : "") +
  `Merged from ${shards.length} disjoint contiguous five_train_gen shards (game_index 0..${totalGames - 1}); ` +
  "see shard_composition for per-shard hashes.";

const gamesMerged = Buffer.concat(shards.map((s) => s.gamesRaw));
const samplesMerged = Buffer.concat(shards.map((s) => s.samplesRaw));
const manifestMerged = Buffer.from(JSON.stringify(merged), "utf8");
const manifestText = Buffer.concat([manifestMerged, Buffer.from("\n", "utf8")]);
const gamesSha = sha256(gamesMerged);
const samplesSha = sha256(samplesMerged);
const manifestSha = sha256(manifestText);
mkdirSync(outAbs, { recursive: true });
writeFileSync(join(outAbs, "games.jsonl"), gamesMerged);
writeFileSync(join(outAbs, "samples.jsonl"), samplesMerged);
writeFileSync(join(outAbs, "manifest.json"), manifestText);
writeFileSync(join(outAbs, "SHA256SUMS.txt"),
  `${gamesSha}  games.jsonl\n${manifestSha}  manifest.json\n${samplesSha}  samples.jsonl\n`);
console.log(JSON.stringify({
  merged: outAbs, shards: shards.length, games: totalGames, positions: counts.positions,
  games_sha256: gamesSha, games_bytes: gamesMerged.length,
  samples_sha256: samplesSha, samples_bytes: samplesMerged.length,
  manifest_sha256: manifestSha, manifest_bytes: manifestText.length,
  first_game_index: 0, last_game_index: totalGames - 1,
}));
