export const A = {
  id: 'direction-a-ink',
  title: '方向 A · 墨韵 Kaya — five 设计方向 v0.1（推荐）',
  brandMark: '五',
  css: `
/* ===== Direction A · 墨韵 Kaya — warm paper / kaya wood / vermilion seal ===== */
:root {
  --bg: #ECE5D7;
  --app-bg:
    radial-gradient(1100px 760px at 14% -12%, #FBF7EE 0%, rgba(251, 247, 238, 0) 56%),
    radial-gradient(900px 700px at 102% 112%, #E3D6BF 0%, rgba(227, 214, 191, 0) 60%),
    linear-gradient(152deg, #F2ECDF 0%, #EAE2D2 100%);
  --title-bg: rgba(249, 245, 236, .88);
  --text: #2B2520;
  --muted: #7A6E5E;
  --faint: #A29682;
  --line: rgba(94, 72, 44, .16);
  --panel: #FAF6EE;
  --panel-2: #F3ECDF;
  --accent: #B23A2C;
  --accent-2: #962D21;
  --accent-soft: rgba(178, 58, 44, .09);
  --ok: #4E7A56;
  --warn: #B7791F;
  --warn-soft: rgba(183, 121, 31, .1);
  --row-current: rgba(178, 58, 44, .08);
  --serif: "Noto Serif SC", "Source Han Serif SC", "Songti SC", "SimSun", serif;
  --side: 372px;
  --ws-gap: 26px;
  --ws-pad: 20px 26px 18px;
}
.app::before {
  content: ""; position: absolute; inset: 0; z-index: 0; pointer-events: none; opacity: .5;
  background-image: url("data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' width='180' height='180'%3E%3Cfilter id='n'%3E%3CfeTurbulence type='fractalNoise' baseFrequency='0.9' numOctaves='2' stitchTiles='stitch'/%3E%3CfeColorMatrix values='0 0 0 0 0.4 0 0 0 0 0.32 0 0 0 0 0.22 0 0 0 0.05 0'/%3E%3C/filter%3E%3Crect width='100%25' height='100%25' filter='url(%23n)'/%3E%3C/svg%3E");
}
.titlebar { backdrop-filter: blur(12px); background: linear-gradient(180deg, rgba(252, 248, 241, .94), rgba(247, 242, 233, .82)); }
.brand-mark {
  background: linear-gradient(145deg, #C24837, #9B2F23);
  box-shadow: 0 2px 6px rgba(140, 40, 28, .28), inset 0 0 0 1px rgba(255, 230, 200, .28);
}
.brand-word { font-family: var(--serif); font-weight: 700; font-size: 23px; letter-spacing: .02em; }
.nav-item { border-radius: 999px; }
.nav-item.active::after { bottom: -11px; }
.engine-chip { background: rgba(255, 252, 245, .58); }
.rule-name { font-family: var(--serif); font-size: 15px; letter-spacing: .06em; }
.rule-meta { color: var(--muted); }
.board-frame { box-shadow: 0 1px 0 rgba(255, 235, 205, .22) inset, 0 34px 60px -34px rgba(48, 30, 12, .78), 0 10px 22px -16px rgba(48, 30, 12, .5); }
.card { background: linear-gradient(180deg, rgba(253, 250, 244, .95), rgba(250, 246, 238, .88)); }
.status-card { background: linear-gradient(160deg, rgba(254, 251, 244, .97), rgba(244, 235, 221, .92)); }
.status-title { font-family: var(--serif); }
.status-card .eyebrow { font-family: var(--mono); letter-spacing: .14em; }
.moves-card { padding-bottom: 10px; }
.move-row.current { box-shadow: inset 2px 0 0 var(--accent); }
.review-controls { background: linear-gradient(180deg, rgba(253, 250, 244, .95), rgba(248, 243, 234, .9)); }
.pbtn { background: rgba(255, 252, 245, .6); }
.dialog { background: linear-gradient(180deg, #FCF9F2, #F7F1E6); }
.dialog-head h2 { font-family: var(--serif); }
.cap-note code { background: rgba(94, 72, 44, .08); }
.notice { border-radius: 12px; }
.foot-note { color: var(--muted); }
`
  ,
  render: {
    margin: 0.086,
    grain: 'wood',
    woodBase: '#D9AE70',
    woodHi: '#EED1A0',
    woodLo: '#CF9C55',
    lightAt: [0.32, 0.2],
    grainDark: 'rgba(102, 64, 24, 0.085)',
    grainLight: 'rgba(255, 244, 218, 0.10)',
    vignette: 'rgba(74, 42, 10, 0.20)',
    grid: 'rgba(74, 52, 26, 0.64)',
    gridW: 0.024,
    outerBold: true,
    star: 'rgba(66, 44, 20, 0.86)',
    starR: 0.085,
    label: 'rgba(96, 68, 36, 0.88)',
    labelFont: '"Noto Sans SC","Microsoft YaHei",sans-serif',
    labelWeight: 500,
    labelScale: 0.36,
    stoneR: 0.455,
    black: { hi: '#706A61', mid: '#2A2622', lo: '#0C0B09', rim: 'rgba(255,255,255,0.10)' },
    white: { hi: '#FFFFFF', mid: '#F5F0E6', lo: '#C9BFAE', stroke: 'rgba(110,92,68,0.42)' },
    shadow: 'rgba(58, 36, 12, 0.42)',
    shadowBlur: 0.16,
    shadowDy: 0.08,
    marker: '#BE3F2E',
    markerRing: 'rgba(255,247,232,0.85)',
    markerR: 0.085,
    cand: '#B23A2C',
    candSoft: 'rgba(150,60,44,0.55)',
    candFillStrong: 'rgba(178,58,44,0.16)',
    candText: '#B23A2C',
    candTextSoft: 'rgba(150,60,44,0.6)',
    win: '#D9412B',
    winGlow: 'rgba(217,65,43,0.45)',
    winRing: '#C63F2C',
    numFont: '"JetBrains Mono",Consolas,monospace',
    numOnBlack: '#F4E9D4',
    numOnWhite: '#3A2E20'
  }
};
