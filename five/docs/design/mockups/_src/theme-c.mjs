export const C = {
  id: 'direction-c-instrument',
  title: '方向 C · 玄夜 Instrument — five 设计方向 v0.1',
  brandMark: '5',
  css: `
/* ===== Direction C · 玄夜 Instrument — ink-blue instrument / cyan data / brass win ===== */
:root {
  color-scheme: dark;
  --bg: #090D13;
  --app-bg:
    radial-gradient(900px 640px at 12% -12%, rgba(76, 140, 180, .20) 0%, rgba(76, 140, 180, 0) 62%),
    radial-gradient(820px 620px at 102% 112%, rgba(232, 179, 92, .10) 0%, rgba(232, 179, 92, 0) 62%),
    linear-gradient(160deg, #0C1118 0%, #080B10 100%);
  --title-bg: rgba(10, 14, 20, .84);
  --text: #E9F0F7;
  --muted: #8595A8;
  --faint: #5E6D80;
  --line: rgba(150, 185, 220, .13);
  --panel: #121A24;
  --panel-2: #0F161F;
  --accent: #6FD3E8;
  --accent-2: #3E9BB8;
  --accent-soft: rgba(111, 211, 232, .10);
  --ok: #5DD39E;
  --warn: #E8B35C;
  --warn-soft: rgba(232, 179, 92, .08);
  --row-current: rgba(111, 211, 232, .08);
  --side: 384px;
  --ws-gap: 24px;
  --ws-pad: 20px 26px 18px;
  --sans: "Noto Sans SC", "Microsoft YaHei UI", "Microsoft YaHei", "PingFang SC", system-ui, sans-serif;
  --mono: "JetBrains Mono", "Cascadia Mono", Consolas, "Courier New", monospace;
}
.app::before {
  content: ""; position: absolute; inset: 0; z-index: 0; pointer-events: none; opacity: .8;
  background-image:
    linear-gradient(rgba(140, 190, 230, .035) 1px, transparent 1px),
    linear-gradient(90deg, rgba(140, 190, 230, .035) 1px, transparent 1px);
  background-size: 40px 40px;
  -webkit-mask-image: radial-gradient(ellipse 80% 70% at 45% 42%, black 0%, transparent 78%);
  mask-image: radial-gradient(ellipse 80% 70% at 45% 42%, black 0%, transparent 78%);
}
.titlebar { border-bottom-color: rgba(150, 185, 220, .10); backdrop-filter: blur(14px); }
.brand { gap: 10px; }
.brand-mark {
  width: 32px; height: 32px; border-radius: 9px; font-family: var(--mono); font-weight: 700; font-size: 17px;
  background: linear-gradient(145deg, #1D2C3C, #0B1119); color: #9FE9F5;
  border: 1px solid rgba(111, 211, 232, .38);
  box-shadow: 0 0 20px -8px rgba(111, 211, 232, .65), inset 0 1px 0 rgba(255, 255, 255, .08);
}
.brand-word { font-family: var(--mono); font-weight: 600; font-size: 16px; letter-spacing: .24em; color: #E9F0F7; text-transform: uppercase; }
.brand-tag { border-left: 1px solid rgba(150, 185, 220, .16); color: #6B7C90; letter-spacing: .26em; font-size: 10px; }
.nav { gap: 0; }
.nav-item { height: 100%; border-radius: 0; padding: 0 16px; font-size: 12.5px; letter-spacing: .12em; color: #74879B; }
.nav-item:hover { color: #C7D5E4; }
.nav-item.active { color: #E9F0F7; font-weight: 600; }
.nav-item.active::after {
  left: 16px; right: 16px; bottom: 0; width: auto; transform: none; height: 2px;
  background: linear-gradient(90deg, #6FD3E8, #98A6FF);
  box-shadow: 0 0 14px rgba(111, 211, 232, .65);
}
.engine-chip {
  background: rgba(255, 255, 255, .03); border-color: rgba(150, 185, 220, .14); color: #8DA0B4;
  border-radius: 7px; height: 28px; font-size: 11px; letter-spacing: .02em;
}
.engine-dot { background: #5DD39E; box-shadow: 0 0 0 3px rgba(93, 211, 158, .10), 0 0 10px rgba(93, 211, 158, .55); }
.engine-level { color: #DCE7F1; }
.engine-chip.is-fallback { border-color: rgba(232, 179, 92, .32); background: rgba(232, 179, 92, .08); color: #E8B35C; }
.engine-chip.is-fallback .engine-dot { background: #E8B35C; box-shadow: 0 0 0 3px rgba(232, 179, 92, .12), 0 0 10px rgba(232, 179, 92, .5); }
.wctl i { opacity: .5; }
.rule-name { font-weight: 600; font-size: 13.5px; letter-spacing: .06em; color: #DCE7F1; }
.rule-meta { font-family: var(--mono); font-size: 10.5px; color: #74879B; letter-spacing: .02em; }
.live-chip { color: #9FE9F5; background: rgba(111, 211, 232, .08); border-color: rgba(111, 211, 232, .30); font-family: var(--mono); font-size: 10px; letter-spacing: .06em; }
.live-chip i { background: #6FD3E8; box-shadow: 0 0 8px rgba(111, 211, 232, .8); }
.head-btn { background: rgba(255, 255, 255, .03); border-color: rgba(150, 185, 220, .18); color: #93A5B8; }
.head-btn:hover { background: rgba(255, 255, 255, .06); border-color: rgba(111, 211, 232, .4); color: #C9F7FF; }
.move-count { color: #74879B; font-size: 10.5px; letter-spacing: .04em; }
.board-frame {
  padding: 12px; border-radius: 20px; background: linear-gradient(145deg, #1D2836 0%, #0B1118 55%, #070B10 100%);
  border: 1px solid rgba(130, 185, 225, .22);
  box-shadow: 0 40px 80px -36px rgba(0, 0, 0, .92), 0 0 64px -26px rgba(111, 211, 232, .35), inset 0 1px 0 rgba(255, 255, 255, .08);
}
.board-frame::before { inset: 6px; border-radius: 15px; border: 1px solid rgba(232, 179, 92, .22); }
#board { border-radius: 11px; }
.board-hints { color: #5E6D80; }
kbd { background: rgba(255, 255, 255, .03); border-color: rgba(150, 185, 220, .16); color: #8595A8; }
.review-controls { background: rgba(16, 23, 32, .86); border-color: rgba(150, 185, 220, .13); border-radius: 12px; }
.pbtn { background: rgba(255, 255, 255, .03); border-color: rgba(150, 185, 220, .14); color: #93A5B8; }
.pbtn:hover { color: #C9F7FF; border-color: rgba(111, 211, 232, .4); }
.play-label b { color: #DCE7F1; }
.card {
  background: linear-gradient(180deg, rgba(20, 29, 40, .90), rgba(14, 21, 30, .86));
  border: 1px solid rgba(140, 180, 220, .11); border-radius: 14px; padding: 16px;
  box-shadow: 0 24px 44px -30px rgba(0, 0, 0, .85), inset 0 1px 0 rgba(255, 255, 255, .04);
  backdrop-filter: blur(10px);
}
.eyebrow { font-family: var(--mono); font-size: 10px; font-weight: 600; letter-spacing: .18em; color: #687B90; }
.muted { color: #74879B; }
.tag { border-color: rgba(150, 185, 220, .16); color: #8595A8; }
.tag.live { color: #9FE9F5; border-color: rgba(111, 211, 232, .30); background: rgba(111, 211, 232, .08); }
.tag.live i { background: #6FD3E8; box-shadow: 0 0 8px rgba(111, 211, 232, .8); }
.status-card { position: relative; overflow: hidden; }
.status-card::before {
  content: ""; position: absolute; left: 0; top: 0; right: 0; height: 1px;
  background: linear-gradient(90deg, rgba(111, 211, 232, .55), rgba(111, 211, 232, 0));
}
.turn-badge { background: rgba(111, 211, 232, .08); border-color: rgba(111, 211, 232, .28); color: #9FE9F5; font-family: var(--mono); font-size: 10px; letter-spacing: .06em; }
.status-title { font-family: var(--sans); font-weight: 700; font-size: 27px; letter-spacing: .01em; margin: 10px 0 5px; color: #EEF5FC; }
.status-sub { color: #8DA0B4; font-size: 12px; }
.players { border-top: 1px dashed rgba(150, 185, 220, .14); font-size: 11.5px; }
.thinking-line { border-top: 1px dashed rgba(150, 185, 220, .14); font-size: 11.5px; }
.dots i { background: #6FD3E8; }
.stone-dot.black { background: radial-gradient(circle at 35% 30%, #7D8FA4, #0E141C 72%); box-shadow: 0 1px 2px rgba(0, 0, 0, .5), 0 0 0 1px rgba(140, 200, 235, .18); }
.stone-dot.white { background: radial-gradient(circle at 35% 30%, #FFFFFF, #C7D3DF 78%); box-shadow: 0 0 8px rgba(255, 255, 255, .18); }
.stats { gap: 8px; margin: 12px 0 4px; }
.stat { background: rgba(255, 255, 255, .025); border: 1px solid rgba(150, 185, 220, .08); border-radius: 10px; padding: 9px 10px 8px; }
.stat b { font-size: 18px; color: #EEF5FC; font-weight: 600; }
.stat span { font-size: 10px; color: #74879B; letter-spacing: .04em; }
.cands { gap: 8px; }
.cand-bar { height: 4px; border-radius: 2px; background: rgba(255, 255, 255, .07); }
.cand-bar i { background: linear-gradient(90deg, #3E9BB8, #8FE3F2); border-radius: 2px; box-shadow: 0 0 10px rgba(111, 211, 232, .35); }
.cand-rank { border-color: rgba(150, 185, 220, .2); border-radius: 5px; color: #8595A8; background: rgba(255, 255, 255, .02); }
.cand-row.best .cand-rank { background: rgba(111, 211, 232, .14); border-color: rgba(111, 211, 232, .5); color: #C9F7FF; }
.cand-coord { color: #DCE7F1; }
.cand-q { color: #74879B; }
.cand-visits { color: #DCE7F1; }
.btn { border-radius: 8px; letter-spacing: .02em; font-weight: 600; }
.btn kbd { color: inherit; border-color: currentColor; }
.btn.primary {
  background: linear-gradient(180deg, #7AD9ED, #4FB3CE); color: #062029;
  box-shadow: 0 10px 24px -12px rgba(79, 179, 206, .7), inset 0 1px 0 rgba(255, 255, 255, .3);
}
.btn.primary:hover { background: linear-gradient(180deg, #8AE1F3, #58BCD7); }
.btn.accent { background: rgba(111, 211, 232, .10); border-color: rgba(111, 211, 232, .34); color: #9FE9F5; }
.btn.accent:hover { background: rgba(111, 211, 232, .16); }
.btn.outline { background: rgba(255, 255, 255, .03); border-color: rgba(150, 185, 220, .18); color: #C7D5E4; }
.btn.outline:hover { background: rgba(255, 255, 255, .06); border-color: rgba(150, 185, 220, .32); }
.btn.ghost { color: #8595A8; }
.btn.ghost:hover { background: rgba(255, 255, 255, .05); color: #E9F0F7; }
.btn:disabled:hover { background: rgba(255, 255, 255, .03); }
.result-card, .sidebar .card.result-card {
  background: linear-gradient(135deg, rgba(38, 32, 20, .88), rgba(21, 25, 29, .90));
  border: 1px solid rgba(232, 179, 92, .32);
  box-shadow: 0 22px 46px -28px rgba(0, 0, 0, .9), inset 3px 0 0 rgba(232, 179, 92, .65);
}
.seal-win {
  width: 48px; height: 48px; border: 1px solid rgba(232, 179, 92, .6); border-radius: 8px; color: #F2C57A;
  background: rgba(232, 179, 92, .08); font-family: var(--serif); font-weight: 900; font-size: 26px;
  transform: rotate(-4deg); box-shadow: inset 0 0 0 3px rgba(232, 179, 92, .06);
}
.result-copy .eyebrow { color: #B99B6B; }
.result-copy h2 { font-family: var(--sans); font-weight: 700; font-size: 25px; color: #F6EDE0; letter-spacing: .02em; }
.result-copy p { color: #A79880; }
.result-actions .btn.primary { background: linear-gradient(180deg, #EBC07A, #D9A450); color: #20180A; box-shadow: 0 10px 24px -12px rgba(217, 164, 80, .6), inset 0 1px 0 rgba(255, 255, 255, .3); }
.result-actions .btn.ghost { background: rgba(255, 255, 255, .04); border-color: rgba(232, 179, 92, .22); color: #E6D6BA; }
.analysis-card .tag { color: #B99B6B; border-color: rgba(232, 179, 92, .28); }
.eval-bar { background: rgba(255, 255, 255, .08); border-radius: 2px; }
.eval-bar i { background: linear-gradient(90deg, #3E9BB8, #8FE3F2); border-radius: 2px; box-shadow: 0 0 12px rgba(111, 211, 232, .4); }
.eval-legend { color: #8595A8; }
.eval-legend b { color: #E9F0F7; }
.eval-curve { background: rgba(255, 255, 255, .03); color: #6FD3E8; border: 1px solid rgba(150, 185, 220, .08); }
.curve-meta { color: #5E6D80; }
.keymove { background: rgba(232, 179, 92, .08); border: 1px solid rgba(232, 179, 92, .2); color: #E6D6BA; }
.keymove b, .keymove .eyebrow { color: #F0BE6A; }
.moves { gap: 1px; }
.move-row { border-radius: 7px; }
.move-row.current { background: rgba(111, 211, 232, .07); box-shadow: inset 2px 0 0 rgba(111, 211, 232, .7); }
.move-row.next { border-color: rgba(150, 185, 220, .18); opacity: .62; }
.ply { color: #5E6D80; }
.coord { color: #DCE7F1; }
.by { color: #74879B; }
.notice { border: 1px solid rgba(232, 179, 92, .3); background: rgba(232, 179, 92, .08); color: #D8BE93; }
.notice-ic { background: #E8B35C; color: #231A09; }
.notice b { color: #F2D7A6; }
.notice p { color: #B39F82; }
.linkbtn { color: #E8B35C; }
.modal-backdrop { background: rgba(3, 6, 10, .62); backdrop-filter: blur(5px); }
.dialog {
  background: linear-gradient(180deg, #131B25, #0D131B); border: 1px solid rgba(140, 180, 220, .16); border-radius: 16px;
  box-shadow: 0 40px 90px -30px rgba(0, 0, 0, .9), 0 0 80px -44px rgba(111, 211, 232, .4);
}
.dialog-head { border-bottom-color: rgba(150, 185, 220, .1); }
.dialog-head h2 { font-family: var(--sans); font-weight: 700; font-size: 22px; color: #EEF5FC; letter-spacing: .02em; }
.icon-btn { color: #8595A8; }
.icon-btn:hover { background: rgba(255, 255, 255, .06); color: #EEF5FC; }
.settings-tabs { background: rgba(255, 255, 255, .02); border-right-color: rgba(150, 185, 220, .1); }
.stab { color: #8595A8; border-radius: 8px; font-size: 12.5px; }
.stab:hover { background: rgba(255, 255, 255, .04); color: #DCE7F1; }
.stab.active { background: rgba(111, 211, 232, .10); color: #9FE9F5; font-weight: 600; box-shadow: inset 2px 0 0 rgba(111, 211, 232, .6); }
.cap-note { border: 1px dashed rgba(150, 185, 220, .18); color: #74879B; background: rgba(255, 255, 255, .015); }
code { background: rgba(255, 255, 255, .06); color: #C9D8E6; }
.set-label { color: #DCE7F1; }
.set-label .hint { color: #5E6D80; }
.select, .field input, .field select { background: rgba(255, 255, 255, .04); border-color: rgba(150, 185, 220, .16); color: #DCE7F1; border-radius: 7px; }
.field > span { color: #8595A8; }
.field em { color: #5E6D80; }
.field-note { color: #74879B; }
.seg button { background: rgba(255, 255, 255, .03); border-color: rgba(150, 185, 220, .16); color: #93A5B8; border-radius: 7px; }
.seg button:hover { color: #E9F0F7; border-color: rgba(150, 185, 220, .3); }
.seg button.on {
  background: rgba(111, 211, 232, .14); border-color: rgba(111, 211, 232, .5); color: #C9F7FF;
  box-shadow: 0 0 20px -8px rgba(111, 211, 232, .55);
}
.warn-note { background: rgba(232, 179, 92, .08); border-color: rgba(232, 179, 92, .22); color: #D8BE93; }
.engine-row { background: rgba(255, 255, 255, .025); border-color: rgba(150, 185, 220, .1); }
.engine-row b { color: #DCE7F1; }
.engine-row span { color: #74879B; }
.ok-dot { background: #5DD39E; box-shadow: 0 0 0 3px rgba(93, 211, 158, .10), 0 0 10px rgba(93, 211, 158, .5); }
.badge { border-color: rgba(111, 211, 232, .35); color: #9FE9F5; }
.badge.soft { border-color: rgba(150, 185, 220, .16); color: #8595A8; }
.switch span { background: rgba(150, 185, 220, .2); }
.switch span::after { background: #E9F0F7; }
.switch input:checked + span { background: #3E9BB8; }
.check { color: #93A5B8; }
.check input { accent-color: #6FD3E8; }
.dialog-foot { background: rgba(255, 255, 255, .02); border-top-color: rgba(150, 185, 220, .1); }
.foot-note { color: #74879B; }
`
  ,
  render: {
    margin: 0.088,
    grain: 'slate',
    woodBase: '#101923',
    woodHi: '#223244',
    woodLo: '#0A1018',
    lightAt: [0.34, 0.2],
    grainDark: 'rgba(3, 7, 12, 0.4)',
    grainLight: 'rgba(90, 150, 195, 0.06)',
    vignette: 'rgba(0, 0, 0, 0.46)',
    grid: 'rgba(158, 196, 228, 0.34)',
    gridW: 0.022,
    outerBold: true,
    star: 'rgba(226, 184, 110, 0.82)',
    starR: 0.08,
    label: 'rgba(138, 165, 190, 0.85)',
    labelFont: '"JetBrains Mono",Consolas,monospace',
    labelWeight: 500,
    labelScale: 0.33,
    stoneR: 0.455,
    black: { hi: '#7A8EA6', mid: '#222D3A', lo: '#06090D', rim: 'rgba(150,200,235,0.22)', edgeLight: 'rgba(130,210,240,0.55)' },
    white: { hi: '#FFFFFF', mid: '#EEF5FC', lo: '#B4C5D6', stroke: 'rgba(255,255,255,0.25)' },
    shadow: 'rgba(0, 0, 0, 0.62)',
    shadowBlur: 0.2,
    shadowDy: 0.09,
    marker: '#F0B24A',
    markerRing: 'rgba(10,16,24,0.85)',
    markerR: 0.08,
    cand: '#6FD3E8',
    candSoft: 'rgba(111,211,232,0.4)',
    candFillStrong: 'rgba(111,211,232,0.12)',
    candText: '#9FE9F5',
    candTextSoft: 'rgba(111,211,232,0.62)',
    win: '#F0B24A',
    winGlow: 'rgba(240,178,74,0.45)',
    winRing: '#F0B24A',
    numFont: '"JetBrains Mono",Consolas,monospace',
    numOnBlack: '#E7F1FA',
    numOnWhite: '#16212C'
  }
};
