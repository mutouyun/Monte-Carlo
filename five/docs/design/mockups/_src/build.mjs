import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const outDir = path.resolve(here, '..');
fs.mkdirSync(outDir, { recursive: true });

const baseCss = fs.readFileSync(path.join(here, 'base.css'), 'utf8');
const bodyHtml = fs.readFileSync(path.join(here, 'body.html'), 'utf8');
const sharedJs = fs.readFileSync(path.join(here, 'shared.js'), 'utf8');

const themeFiles = fs.readdirSync(here).filter((f) => /^theme-[abc]\.mjs$/.test(f)).sort();
for (const f of themeFiles) {
  const mod = await import(pathToFileURL(path.join(here, f)).href);
  const key = f.split('-')[1].split('.')[0].toUpperCase();
  const t = mod[key];
  const html = [
    '<!DOCTYPE html>',
    '<html lang="zh-CN">',
    '<head>',
    '<meta charset="UTF-8">',
    '<meta name="viewport" content="width=device-width, initial-scale=1.0">',
    '<title>' + t.title + '</title>',
    '<meta name="description" content="five 五子棋 · 新 UI 视觉与交互方向 v0.1 评审原型（静态 mockup，数据为示意）">',
    '<!--',
    '  five · 新 UI 视觉与交互方向 v0.1 — 可评审原型（单文件、无外部依赖）',
    '  评审用：?scene=turn|thinking|won|review|settings|fallback 切换场景；?clean=1 隐藏底部场景条。',
    '  注意：本文件只是设计评审稿，不是生产前端；所有棋局、搜索统计、候选点与模型名称均为示意数据。',
    '-->',
    '<style>',
    baseCss,
    t.css,
    '</style>',
    '</head>',
    '<body data-scene="turn">',
    bodyHtml.replace('{{BRAND_MARK}}', t.brandMark),
    '<script>',
    'window.RENDER = ' + JSON.stringify(t.render, null, 2) + ';',
    sharedJs,
    '<' + '/script>',
    '</body>',
    '</html>',
    ''
  ].join('\n');
  const out = path.join(outDir, t.id + '.html');
  fs.writeFileSync(out, html, 'utf8');
  console.log('wrote', out, '(' + Buffer.byteLength(html, 'utf8') + ' bytes)');
}
