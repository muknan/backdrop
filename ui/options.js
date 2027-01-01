'use strict';
/* The options an artist put into a scene or web wallpaper (rain, colours, ...). A recording can't follow the clock, the music or the mouse, so
   those options aren't offered, and whatever shows them is left out of the picture: a clock that stands still is worse than none. */
const CANT = /clock|\btime\b|\bdate\b|date ?time|day of|weekday|calendar|12 ?h|24 ?h|music|song|audio|volume|sound|voice|album|playlist|media ?integration|media ?player|visuali[sz]er|spectrum|equali[sz]er|\bbars?\b|cursor|mouse|parallax|dragg|click/i, CLOCKS = /clock|\btime\b|\bdate\b|weekday|calendar/i;
const SHOWS = /clock|\btime\b|\bdate\b|date ?time|day of|weekday|calendar|album|media ?integration|media ?player|visuali[sz]er|spectrum|equali[sz]er|\bbars?\b|cursor|mouse|display text|show text/i, ABOUT = /volume|12 ?h|24 ?h|dragg|colou?r|scale|size|opacity|position|offset|format/i;
const plain = t => { const d = String(t ?? '').replace(/<[^>]*>/g, ' ').replace(/&nbsp;/g, ' ').replace(/&amp;/g, '&').replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&quot;/g, '"').replace(/&#39;/g, "'"); return d.replace(/\[\s*[^\]]*\]/g, ' ').replace(/[^\p{L}\p{N}\s\-&/().,:%+'’!?]/gu, ' ').replace(/\s+/g, ' ').replace(/^[ \-_:.,/]+|[ \-_:.,/]+$/g, ''); };
const wordy = k => k.replace(/^ui_browse_properties_/, '').replace(/[_-]+/g, ' ').replace(/([a-z])([A-Z])/g, '$1 $2').replace(/^./, c => c.toUpperCase());
const hex = s => { const n = String(s ?? '').trim().split(/\s+/).slice(0, 3).map(Number); return n.length === 3 && n.every(Number.isFinite) ? '#' + n.map(x => Math.round(Math.min(1, Math.max(0, x)) * 255).toString(16).padStart(2, '0')).join('') : null; };
const unhex = h => [1, 3, 5].map(i => +(parseInt(h.slice(i, i + 2), 16) / 255).toFixed(5)).join(' ');

/* rows: what he can change. off: what is switched off for the recording. less: options that were left out */
function readOptions(props) {
  const all = Object.entries(props && typeof props === 'object' ? props : {}).filter(([k, v]) => v && typeof v === 'object' && /^[\w.-]{1,80}$/.test(k)).sort((a, b) => (a[1].order ?? a[1].index ?? 0) - (b[1].order ?? b[1].index ?? 0)), rows = [], off = {}; let less = 0, group = '';
  const named = all.map(([k, v]) => { const t = plain(/^ui_/.test(v.text ?? '') ? wordy(v.text) : v.text ?? ''); return [k, v, t || wordy(k)]; }), clocks = named.some(([k, v, n]) => v.type === 'bool' && CLOCKS.test(n));
  for (const [k, v, n] of named) {
    if (v.type === 'group') { group = n; continue; } if (k === 'schemecolor' || !['bool', 'slider', 'combo', 'color'].includes(v.type)) continue;
    const said = `${n} ${wordy(k)}`, mine = CANT.test(said) || (clocks && /^(show )?day$/i.test(n)) || (/date|time|clock|audio|music/i.test(group) && /text|language|content|format/i.test(n));
    if (mine) { less++; if (v.type === 'bool' && v.value && !ABOUT.test(n) && (SHOWS.test(said) || /^(show )?day$/i.test(n) || /text/i.test(n))) off[k] = false; continue; } if (n.length > 60) continue;
    const r = { k, n, t: v.type, d: v.value };
    if (v.type === 'bool') r.d = !!v.value && v.value !== 'false';
    if (v.type === 'slider') { r.min = +(v.min ?? 0); r.max = +(v.max ?? 100); r.step = +v.step || (v.fraction ? 0.01 : 1); r.d = +v.value; if (!(r.max > r.min) || !Number.isFinite(r.d)) continue; if (!Number.isInteger(r.d) && r.step === 1) r.step = 0.01; }
    if (v.type === 'combo') { r.o = (Array.isArray(v.options) ? v.options : []).filter(o => o && o.value !== undefined).map(o => [plain(o.label) || String(o.value), String(o.value)]); r.d = String(v.value); if (r.o.length < 2) continue; }
    if (v.type === 'color') { r.d = hex(v.value); if (!r.d) continue; }
    if (v.condition) r.c = String(v.condition); rows.push(r);
  }
  return { rows, off, less };
}
/* his choices (only what differs from the artist's), as Wallpaper Engine wants to hear them: always in the same order, so the same choices are the same recording */
function optionText(o, own = {}) {
  const out = { ...o.off }; for (const r of o.rows) { const v = own[r.k]; if (v === undefined || v === r.d) continue; out[r.k] = r.t === 'color' ? unhex(v) : r.t === 'slider' ? +v : r.t === 'bool' ? !!v : String(v); }
  const k = Object.keys(out).sort(); return k.length ? JSON.stringify(Object.fromEntries(k.map(x => [x, out[x]]))).replace(/[^\x20-\x7e]/g, c => '\\u' + c.charCodeAt(0).toString(16).padStart(4, '0')) : '';
}
/* the short name the recordings of these options carry: the same sum as Hash() in common.h */
function shortHash(t) { let h = 14695981039346656037n; for (const c of t.replace(/[A-Z]/g, x => x.toLowerCase())) h = ((h ^ BigInt(c.charCodeAt(0))) * 1099511628211n) & 0xffffffffffffffffn; return h.toString(16).padStart(16, '0').slice(0, 8); }
/* what he had chosen for it in Wallpaper Engine */
function broughtOptions(o, set) { const own = {}; for (const r of o.rows) { if (!(r.k in set)) continue; const v = r.t === 'color' ? hex(set[r.k]) : r.t === 'slider' ? +set[r.k] : r.t === 'bool' ? !!set[r.k] && set[r.k] !== 'false' : String(set[r.k]); if (v !== null && v !== r.d && !(typeof v === 'number' && !Number.isFinite(v))) own[r.k] = v; } return own; }
