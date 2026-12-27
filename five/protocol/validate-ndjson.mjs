// Validate captured protocol output lines against the canonical schema.
// Usage: node protocol/validate-ndjson.mjs <file.ndjson> [--allow-unknown-events]
// Every non-empty line must be valid JSON and match the schema. Lines whose
// top-level message is an unknown event (kind=evt, name not in the schema) may
// be skipped when --allow-unknown-events is passed (client policy: log + ignore).
import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { validate } from './schema/mini-schema-validator.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const schema = JSON.parse(readFileSync(join(here, 'schema/v1/protocol.schema.json'), 'utf8'));
const args = process.argv.slice(2);
const file = args.find((a) => !a.startsWith('--'));
const allowUnknownEvents = args.includes('--allow-unknown-events');
if (!file) {
  console.error('usage: node protocol/validate-ndjson.mjs <file.ndjson> [--allow-unknown-events]');
  process.exit(2);
}
const lines = readFileSync(file, 'utf8').split(/\r?\n/).filter((l) => l.trim().length > 0);
let ok = 0;
let failed = 0;
let skipped = 0;
const knownEvents = new Set(
  Object.keys(schema.$defs || {}).filter((k) => k.startsWith('evt_')).map((k) => k.slice(4)),
);
for (let i = 0; i < lines.length; i++) {
  let msg;
  try {
    msg = JSON.parse(lines[i]);
  } catch (e) {
    failed++;
    console.log(`FAIL line ${i + 1} JSON: ${e.message}`);
    continue;
  }
  if (allowUnknownEvents && msg.kind === 'evt' && typeof msg.name === 'string' && !knownEvents.has(msg.name)) {
    skipped++;
    continue;
  }
  const r = validate(schema, msg);
  if (r.valid) ok++;
  else {
    failed++;
    const e = r.errors.find((x) => x.viaOneOfBranch) || r.errors[0];
    console.log(`FAIL line ${i + 1}: ${e ? e.path + ' ' + e.keyword + ': ' + e.message : 'invalid'}`);
  }
}
console.log(`NDJSON SUMMARY lines=${lines.length} valid=${ok} skippedUnknownEvents=${skipped} failed=${failed}`);
if (failed > 0) process.exitCode = 1;
