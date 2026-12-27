// Zero-dependency validation of the canonical five protocol v1 fixtures.
// Usage (from the five/ directory):  node protocol/validate-fixtures.mjs
// Validates valid-cases -> accepted, golden-valid.ndjson -> accepted & same
// count/order, invalid-cases -> rejected. Exits non-zero on any mismatch.
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';
import { validate } from './schema/mini-schema-validator.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const readJson = (p) => JSON.parse(readFileSync(join(here, p), 'utf8'));
const schema = readJson('schema/v1/protocol.schema.json');
const validCases = readJson('fixtures/v1/valid-cases.json');
const invalidCases = readJson('fixtures/v1/invalid-cases.json');
const goldenLines = readFileSync(join(here, 'fixtures/v1/golden-valid.ndjson'), 'utf8')
  .split(/\r?\n/)
  .filter((l) => l.trim().length > 0);

let passed = 0;
let failed = 0;
const firstError = (r) => {
  const e = r.errors.find((x) => x.viaOneOfBranch) || r.errors[0];
  return e ? `${e.path} ${e.keyword}: ${e.message}` : '(no error)';
};
for (const c of validCases) {
  const r = validate(schema, c.message);
  if (r.valid) passed++;
  else {
    failed++;
    console.log('FAIL valid/' + c.name + ' -> ' + firstError(r));
  }
}
if (goldenLines.length !== validCases.length) {
  failed++;
  console.log(`FAIL golden NDJSON line count ${goldenLines.length} != valid cases ${validCases.length}`);
} else {
  passed++;
}
let goldenOk = 0;
for (let i = 0; i < goldenLines.length; i++) {
  let msg;
  try {
    msg = JSON.parse(goldenLines[i]);
  } catch (e) {
    failed++;
    console.log(`FAIL golden line ${i + 1} JSON parse: ${e.message}`);
    continue;
  }
  const r = validate(schema, msg);
  if (r.valid) goldenOk++;
  else {
    failed++;
    console.log(`FAIL golden/${validCases[i]?.name ?? i + 1} -> ${firstError(r)}`);
  }
}
if (goldenOk === goldenLines.length) passed++;
for (const c of invalidCases) {
  const r = validate(schema, c.message);
  if (!r.valid) passed++;
  else {
    failed++;
    console.log('FAIL invalid/' + c.name + ' was accepted (should be rejected)');
  }
}
console.log(`SUMMARY valid=${validCases.length} goldenLines=${goldenLines.length} invalid=${invalidCases.length} passed=${passed} failed=${failed}`);
if (failed > 0) process.exitCode = 1;
