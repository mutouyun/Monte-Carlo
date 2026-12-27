// five · 零依赖 JSON Schema 子集校验器（可行性验证用，不是完整 JSON Schema 实现）
// 支持的关键字：$ref(本地 #/$defs/...)、type、const、enum、required、properties、
// additionalProperties(boolean 或 schema)、items、minItems、maxItems、minimum、maximum、
// minLength、pattern、oneOf、anyOf、allOf。未实现 format/$dynamicRef/unevaluatedProperties 等。
// 设计：入站宽容（schema 对 object 默认 additionalProperties: true）——未知字段忽略不报错。

const hasOwn = (o, k) => Object.prototype.hasOwnProperty.call(o, k);

function deepEqual(a, b) {
  if (a === b) return true;
  if (typeof a !== typeof b || a === null || b === null) return false;
  if (typeof a !== 'object') return false;
  if (Array.isArray(a) !== Array.isArray(b)) return false;
  if (Array.isArray(a)) return a.length === b.length && a.every((v, i) => deepEqual(v, b[i]));
  const ka = Object.keys(a), kb = Object.keys(b);
  return ka.length === kb.length && ka.every((k) => hasOwn(b, k) && deepEqual(a[k], b[k]));
}

function valueType(v) {
  if (v === null) return 'null';
  if (Array.isArray(v)) return 'array';
  if (Number.isInteger(v)) return 'integer';
  return typeof v;
}

function typeMatches(expected, v) {
  const actual = valueType(v);
  if (expected === 'number') return actual === 'number' || actual === 'integer';
  return expected === actual;
}

export function validate(schema, data) {
  const root = schema;
  const errors = [];

  function fail(path, keyword, message) {
    errors.push({ path, keyword, message });
  }

  function resolveRef(ref) {
    if (typeof ref !== 'string' || !ref.startsWith('#/')) throw new Error('unsupported $ref: ' + ref);
    let cur = root;
    for (const raw of ref.slice(2).split('/')) {
      const key = decodeURIComponent(raw).replace(/~1/g, '/').replace(/~0/g, '~');
      cur = cur == null ? undefined : cur[key];
      if (cur === undefined) throw new Error('unresolvable $ref: ' + ref);
    }
    return cur;
  }

  function run(sub, value, path) {
    if (sub === true || sub === undefined || sub === null) return true;
    if (sub === false) { fail(path, 'false', 'schema is false'); return false; }
    let ok = true;

    if (sub.$ref !== undefined) {
      ok = run(resolveRef(sub.$ref), value, path) && ok;
    }

    if (hasOwn(sub, 'const')) {
      if (!deepEqual(value, sub.const)) { fail(path, 'const', 'expected const ' + JSON.stringify(sub.const)); ok = false; }
    }
    if (Array.isArray(sub.enum)) {
      if (!sub.enum.some((e) => deepEqual(value, e))) { fail(path, 'enum', 'expected one of ' + JSON.stringify(sub.enum)); ok = false; }
    }
    if (sub.type !== undefined) {
      const types = Array.isArray(sub.type) ? sub.type : [sub.type];
      if (!types.some((t) => typeMatches(t, value))) {
        fail(path, 'type', 'expected type ' + types.join('|') + ', got ' + valueType(value));
        return false;
      }
    }

    if (Array.isArray(sub.oneOf)) {
      let matches = 0;
      let bestErrors = null;
      for (const branch of sub.oneOf) {
        const mark = errors.length;
        const good = run(branch, value, path);
        const branchErrors = errors.slice(mark);
        errors.length = mark; // 分支探测不保留错误
        if (good) matches++;
        else if (bestErrors === null || branchErrors.length < bestErrors.length) bestErrors = branchErrors;
      }
      if (matches !== 1) {
        fail(path, 'oneOf', 'expected exactly 1 matching branch, got ' + matches);
        if (matches === 0 && bestErrors) {
          // 诊断用：附带最接近分支的前几条错误（不改变 valid 判定）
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
        if (good) matches++;
      }
      if (matches < 1) { fail(path, 'anyOf', 'no branch matched'); ok = false; }
    }
    if (Array.isArray(sub.allOf)) {
      for (const branch of sub.allOf) ok = run(branch, value, path) && ok;
    }

    if (value !== null && typeof value === 'object' && !Array.isArray(value)) {
      if (Array.isArray(sub.required)) {
        for (const key of sub.required) {
          if (!hasOwn(value, key)) { fail(path, 'required', 'missing required property ' + key); ok = false; }
        }
      }
      if (sub.properties && typeof sub.properties === 'object') {
        for (const [key, propSchema] of Object.entries(sub.properties)) {
          if (hasOwn(value, key)) ok = run(propSchema, value[key], path + '.' + key) && ok;
        }
      }
      if (sub.additionalProperties === false && sub.properties && typeof sub.properties === 'object') {
        for (const key of Object.keys(value)) {
          if (!hasOwn(sub.properties, key)) { fail(path + '.' + key, 'additionalProperties', 'unknown property not allowed'); ok = false; }
        }
      } else if (sub.additionalProperties && typeof sub.additionalProperties === 'object') {
        for (const key of Object.keys(value)) {
          if (!sub.properties || !hasOwn(sub.properties, key)) {
            ok = run(sub.additionalProperties, value[key], path + '.' + key) && ok;
          }
        }
      }
    }

    if (Array.isArray(value)) {
      if (sub.items && typeof sub.items === 'object') {
        for (let i = 0; i < value.length; i++) ok = run(sub.items, value[i], path + '[' + i + ']') && ok;
      }
      if (typeof sub.minItems === 'number' && value.length < sub.minItems) {
        fail(path, 'minItems', 'expected at least ' + sub.minItems + ' items'); ok = false;
      }
      if (typeof sub.maxItems === 'number' && value.length > sub.maxItems) {
        fail(path, 'maxItems', 'expected at most ' + sub.maxItems + ' items'); ok = false;
      }
    }

    if (typeof value === 'number') {
      if (typeof sub.minimum === 'number' && value < sub.minimum) { fail(path, 'minimum', 'expected >= ' + sub.minimum); ok = false; }
      if (typeof sub.maximum === 'number' && value > sub.maximum) { fail(path, 'maximum', 'expected <= ' + sub.maximum); ok = false; }
    }

    if (typeof value === 'string') {
      if (typeof sub.minLength === 'number' && value.length < sub.minLength) {
        fail(path, 'minLength', 'expected length >= ' + sub.minLength); ok = false;
      }
      if (typeof sub.pattern === 'string' && !(new RegExp(sub.pattern).test(value))) {
        fail(path, 'pattern', 'expected to match /' + sub.pattern + '/'); ok = false;
      }
    }

    return ok;
  }

  const valid = run(schema, data, '$');
  return { valid, errors };
}
