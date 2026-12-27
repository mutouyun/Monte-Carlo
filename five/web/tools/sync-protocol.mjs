#!/usr/bin/env node
// five P3a · canonical protocol schema -> generated TS types + embedded runtime schema snapshot.
// Source of truth: five/protocol/schema/v1/protocol.schema.json (revision 1.0.1, C++ protocol owner).
// Usage:
//   node tools/sync-protocol.mjs          # (re)generate src/protocol/generated/*
//   node tools/sync-protocol.mjs --check  # verify generated files match canonical source, do not write
// No npm dependencies; zero-dependency generator ported from the P2 consumer verification.

import { createHash } from 'node:crypto';
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = dirname(dirname(fileURLToPath(import.meta.url))); // five/web
const FIVE_ROOT = resolve(ROOT, '..'); // five
const SCHEMA_PATH = resolve(process.env.FIVE_PROTOCOL_SCHEMA || join(FIVE_ROOT, 'protocol', 'schema', 'v1', 'protocol.schema.json'));
const OUT_DIR = join(ROOT, 'src', 'protocol', 'generated');
const TYPES_PATH = join(OUT_DIR, 'protocol-v1.ts');
const SCHEMA_TS_PATH = join(OUT_DIR, 'protocol-schema.generated.ts');
const MANIFEST_PATH = join(OUT_DIR, 'protocol-manifest.generated.ts');
const CHECK = process.argv.includes('--check');

function fail(message) {
  console.error('PROTOCOL_SYNC FAIL: ' + message);
  process.exit(1);
}

