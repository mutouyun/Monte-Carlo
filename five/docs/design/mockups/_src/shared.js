/* five · UI direction mockups — shared scene logic & Canvas 2D board renderer (v0.1) */
(function () {
  'use strict';

  const R = window.RENDER;
  const N = 15;
  const LETTERS = 'ABCDEFGHIJKLMNO'.split('');
  const STARS = [[3, 3], [11, 3], [7, 7], [3, 11], [11, 11]];

  /* Illustrative game: human = black, AI = white. Data is static mock data, not engine output. */
  const BASE = [[7, 7], [8, 8], [6, 7], [7, 6], [8, 7], [6, 8]];
  const THINKING = BASE.concat([[5, 7]]);
  const WON = THINKING.concat([[4, 7], [9, 7]]);
  const WIN_LINE = [[5, 7], [6, 7], [7, 7], [8, 7], [9, 7]];
  const CANDS = {
    thinking: [
      { x: 4, y: 7, visits: 512, q: 0.62 },
      { x: 9, y: 7, visits: 388, q: 0.58 },
      { x: 9, y: 8, visits: 97, q: 0.49 }
    ],
    review: [
      { x: 9, y: 7, visits: 812, q: 0.96 },
      { x: 9, y: 8, visits: 64, q: 0.60 },
      { x: 5, y: 8, visits: 38, q: 0.57 }
    ]
  };
  const SCENES = ['turn', 'thinking', 'won', 'review', 'settings', 'fallback'];
  const MOVES = {
    turn: BASE,
    thinking: THINKING,
    won: WON,
    review: WON.slice(0, 8),
    settings: BASE,
    fallback: BASE
  };
  const STATUS = {
    turn: { eyebrow: '当前局面', badge: '你的回合', title: '轮到你落子', sub: '你执黑 · 轮到黑方', chip: '经典 MCTS', level: '中级' },
    thinking: { eyebrow: 'AI 行棋', badge: '思考中', title: 'AI 正在思考', sub: '白棋 · AI 正在计算第 8 手', chip: '经典 MCTS', level: '中级' },
    review: { eyebrow: '复盘', badge: '终局', title: '复盘分析', sub: '第 8 手 / 共 9 手', chip: '经典 MCTS', level: '中级' },
    settings: { eyebrow: '当前局面', badge: '你的回合', title: '轮到你落子', sub: '你执黑 · 轮到黑方', chip: '经典 MCTS', level: '中级' },
    fallback: { eyebrow: '当前局面', badge: '你的回合', title: '轮到你落子', sub: '你执黑 · 轮到黑方', chip: '已回退 · 经典 MCTS', level: '', fallback: true }
  };
  const ARIA = {
    turn: '15 路五子棋棋盘：第 6 手后，轮到黑方（你）落子',
    thinking: '15 路五子棋棋盘：第 7 手后，白方 AI 正在思考',
    won: '15 路五子棋棋盘：黑棋第 9 手 J8 形成五连，黑方获胜',
    review: '15 路五子棋棋盘复盘：第 8 手后局面，黑方候选 J8 可形成五连',
    settings: '15 路五子棋棋盘：设置对话框已打开',
    fallback: '15 路五子棋棋盘：第 6 手后，已回退到经典 MCTS，轮到黑方'
  };

  const params = new URLSearchParams(location.search);
  const clean = params.get('clean') === '1';
  if (clean) document.body.classList.add('clean');
  let scene = SCENES.indexOf(params.get('scene')) >= 0 ? params.get('scene') : 'turn';
  let hover = null;

  const $ = function (sel) { return document.querySelector(sel); };
  const $$ = function (sel) { return Array.prototype.slice.call(document.querySelectorAll(sel)); };
  const canvas = $('#board');
  const ctx = canvas.getContext('2d');

  function cname(x, y) { return LETTERS[x] + (y + 1); }
  function stoneOf(ply) { return ply % 2 === 1 ? 'black' : 'white'; }

  /* ---------- DOM sync ---------- */

  function renderMoves() {
    const list = $('#movesList');
    if (!list) return;
    const moves = MOVES[scene] || [];
    const html = moves.map(function (m, i) {
      const ply = i + 1;
      const color = stoneOf(ply);
      const cur = i === moves.length - 1 && scene !== 'settings';
      return '<li class="move-row' + (cur ? ' current' : '') + '">' +
        '<span class="ply">' + String(ply).padStart(2, '0') + '</span>' +
        '<span class="stone-dot ' + color + '"></span>' +
        '<span class="coord">' + cname(m[0], m[1]) + '</span>' +
        '<span class="by">' + (color === 'black' ? '你' : 'AI') + '</span>' +
        '</li>';
    });
    if (scene === 'review') {
      html.push('<li class="move-row next"><span class="ply">09</span><span class="stone-dot black"></span><span class="coord">J8</span><span class="by">关键手 · 五连</span></li>');
    }
    list.innerHTML = html.join('');
    const total = $('#moveTotal');
    if (total) total.textContent = scene === 'review' ? '8 / 9 手' : moves.length + ' 手';
  }

  function renderCands(sel, list) {
    const el = $(sel);
    if (!el) return;
    const max = Math.max.apply(null, list.map(function (c) { return c.visits; }));
    el.innerHTML = list.map(function (c, i) {
      const pct = Math.round(c.visits / max * 100);
      return '<div class="cand-row' + (i === 0 ? ' best' : '') + '">' +
        '<span class="cand-rank">' + (i + 1) + '</span>' +
        '<span class="cand-coord">' + cname(c.x, c.y) + '</span>' +
        '<span class="cand-bar"><i style="width:' + pct + '%"></i></span>' +
        '<span class="cand-q">' + Math.round(c.q * 100) + '%</span>' +
        '<span class="cand-visits">' + c.visits + '</span>' +
        '</div>';
    }).join('');
  }

  function setScene(next) {
    if (SCENES.indexOf(next) < 0) return;
    scene = next;
    hover = null;
    document.body.dataset.scene = scene;

    $$('[data-if]').forEach(function (el) {
      el.hidden = el.dataset.if.split(/\s+/).indexOf(scene) < 0;
    });

    const navKey = scene === 'review' ? 'review' : scene === 'settings' ? 'settings' : 'play';
    $$('[data-nav]').forEach(function (b) {
      const on = b.dataset.nav === navKey;
      b.classList.toggle('active', on);
      if (on) b.setAttribute('aria-current', 'page'); else b.removeAttribute('aria-current');
    });

    $$('[data-scene-btn]').forEach(function (b) {
      b.classList.toggle('on', b.dataset.sceneBtn === scene);
    });

    const st = STATUS[scene] || STATUS.turn;
    const chip = $('#engineChip');
    if (chip) {
      chip.classList.toggle('is-fallback', !!st.fallback);
      const txt = $('#engineText'); if (txt) txt.textContent = st.chip;
      const lvl = $('#engineLevel'); if (lvl) lvl.textContent = st.level;
    }
    const map = {
      statusEyebrow: st.eyebrow, turnBadge: st.badge, statusTitle: st.title, statusSub: st.sub
    };
    Object.keys(map).forEach(function (id) { const el = $('#' + id); if (el) el.textContent = map[id]; });

    const mc = $('#moveCount');
    if (mc) {
      const moves = MOVES[scene] || [];
      mc.textContent = scene === 'review' ? '第 8 / 9 手' : '第 ' + moves.length + ' 手';
    }

    renderMoves();
    if (scene === 'thinking') renderCands('#candsThinking', CANDS.thinking);
    if (scene === 'review') renderCands('#candsReview', CANDS.review);

    const thinking = scene === 'thinking';
    const u = $('#btnUndo'); const h = $('#btnHint');
    if (u) u.disabled = thinking;
    if (h) h.disabled = thinking;

    canvas.setAttribute('aria-label', ARIA[scene] || ARIA.turn);

    const list = $('#movesList');
    if (list) list.scrollTop = list.scrollHeight;

    draw();
  }

  /* ---------- Canvas 2D board ---------- */

  let geo = null;

  function resize() {
    const rect = canvas.getBoundingClientRect();
    if (rect.width < 10) { geo = null; return; }
    const dpr = Math.min(window.devicePixelRatio || 1, 2.5);
    const w = Math.round(rect.width);
    const bw = Math.round(w * dpr);
    if (canvas.width !== bw || canvas.height !== bw) { canvas.width = bw; canvas.height = bw; }
    geo = { S: w, M: w * R.margin, sp: (w - 2 * w * R.margin) / (N - 1) };
  }

  function px(x) { return geo.M + x * geo.sp; }
  function py(y) { return geo.M + y * geo.sp; }

  function mulberry32(a) {
    return function () {
      a |= 0; a = a + 0x6D2B79F5 | 0;
      let t = Math.imul(a ^ a >>> 15, 1 | a);
      t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t;
      return ((t ^ t >>> 14) >>> 0) / 4294967296;
    };
  }

  function drawBackground() {
    const S = geo.S;
    ctx.save();
    ctx.fillStyle = R.woodBase;
    ctx.fillRect(0, 0, S, S);
    const g = ctx.createRadialGradient(S * R.lightAt[0], S * R.lightAt[1], S * 0.04, S * 0.5, S * 0.5, S * 0.86);
    g.addColorStop(0, R.woodHi);
    g.addColorStop(1, R.woodLo);
    ctx.fillStyle = g;
    ctx.fillRect(0, 0, S, S);

    if (R.grain === 'wood' || R.grain === 'birch') {
      const rng = mulberry32(20261227);
      const count = R.grain === 'birch' ? 46 : 34;
      for (let i = 0; i < count; i++) {
        const y0 = rng() * S;
        const amp = S * (0.004 + rng() * 0.012);
        const freq = 0.6 + rng() * 1.8;
        ctx.strokeStyle = i % 4 === 0 ? R.grainLight : R.grainDark;
        ctx.lineWidth = Math.max(0.5, S * (0.0005 + rng() * 0.0018));
        ctx.beginPath();
        for (let x = -10; x <= S + 10; x += S / 40) {
          const yy = y0 + Math.sin((x / S) * Math.PI * 2 * freq + i * 1.3) * amp + Math.sin((x / S) * Math.PI * 0.7 + i) * amp * 0.6;
          if (x === -10) ctx.moveTo(x, yy); else ctx.lineTo(x, yy);
        }
        ctx.stroke();
      }
      if (R.grain === 'birch') {
        const rng2 = mulberry32(88);
        for (let i = 0; i < 14; i++) {
          const x0 = rng2() * S;
          ctx.strokeStyle = R.grainDark;
          ctx.lineWidth = Math.max(0.5, S * 0.0008);
          ctx.beginPath();
          ctx.moveTo(x0, 0); ctx.lineTo(x0 + (rng2() - 0.5) * S * 0.04, S);
          ctx.stroke();
        }
      }
    } else if (R.grain === 'slate') {
      const rng = mulberry32(7);
      for (let i = 0; i < 70; i++) {
        const x = rng() * S, y = rng() * S, r = S * (0.002 + rng() * 0.02);
        const gg = ctx.createRadialGradient(x, y, 0, x, y, r);
        gg.addColorStop(0, i % 2 ? R.grainLight : R.grainDark);
        gg.addColorStop(1, 'rgba(0,0,0,0)');
        ctx.fillStyle = gg;
        ctx.beginPath(); ctx.arc(x, y, r, 0, Math.PI * 2); ctx.fill();
      }
    }

    const v = ctx.createRadialGradient(S / 2, S / 2, S * 0.3, S / 2, S / 2, S * 0.78);
    v.addColorStop(0, 'rgba(0,0,0,0)');
    v.addColorStop(1, R.vignette);
    ctx.fillStyle = v;
    ctx.fillRect(0, 0, S, S);
    ctx.restore();
  }

  function drawGrid() {
    const S = geo.S, M = geo.M, sp = geo.sp;
    ctx.save();
    ctx.strokeStyle = R.grid;
    ctx.lineWidth = Math.max(0.7, sp * R.gridW);
    ctx.lineCap = 'butt';
    for (let i = 0; i < N; i++) {
      const p = M + i * sp;
      if (R.outerBold && (i === 0 || i === N - 1)) ctx.lineWidth = Math.max(1, sp * R.gridW * 1.6);
      else ctx.lineWidth = Math.max(0.7, sp * R.gridW);
      ctx.beginPath(); ctx.moveTo(M, p); ctx.lineTo(S - M, p); ctx.stroke();
      ctx.beginPath(); ctx.moveTo(p, M); ctx.lineTo(p, S - M); ctx.stroke();
    }
    ctx.fillStyle = R.star;
    STARS.forEach(function (pt, idx) {
      ctx.beginPath();
      ctx.arc(px(pt[0]), py(pt[1]), sp * (idx === 2 ? R.starR : R.starR * 0.82), 0, Math.PI * 2);
      ctx.fill();
    });
    ctx.fillStyle = R.label;
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    ctx.font = R.labelWeight + ' ' + Math.max(9, sp * R.labelScale) + 'px ' + R.labelFont;
    for (let i = 0; i < N; i++) {
      ctx.fillText(LETTERS[i], px(i), py(0) - sp * 0.74);
      ctx.fillText(String(i + 1), px(0) - sp * 0.74, py(i));
    }
    ctx.restore();
  }

  function drawStone(x, y, color, opts) {
    opts = opts || {};
    const cx = px(x), cy = py(y);
    const r = geo.sp * R.stoneR;
    const alpha = opts.alpha == null ? 1 : opts.alpha;
    const pal = color === 'black' ? R.black : R.white;
    ctx.save();
    ctx.globalAlpha = alpha;
    if (!opts.ghost) {
      ctx.shadowColor = R.shadow;
      ctx.shadowBlur = geo.sp * R.shadowBlur;
      ctx.shadowOffsetX = geo.sp * 0.035;
      ctx.shadowOffsetY = geo.sp * R.shadowDy;
    }
    const g = ctx.createRadialGradient(cx - r * 0.34, cy - r * 0.38, r * 0.06, cx, cy, r * 1.05);
    g.addColorStop(0, pal.hi);
    g.addColorStop(0.5, pal.mid);
    g.addColorStop(1, pal.lo);
    ctx.fillStyle = g;
    ctx.beginPath(); ctx.arc(cx, cy, r, 0, Math.PI * 2); ctx.fill();
    ctx.shadowColor = 'transparent';
    ctx.shadowBlur = 0;
    ctx.shadowOffsetX = 0;
    ctx.shadowOffsetY = 0;
    if (pal.rim) {
      ctx.strokeStyle = pal.rim;
      ctx.lineWidth = Math.max(0.8, geo.sp * 0.03);
      ctx.beginPath(); ctx.arc(cx, cy, r - geo.sp * 0.02, 0, Math.PI * 2); ctx.stroke();
    }
    if (color === 'white' && R.white.stroke) {
      ctx.strokeStyle = R.white.stroke;
      ctx.lineWidth = Math.max(0.8, geo.sp * 0.028);
      ctx.beginPath(); ctx.arc(cx, cy, r - geo.sp * 0.015, 0, Math.PI * 2); ctx.stroke();
    }
    if (color === 'black' && R.black.edgeLight) {
      const eg = ctx.createLinearGradient(cx - r, cy - r, cx + r, cy + r);
      eg.addColorStop(0, 'rgba(255,255,255,0)');
      eg.addColorStop(1, R.black.edgeLight);
      ctx.strokeStyle = eg;
      ctx.lineWidth = Math.max(1, geo.sp * 0.05);
      ctx.beginPath(); ctx.arc(cx, cy, r - geo.sp * 0.025, Math.PI * 0.1, Math.PI * 0.9); ctx.stroke();
    }
    ctx.restore();
  }

  function drawMarker(x, y) {
    const cx = px(x), cy = py(y);
    const r = geo.sp * R.markerR;
    ctx.save();
    ctx.fillStyle = R.marker;
    ctx.beginPath(); ctx.arc(cx, cy, r, 0, Math.PI * 2); ctx.fill();
    if (R.markerRing) {
      ctx.strokeStyle = R.markerRing;
      ctx.lineWidth = Math.max(1, geo.sp * 0.035);
      ctx.beginPath(); ctx.arc(cx, cy, r + geo.sp * 0.05, 0, Math.PI * 2); ctx.stroke();
    }
    ctx.restore();
  }

  function drawCandidate(c, rank) {
    const cx = px(c.x), cy = py(c.y);
    const r = geo.sp * 0.36;
    const top = rank === 1;
    ctx.save();
    ctx.fillStyle = top ? R.candFillStrong : 'rgba(0,0,0,0)';
    ctx.beginPath(); ctx.arc(cx, cy, r, 0, Math.PI * 2); ctx.fill();
    ctx.strokeStyle = top ? R.cand : R.candSoft;
    ctx.lineWidth = Math.max(1, geo.sp * (top ? 0.07 : 0.045));
    ctx.beginPath(); ctx.arc(cx, cy, r, 0, Math.PI * 2); ctx.stroke();
    ctx.fillStyle = top ? R.candText : R.candTextSoft;
    ctx.font = (top ? '700 ' : '600 ') + (geo.sp * 0.34) + 'px ' + R.numFont;
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    ctx.fillText(String(rank), cx, cy + geo.sp * 0.02);
    ctx.restore();
  }

  function drawWinLine() {
    const a = [px(WIN_LINE[0][0]), py(WIN_LINE[0][1])];
    const b = [px(WIN_LINE[4][0]), py(WIN_LINE[4][1])];
    ctx.save();
    ctx.strokeStyle = R.win;
    ctx.lineWidth = geo.sp * 0.085;
    ctx.lineCap = 'round';
    ctx.shadowColor = R.winGlow;
    ctx.shadowBlur = geo.sp * 0.7;
    ctx.globalAlpha = 0.92;
    ctx.beginPath(); ctx.moveTo(a[0], a[1]); ctx.lineTo(b[0], b[1]); ctx.stroke();
    ctx.restore();
  }

  function drawWinRings() {
    ctx.save();
    WIN_LINE.forEach(function (pt) {
      ctx.strokeStyle = R.winRing;
      ctx.lineWidth = Math.max(1.2, geo.sp * 0.055);
      ctx.beginPath(); ctx.arc(px(pt[0]), py(pt[1]), geo.sp * (R.stoneR + 0.06), 0, Math.PI * 2); ctx.stroke();
    });
    ctx.fillStyle = R.win;
    [WIN_LINE[0], WIN_LINE[4]].forEach(function (pt) {
      ctx.beginPath(); ctx.arc(px(pt[0]), py(pt[1]), geo.sp * 0.095, 0, Math.PI * 2); ctx.fill();
    });
    ctx.restore();
  }

  function drawNumbers() {
    const moves = MOVES[scene] || [];
    ctx.save();
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    ctx.font = '700 ' + (geo.sp * 0.36) + 'px ' + R.numFont;
    moves.forEach(function (m, i) {
      const color = stoneOf(i + 1);
      ctx.fillStyle = color === 'black' ? R.numOnBlack : R.numOnWhite;
      ctx.fillText(String(i + 1), px(m[0]), py(m[1]) + geo.sp * 0.02);
    });
    ctx.restore();
  }

  function occupied(x, y) {
    const moves = MOVES[scene] || [];
    return moves.some(function (m) { return m[0] === x && m[1] === y; });
  }

  function draw() {
    if (!geo) resize();
    if (!geo) return;
    const S = geo.S;
    const k = canvas.width / S;
    ctx.setTransform(k, 0, 0, k, 0, 0);
    ctx.clearRect(0, 0, S, S);
    drawBackground();
    drawGrid();
    if (scene === 'won') drawWinLine();
    const moves = MOVES[scene] || [];
    moves.forEach(function (m, i) { drawStone(m[0], m[1], stoneOf(i + 1)); });
    if (scene === 'thinking') CANDS.thinking.forEach(function (c, i) { drawCandidate(c, i + 1); });
    if (scene === 'review') CANDS.review.forEach(function (c, i) { drawCandidate(c, i + 1); });
    if (scene === 'won') drawWinRings();
    if (scene === 'turn' || scene === 'thinking' || scene === 'won' || scene === 'fallback') {
      const last = moves[moves.length - 1];
      if (last) drawMarker(last[0], last[1]);
    }
    if (scene === 'review') drawNumbers();
    if (hover && (scene === 'turn' || scene === 'fallback')) {
      drawStone(hover.x, hover.y, 'black', { alpha: 0.42, ghost: true });
    }
  }

  function hitPoint(ev) {
    const rect = canvas.getBoundingClientRect();
    const S = rect.width;
    const M = S * R.margin;
    const sp = (S - 2 * M) / (N - 1);
    const cx = ev.clientX - rect.left;
    const cy = ev.clientY - rect.top;
    const x = Math.round((cx - M) / sp);
    const y = Math.round((cy - M) / sp);
    if (x < 0 || x > 14 || y < 0 || y > 14) return null;
    const dx = cx - (M + x * sp), dy = cy - (M + y * sp);
    if (Math.hypot(dx, dy) > sp * 0.55) return null;
    return { x: x, y: y };
  }

  canvas.addEventListener('pointermove', function (ev) {
    if (scene !== 'turn' && scene !== 'fallback') return;
    const p = hitPoint(ev);
    const next = p && !occupied(p.x, p.y) ? p : null;
    if ((next && hover && next.x === hover.x && next.y === hover.y) || (!next && !hover)) return;
    hover = next;
    draw();
  });
  canvas.addEventListener('pointerleave', function () {
    if (hover) { hover = null; draw(); }
  });

  /* ---------- Wiring ---------- */

  $$('[data-nav]').forEach(function (b) {
    b.addEventListener('click', function () {
      const n = b.dataset.nav;
      setScene(n === 'review' ? 'review' : n === 'settings' ? 'settings' : 'turn');
    });
  });
  $$('[data-scene-btn]').forEach(function (b) {
    b.addEventListener('click', function () { setScene(b.dataset.sceneBtn); });
  });
  $$('[data-action]').forEach(function (b) {
    b.addEventListener('click', function () {
      const a = b.dataset.action;
      setScene(a === 'review' ? 'review' : a === 'settings' ? 'settings' : 'turn');
    });
  });
  [
    ['#btnCancel', 'turn'], ['#dlgCancel', 'turn'], ['#dlgClose', 'turn'], ['#dlgSave', 'turn']
  ].forEach(function (pair) {
    const el = $(pair[0]);
    if (el) el.addEventListener('click', function () { setScene(pair[1]); });
  });
  $$('.stab').forEach(function (btn) {
    btn.addEventListener('click', function () {
      $$('.stab').forEach(function (b) {
        const on = b === btn;
        b.classList.toggle('active', on);
        if (on) b.setAttribute('aria-current', 'true'); else b.removeAttribute('aria-current');
      });
      $$('[data-pane]').forEach(function (p) { p.hidden = p.dataset.pane !== btn.dataset.tab; });
    });
  });
  $$('.seg').forEach(function (seg) {
    seg.addEventListener('click', function (ev) {
      const btn = ev.target.closest('button');
      if (!btn || !seg.contains(btn)) return;
      Array.prototype.forEach.call(seg.querySelectorAll('button'), function (b) { b.classList.toggle('on', b === btn); });
    });
  });
  document.addEventListener('keydown', function (ev) {
    if (ev.key === 'Escape') {
      if (scene === 'settings' || scene === 'thinking') setScene('turn');
    }
  });

  const ro = new ResizeObserver(function () { resize(); draw(); });
  ro.observe(canvas);
  window.addEventListener('resize', function () { resize(); draw(); });
  if (document.fonts && document.fonts.ready) {
    document.fonts.ready.then(function () { resize(); draw(); });
  }

  setScene(scene);
})();
