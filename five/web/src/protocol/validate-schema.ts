// Zero-dependency JSON Schema subset validator (ported from the P2 consumer verification).
// Supported keywords: $ref (local #/$defs/...), type, const, enum, required, properties,
// additionalProperties (boolean or schema), items, minItems, maxItems, minimum, maximum,
// minLength, pattern, oneOf, anyOf, allOf.
// Not implemented: format, $dynamicRef, unevaluatedProperties, etc.
// Inbound policy is permissive when the canonical schema allows additional properties (unknown fields ignored).

export interface SchemaValidationError {
  path: string;
  keyword: string;
  message: string;
  viaOneOfBranch?: boolean;
}

export interface SchemaValidationResult {
  valid: boolean;
  errors: SchemaValidationError[];
}

type SchemaNode = Record<string, unknown>;
type JsonValue = null | boolean | number | string | JsonValue[] | { [key: string]: JsonValue };

const hasOwn = (o: object, k: string): boolean => Object.prototype.hasOwnProperty.call(o, k);

function deepEqual(a: unknown, b: unknown): boolean {
  if (a === b) return true;
  if (typeof a !== typeof b || a === null || b === null) return false;
  if (typeof a !== 'object' || typeof b !== 'object') return false;
  if (Array.isArray(a) !== Array.isArray(b)) return false;
  if (Array.isArray(a) && Array.isArray(b)) {
    return a.length === b.length && a.every((v, i) => deepEqual(v, b[i]));
  }
  const ao = a as Record<string, unknown>;
  const bo = b as Record<string, unknown>;
  const ka = Object.keys(ao);
  const kb = Object.keys(bo);
  return ka.length === kb.length && ka.every((k) => hasOwn(bo, k) && deepEqual(ao[k], bo[k]));
}

function valueType(v: unknown): string {
  if (v === null) return 'null';
  if (Array.isArray(v)) return 'array';
  if (Number.isInteger(v)) return 'integer';
  return typeof v;
}

function typeMatches(expected: string, v: unknown): boolean {
  const actual = valueType(v);
  if (expected === 'number') return actual === 'number' || actual === 'integer';
  return expected === actual;
}

function isRecord(v: unknown): v is Record<string, unknown> {
  return v !== null && typeof v === 'object' && !Array.isArray(v);
}

