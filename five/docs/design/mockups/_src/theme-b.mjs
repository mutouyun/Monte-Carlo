export const B = {
  id: 'direction-b-studio',
  title: '方向 B · 澄明 Studio — five 设计方向 v0.1',
  brandMark: '5',
  css: `
/* ===== Direction B · 澄明 Studio — white studio / cool grey / cobalt accent ===== */
:root {
  --bg: #F4F5F7;
  --app-bg:
    radial-gradient(900px 520px at 18% -12%, #FFFFFF 0%, rgba(255, 255, 255, 0) 60%),
    linear-gradient(162deg, #F6F7F9 0%, #EDF0F4 100%);
  --title-bg: rgba(255, 255, 255, .94);
  --text: #14171C;
  --muted: #667080;
  --faint: #98A1AE;
  --line: #E5E8EE;
  --panel: #FFFFFF;
  --panel-2: #F7F8FA;
  --accent: #2F5BFF;
  --accent-2: #2447D8;
  --accent-soft: rgba(47, 91, 255, .08);
  --ok: #0E9F6E;
  --warn: #C27803;
  --warn-soft: rgba(194, 120, 3, .09);
  --row-current: rgba(47, 91, 255, .07);
  --side: 364px;
  --ws-gap: 22px;
  --ws-pad: 20px 24px 18px;
}
.app::before {
  content: ""; position: absolute; inset: 0; z-index: 0; pointer-events: none; opacity: .55;
  background-image: radial-gradient(circle, rgba(22, 34, 60, .12) 1px, transparent 1.4px);
  background-size: 26px 26px;
  -webkit-mask-image: radial-gradient(ellipse 90% 80% at 30% 30%, black 0%, transparent 78%);
  mask-image: radial-gradient(ellipse 90% 80% at 30% 30%, black 0%, transparent 78%);
}
.titlebar { background: rgba(255, 255, 255, .94); border-bottom-color: var(--line); }
.brand { gap: 9px; }
.brand-mark {
  width: 32px; height: 32px; border-radius: 10px; font-family: var(--sans); font-weight: 800; font-size: 18px;
  background: linear-gradient(145deg, #4672FF, #2447D8); color: #fff;
  box-shadow: 0 6px 14px -8px rgba(47, 91, 255, .7), inset 0 1px 0 rgba(255, 255, 255, .25);
}
.brand-word { font-family: var(--sans); font-weight: 800; font-size: 21px; letter-spacing: -.02em; }
.brand-tag {
  border: 0; padding: 2px 8px; margin-left: 2px; border-radius: 6px; background: #F1F3F7;
  color: #7A8494; font-size: 10.5px; letter-spacing: .14em; font-weight: 500;
}
.nav { background: #F0F2F6; height: 38px; padding: 4px; border-radius: 12px; gap: 2px; }
.nav-item { height: 30px; padding: 0 18px; border-radius: 9px; font-size: 13px; letter-spacing: 0; }
.nav-item.active { background: #FFFFFF; color: #101318; font-weight: 700; box-shadow: 0 1px 2px rgba(16, 24, 40, .08), 0 1px 3px rgba(16, 24, 40, .05); }
.nav-item.active::after { content: none; }
.engine-chip { background: #F6F8FB; border-color: #E5E8EE; border-radius: 10px; color: #4B5563; height: 30px; font-size: 11.5px; }
.engine-chip.is-fallback { border-color: #F1D9AE; background: #FFF8EB; color: #8A5A10; }
.engine-level { color: #14171C; }
.wctl i { opacity: .5; }
.rule-name { font-size: 13.5px; font-weight: 700; }
.rule-meta { font-size: 11.5px; color: var(--muted); }
.live-chip { color: #2F5BFF; background: rgba(47, 91, 255, .07); border-color: rgba(47, 91, 255, .2); font-weight: 600; }
.live-chip i { background: #2F5BFF; }
.head-btn { background: #FFFFFF; border-color: #E1E5EC; color: #667080; }
.head-btn:hover { background: #F8FAFC; border-color: #B9C2D0; color: #14171C; }
.board-frame {
  padding: 9px 9px 10px; border-radius: 16px; background: #FFFFFF; border: 1px solid #E3E6EC;
  box-shadow: 0 26px 48px -30px rgba(16, 24, 40, .32), 0 2px 6px rgba(16, 24, 40, .05);
}
.board-frame::before { display: none; }
#board { border-radius: 9px; }
.board-hints { color: #98A1AE; }
kbd { background: #FFFFFF; border-color: #E1E5EC; color: #667080; }
.review-controls { background: #FFFFFF; border-color: var(--line); border-radius: 12px; }
.pbtn { background: #F7F8FA; border-color: #E7EAF0; border-radius: 8px; }
.pbtn:hover { border-color: #C8D0DB; }
.sidebar {
  background: #FFFFFF; border: 1px solid var(--line); border-radius: 16px; padding: 18px 18px 16px;
  gap: 0; box-shadow: 0 20px 44px -34px rgba(16, 24, 40, .35);
}
.card {
  background: transparent; border: 0; border-bottom: 1px solid var(--line); border-radius: 0;
  padding: 14px 0; box-shadow: none;
}
.status-card { padding-top: 2px; }
.card:last-of-type { border-bottom: 0; }
.eyebrow { font-family: var(--mono); font-size: 10px; letter-spacing: .12em; color: var(--faint); font-weight: 600; }
.status-top .eyebrow { font-family: var(--mono); }
.turn-badge { background: #F0F3FF; border-color: rgba(47, 91, 255, .18); color: #2F5BFF; font-weight: 600; }
.status-title { font-family: var(--sans); font-weight: 800; font-size: 27px; letter-spacing: -.015em; margin: 9px 0 4px; }
.status-sub { font-size: 12.5px; color: var(--muted); }
.players { border-top: 1px solid var(--line); margin-top: 13px; padding-top: 12px; font-size: 11.5px; }
.thinking-line { border-top: 1px solid var(--line); margin-top: 12px; padding-top: 12px; font-size: 11.5px; }
.dots i { background: #2F5BFF; }
.thinking-card { padding-top: 13px; }
.thinking-card .stats { grid-template-columns: repeat(4, minmax(0, 1fr)); gap: 7px; margin: 11px 0 2px; }
.thinking-card .stat { background: #F7F8FA; border-radius: 10px; padding: 8px 9px 7px; }
.thinking-card .stat b { font-size: 14.5px; font-weight: 700; letter-spacing: -.04em; }
.thinking-card .stat b small { font-size: 9px; margin-left: 1px; }
.thinking-card .stat span { font-size: 9.5px; color: #7B8595; }
.tag { font-family: var(--mono); border-color: #E3E7EE; color: #7A8494; border-radius: 6px; padding: 2px 7px; }
.tag.live { color: #2F5BFF; border-color: rgba(47, 91, 255, .24); background: rgba(47, 91, 255, .06); }
.tag.live i { background: #2F5BFF; }
.cands { gap: 6px; }
.cand-bar { height: 4px; border-radius: 2px; background: #EDF0F5; }
.cand-bar i { background: linear-gradient(90deg, #2447D8, #5B82FF); border-radius: 2px; }
.cand-rank { border-radius: 6px; border-color: #E1E5EC; color: #7B8595; }
.cand-row.best .cand-rank { background: #2F5BFF; border-color: #2F5BFF; color: #FFFFFF; }
.cand-q { color: #7B8595; }
.btn { border-radius: 9px; letter-spacing: 0; font-weight: 600; }
.btn.primary { background: linear-gradient(180deg, #4470FF, #2F5BFF); color: #FFFFFF; box-shadow: 0 8px 18px -10px rgba(47, 91, 255, .75), inset 0 1px 0 rgba(255, 255, 255, .2); }
.btn.primary:hover { background: linear-gradient(180deg, #4F7AFF, #2A52EA); }
.btn.accent { background: #2F5BFF; border-color: #2F5BFF; color: #FFFFFF; box-shadow: 0 8px 16px -10px rgba(47, 91, 255, .7); }
.btn.accent:hover { background: #2447D8; }
.btn.outline { background: #FFFFFF; border-color: #DDE2EA; color: #1D2430; }
.btn.outline:hover { border-color: #B9C2D0; background: #F8FAFC; }
.btn.ghost { color: #667080; }
.btn.ghost:hover { background: #F3F5F8; color: #14171C; }
.btn:disabled:hover { background: #FFFFFF; }
.actions { padding-top: 12px; gap: 8px; }
.review-actions { padding-top: 12px; gap: 8px; }
.review-actions .btn.ghost { background: #F7F8FA; border-color: #E5E8EE; }
.moves-card { padding-top: 12px; padding-bottom: 0; max-height: 320px; border-bottom: 0; }
.moves { gap: 1px; margin-top: 6px; }
.move-row { padding: 6px 8px; border-radius: 7px; }
.move-row.current { box-shadow: none; }
.move-row.next { border-color: #DDE2EA; opacity: .6; }
.result-card, .sidebar .card.result-card {
  background: linear-gradient(180deg, #F8FAFF, #F1F5FF); border: 1px solid #DCE4FF; border-radius: 12px;
  padding: 16px; margin: 2px 0 8px; box-shadow: none;
}
.seal-win {
  width: 46px; height: 46px; border: 0; border-radius: 10px; background: #0E9F6E; color: #FFFFFF;
  font-family: var(--sans); font-weight: 800; font-size: 23px; transform: none;
  box-shadow: 0 6px 14px -8px rgba(14, 159, 110, .65);
}
.result-copy h2 { font-family: var(--sans); font-weight: 800; font-size: 24px; letter-spacing: -.01em; }
.result-actions .btn.ghost { background: #FFFFFF; border-color: #DDE2EA; color: #374151; }
.analysis-card { padding-top: 14px; }
.eval-bar { background: #EDF0F5; }
.eval-bar i { background: linear-gradient(90deg, #14171C, #5A6474); }
.eval-curve { background: #F7F8FA; color: #2F5BFF; }
.keymove { background: rgba(47, 91, 255, .07); color: #1F2A44; border-radius: 8px; }
.keymove b, .keymove .eyebrow { color: #2F5BFF; }
.notice { border-radius: 10px; border-color: #F1D9AE; background: #FFF8EB; color: #8A5A10; margin-bottom: 10px; }
.notice-ic { background: #C27803; }
.notice b { color: #5C3A04; }
.notice p { color: #8A5A10; }
.linkbtn { color: #2F5BFF; }
.modal-backdrop { background: rgba(17, 24, 39, .32); }
.dialog { background: #FFFFFF; border-color: #E5E8EE; border-radius: 16px; box-shadow: 0 32px 70px -24px rgba(16, 24, 40, .42); }
.dialog-head { border-bottom-color: #ECEFF3; }
.dialog-head h2 { font-family: var(--sans); font-weight: 800; font-size: 22px; letter-spacing: -.01em; }
.icon-btn:hover { background: #F3F5F8; }
.settings-tabs { background: #FAFBFC; border-right-color: #ECEFF3; }
.stab { border-radius: 8px; font-size: 13px; }
.stab.active { background: #EEF3FF; color: #2F5BFF; }
.cap-note { border: 1px dashed #DCE1E9; background: #FFFFFF; border-radius: 8px; }
code { background: #F1F3F7; }
.select, .field input, .field select { background: #FFFFFF; border-color: #DDE2EA; border-radius: 8px; }
.seg button { background: #FFFFFF; border-color: #DDE2EA; border-radius: 8px; }
.seg button:hover { border-color: #B9C2D0; }
.seg button.on { background: #2F5BFF; border-color: #2F5BFF; color: #FFFFFF; box-shadow: 0 6px 12px -8px rgba(47, 91, 255, .6); }
.warn-note { background: #FFF8EB; border-color: #F1D9AE; color: #7A4E05; }
.field input, .field select, .select { color: #14171C; }
.engine-row { background: #FAFBFC; border-color: #E7EAF0; }
.ok-dot { background: #0E9F6E; box-shadow: 0 0 0 3px rgba(14, 159, 110, .12); }
.badge { border-color: rgba(47, 91, 255, .3); color: #2F5BFF; }
.switch span { background: #DDE2EA; }
.switch input:checked + span { background: #2F5BFF; }
.dialog-foot { background: #FAFBFC; border-top-color: #ECEFF3; }
`
  ,
  render: {
    margin: 0.08,
    grain: 'birch',
    woodBase: '#EDE2CE',
    woodHi: '#F7F0E3',
    woodLo: '#E4D4B9',
    lightAt: [0.28, 0.16],
    grainDark: 'rgba(126, 98, 60, 0.06)',
    grainLight: 'rgba(255, 255, 255, 0.20)',
    vignette: 'rgba(90, 68, 36, 0.10)',
    grid: 'rgba(70, 55, 38, 0.60)',
    gridW: 0.022,
    outerBold: true,
    star: 'rgba(70, 55, 38, 0.78)',
    starR: 0.082,
    label: 'rgba(112, 92, 64, 0.92)',
    labelFont: '"Noto Sans SC","Microsoft YaHei",sans-serif',
    labelWeight: 500,
    labelScale: 0.36,
    stoneR: 0.45,
    black: { hi: '#737C89', mid: '#2A303A', lo: '#0B0E12', rim: 'rgba(255,255,255,0.16)' },
    white: { hi: '#FFFFFF', mid: '#F8FAFC', lo: '#CBD3DD', stroke: 'rgba(16,24,40,0.16)' },
    shadow: 'rgba(31, 41, 55, 0.30)',
    shadowBlur: 0.14,
    shadowDy: 0.07,
    marker: '#2F5BFF',
    markerRing: 'rgba(255,255,255,0.95)',
    markerR: 0.08,
    cand: '#2F5BFF',
    candSoft: 'rgba(47,91,255,0.45)',
    candFillStrong: 'rgba(47,91,255,0.10)',
    candText: '#2F5BFF',
    candTextSoft: 'rgba(47,91,255,0.65)',
    win: '#0E9F6E',
    winGlow: 'rgba(14,159,110,0.4)',
    winRing: '#0E9F6E',
    numFont: '"JetBrains Mono",Consolas,monospace',
    numOnBlack: '#F5F7FA',
    numOnWhite: '#18202C'
  }
};