if (!existsSync(SCHEMA_PATH)) fail(`canonical schema not found: ${SCHEMA_PATH}`);
const schemaText = readFileSync(SCHEMA_PATH, 'utf8');
let schema;
try { schema = JSON.parse(schemaText); } catch (err) { fail(`canonical schema is not valid JSON: ${String(err?.message ?? err)}`); }
const schemaSha = createHash('sha256').update(schemaText, 'utf8').digest('hex');
const revisionMatch = /\(([0-9]+\.[0-9]+\.[0-9]+)/.exec(String(schema.title ?? ''));
const revision = revisionMatch ? revisionMatch[1] : 'unknown';

// ---- TS type generator (ported from P2 consumer tools/gen-ts-types.mjs) ----
function typeName(defKey) {
  if (defKey.includes('_')) {
    return defKey.split('_').map((p) => (p ? p[0].toUpperCase() + p.slice(1) : p)).join('');
  }
  return defKey[0].toUpperCase() + defKey.slice(1);
}
const literal = (v) => (v === null ? 'null' : typeof v === 'string' ? JSON.stringify(v) : String(v));
const TS_KEYWORDS = new Set([
  'break', 'case', 'catch', 'class', 'const', 'continue', 'debugger', 'default', 'delete', 'do', 'else', 'enum', 'export',
  'extends', 'false', 'finally', 'for', 'function', 'if', 'import', 'in', 'instanceof', 'new', 'null', 'return', 'super',
  'switch', 'this', 'throw', 'true', 'try', 'typeof', 'var', 'void', 'while', 'with', 'as', 'implements', 'interface', 'let',
  'package', 'private', 'protected', 'public', 'static', 'yield', 'any', 'boolean', 'constructor', 'declare', 'get', 'module',
  'require', 'number', 'set', 'string', 'symbol', 'type', 'from', 'of',
]);
function propKey(k) {
  return /^[A-Za-z_$][A-Za-z0-9_$]*$/.test(k) && !TS_KEYWORDS.has(k) ? k : JSON.stringify(k);
}
function tsType(s, indent = '') {
  if (!s || typeof s !== 'object') return 'unknown';
  if (s.$ref) return typeName(s.$ref.split('/').pop());
  if (s.oneOf) {
    const parts = [...new Set(s.oneOf.map((b) => tsType(b, indent)))];
    return parts.join(' | ') || 'unknown';
  }
  if (s.anyOf) {
    const parts = [...new Set(s.anyOf.map((b) => tsType(b, indent)))];
    return parts.join(' | ') || 'unknown';
  }
  if (s.enum) return s.enum.map(literal).join(' | ');
  if (Object.prototype.hasOwnProperty.call(s, 'const')) return literal(s.const);
  if (Array.isArray(s.type)) {
    const parts = [...new Set(s.type.map((t) => tsType({ ...s, type: t }, indent)))];
    return parts.join(' | ');
  }
  switch (s.type) {
    case 'string': return 'string';
    case 'integer':
    case 'number': return 'number';
    case 'boolean': return 'boolean';
    case 'null': return 'null';
    case 'array': return `Array<${s.items ? tsType(s.items, indent) : 'unknown'}>`;
    case 'object': {
      if (!s.properties || Object.keys(s.properties).length === 0) {
        if (s.additionalProperties && typeof s.additionalProperties === 'object') return `Record<string, ${tsType(s.additionalProperties, indent)}>`;
        return s.additionalProperties === false ? 'Record<string, never>' : 'Record<string, unknown>';
      }
      const req = new Set(s.required ?? []);
      const pad = indent + '  ';
      const lines = Object.entries(s.properties).map(([k, v]) => `${pad}${propKey(k)}${req.has(k) ? '' : '?'}: ${tsType(v, pad)};`);
      return `{\n${lines.join('\n')}\n${indent}}`;
    }
    default:
      if (s.properties) return tsType({ ...s, type: 'object' }, indent);
      return 'unknown';
  }
}

const defs = schema.$defs ?? {};
const names = Object.keys(defs);
const typesOut = [];
typesOut.push('// AUTO-GENERATED — do not edit by hand.');
typesOut.push('// Source: five/protocol/schema/v1/protocol.schema.json (canonical protocol v1, owned by C++ protocol owner)');
typesOut.push(`// Source SHA256: ${schemaSha}`);
typesOut.push(`// Schema revision: ${revision} | $id: ${schema.$id ?? '(none)'} | $defs: ${names.length}`);
typesOut.push('// Generated by five/web/tools/sync-protocol.mjs (zero-dependency). Run `npm run sync:protocol` after schema updates.');
typesOut.push('');
for (const key of names) {
  const def = defs[key];
  const name = typeName(key);
  typesOut.push(`/** $defs.${key} */`);
  if (def.type === 'object' && def.properties && Object.keys(def.properties).length > 0) {
    const req = new Set(def.required ?? []);
    const open = def.additionalProperties !== false;
    typesOut.push(`export interface ${name} {`);
    for (const [k, v] of Object.entries(def.properties)) {
      typesOut.push(`  ${propKey(k)}${req.has(k) ? '' : '?'}: ${tsType(v, '  ')};`);
    }
    if (open) typesOut.push('  [extra: string]: unknown;');
    typesOut.push('}', '');
  } else {
    typesOut.push(`export type ${name} = ${tsType(def)};`, '');
  }
}
const topVariants = Array.isArray(schema.anyOf) ? schema.anyOf : (Array.isArray(schema.oneOf) ? schema.oneOf : null);
if (topVariants) {
  const variants = topVariants.map((b) => (b.$ref ? typeName(b.$ref.split('/').pop()) : tsType(b))).filter(Boolean);
  typesOut.push('/** Top-level protocol envelope union (all schema anyOf/oneOf variants). */');
  typesOut.push(`export type ProtocolMessage = ${variants.join(' | ')};`);
  typesOut.push('');
}

const schemaTsOut = [
  '// AUTO-GENERATED — do not edit by hand.',
  '// Embedded canonical protocol schema snapshot for browser/runtime validation.',
  `// Source SHA256: ${schemaSha} | revision: ${revision}`,
  `export const PROTOCOL_SCHEMA_REVISION = ${JSON.stringify(revision)};`,
  `export const PROTOCOL_SCHEMA_SHA256 = ${JSON.stringify(schemaSha)};`,
  `export const PROTOCOL_SCHEMA: unknown = ${JSON.stringify(schema)};`,
  '',
].join('\n');

const manifestOut = [
  '// AUTO-GENERATED — do not edit by hand.',
  `export const PROTOCOL_MANIFEST = ${JSON.stringify({ source: 'five/protocol/schema/v1/protocol.schema.json', revision, sha256: schemaSha, defs: names.length, envelopeVariants: topVariants ? topVariants.length : 0 }, null, 2)} as const;`,
  '',
].join('\n');

const typesText = typesOut.join('\n');
const expected = new Map([
  [TYPES_PATH, typesText],
  [SCHEMA_TS_PATH, schemaTsOut],
  [MANIFEST_PATH, manifestOut],
]);

if (CHECK) {
  const mismatches = [];
  for (const [p, want] of expected) {
    if (!existsSync(p)) mismatches.push(`${p}: missing`);
    else if (readFileSync(p, 'utf8') !== want) mismatches.push(`${p}: out of date`);
  }
  if (mismatches.length) {
    for (const m of mismatches) console.error('PROTOCOL_SYNC MISMATCH: ' + m);
    console.error('Run `npm run sync:protocol` and review the generated diff.');
    process.exit(1);
  }
  const iface = (typesText.match(/^export interface /gm) ?? []).length;
  const aliases = (typesText.match(/^export type /gm) ?? []).length;
  console.log(`PROTOCOL_CHECK PASS revision=${revision} sha256=${schemaSha} defs=${names.length} interfaces=${iface} typeAliases=${aliases} envelopeVariants=${topVariants ? topVariants.length : 0}`);
} else {
  mkdirSync(OUT_DIR, { recursive: true });
  for (const [p, text] of expected) writeFileSync(p, text, 'utf8');
  const iface = (typesText.match(/^export interface /gm) ?? []).length;
  const aliases = (typesText.match(/^export type /gm) ?? []).length;
  console.log(`PROTOCOL_SYNC wrote ${OUT_DIR}`);
  console.log(`PROTOCOL_SYNC revision=${revision} sha256=${schemaSha} defs=${names.length} interfaces=${iface} typeAliases=${aliases} envelopeVariants=${topVariants ? topVariants.length : 0}`);
}