export function validate(schema: unknown, data: unknown): SchemaValidationResult {
  const root = schema as SchemaNode;
  const errors: SchemaValidationError[] = [];

  function fail(path: string, keyword: string, message: string): void {
    errors.push({ path, keyword, message });
  }

  function resolveRef(ref: unknown): unknown {
    if (typeof ref !== 'string' || !ref.startsWith('#/')) throw new Error('unsupported $ref: ' + String(ref));
    let cur: unknown = root;
    for (const raw of ref.slice(2).split('/')) {
      const key = decodeURIComponent(raw).replace(/~1/g, '/').replace(/~0/g, '~');
      cur = cur == null || typeof cur !== 'object' ? undefined : (cur as SchemaNode)[key];
      if (cur === undefined) throw new Error('unresolvable $ref: ' + ref);
    }
    return cur;
  }

  function run(subIn: unknown, value: unknown, path: string): boolean {
    if (subIn === true || subIn === undefined || subIn === null) return true;
    if (subIn === false) {
      fail(path, 'false', 'schema is false');
      return false;
    }
    if (typeof subIn !== 'object' || Array.isArray(subIn)) {
      fail(path, 'schema', 'invalid schema node');
      return false;
    }
    const sub = subIn as SchemaNode;
    let ok = true;

    if (sub.$ref !== undefined) {
      ok = run(resolveRef(sub.$ref), value, path) && ok;
    }

    if (hasOwn(sub, 'const')) {
      if (!deepEqual(value, sub.const)) {
        fail(path, 'const', 'expected const ' + JSON.stringify(sub.const));
        ok = false;
      }
    }
    if (Array.isArray(sub.enum)) {
      if (!sub.enum.some((e) => deepEqual(value, e))) {
        fail(path, 'enum', 'expected one of ' + JSON.stringify(sub.enum));
        ok = false;
      }
    }
    if (sub.type !== undefined) {
      const types = Array.isArray(sub.type) ? sub.type : [sub.type];
      const stringTypes = types.filter((t): t is string => typeof t === 'string');
      if (!stringTypes.some((t) => typeMatches(t, value))) {
        fail(path, 'type', 'expected type ' + stringTypes.join('|') + ', got ' + valueType(value));
        return false;
      }
    }

    if (Array.isArray(sub.oneOf)) {
      let matches = 0;
      let bestErrors: SchemaValidationError[] | null = null;
      for (const branch of sub.oneOf) {
        const mark = errors.length;
        const good = run(branch, value, path);
        const branchErrors = errors.slice(mark);
        errors.length = mark;
        if (good) matches += 1;
        else if (bestErrors === null || branchErrors.length < bestErrors.length) bestErrors = branchErrors;
      }
      if (matches !== 1) {
        fail(path, 'oneOf', 'expected exactly 1 matching branch, got ' + matches);
        if (matches === 0 && bestErrors) {
          for (const e of bestErrors.slice(0, 3)) errors.push({ ...e, viaOneOfBranch: true });
        }
        ok = false;
      }
    }
    if (Array.isArray(sub.anyOf)) {
      let matches = 0;
      for (const branch of sub.anyOf) {
        const mark = errors.length;
        const good = run(branch, value, path);
        errors.length = mark;
        if (good) matches += 1;
      }
      if (matches < 1) {
        fail(path, 'anyOf', 'no branch matched');
        ok = false;
      }
    }
    if (Array.isArray(sub.allOf)) {
      for (const branch of sub.allOf) ok = run(branch, value, path) && ok;
    }

    if (isRecord(value)) {
      if (Array.isArray(sub.required)) {
        for (const key of sub.required) {
          if (typeof key === 'string' && !hasOwn(value, key)) {
            fail(path, 'required', 'missing required property ' + key);
            ok = false;
          }
        }
      }
      if (isRecord(sub.properties)) {
        for (const [key, propSchema] of Object.entries(sub.properties)) {
          if (hasOwn(value, key)) ok = run(propSchema, value[key], path + '.' + key) && ok;
        }
      }
      if (sub.additionalProperties === false && isRecord(sub.properties)) {
        for (const key of Object.keys(value)) {
          if (!hasOwn(sub.properties, key)) {
            fail(path + '.' + key, 'additionalProperties', 'unknown property not allowed');
            ok = false;
          }
        }
      } else if (sub.additionalProperties && typeof sub.additionalProperties === 'object') {
        for (const key of Object.keys(value)) {
          if (!isRecord(sub.properties) || !hasOwn(sub.properties, key)) {
            ok = run(sub.additionalProperties, value[key], path + '.' + key) && ok;
          }
        }
      }
    }

    if (Array.isArray(value)) {
      if (sub.items && typeof sub.items === 'object') {
        for (let i = 0; i < value.length; i += 1) ok = run(sub.items, value[i], path + '[' + i + ']') && ok;
      }
      if (typeof sub.minItems === 'number' && value.length < sub.minItems) {
        fail(path, 'minItems', 'expected at least ' + sub.minItems + ' items');
        ok = false;
      }
      if (typeof sub.maxItems === 'number' && value.length > sub.maxItems) {
        fail(path, 'maxItems', 'expected at most ' + sub.maxItems + ' items');
        ok = false;
      }
    }

    if (typeof value === 'number') {
      if (typeof sub.minimum === 'number' && value < sub.minimum) {
        fail(path, 'minimum', 'expected >= ' + sub.minimum);
        ok = false;
      }
      if (typeof sub.maximum === 'number' && value > sub.maximum) {
        fail(path, 'maximum', 'expected <= ' + sub.maximum);
        ok = false;
      }
    }

    if (typeof value === 'string') {
      if (typeof sub.minLength === 'number' && value.length < sub.minLength) {
        fail(path, 'minLength', 'expected length >= ' + sub.minLength);
        ok = false;
      }
      if (typeof sub.pattern === 'string' && !new RegExp(sub.pattern).test(value)) {
        fail(path, 'pattern', 'expected to match /' + sub.pattern + '/');
        ok = false;
      }
    }

    return ok;
  }

  const valid = run(root, data, '$');
  return { valid, errors };
}

/** Convenience helper for tests/fixtures expecting JSON-serializable data. */
export function assertValidJsonValue(value: unknown): asserts value is JsonValue {
  validate({}, value);
}
