'use strict';
/* The page's side of the wire. It posts "number\nword\nrest"; answers come back as JSON with "t" saying what they are.
   C is what the controller last said (it alone decides what plays); S is what this window shows. */
const host = window.chrome?.webview;
/* Windows is the one it was made for. The programs for macOS and Linux say so before this runs, and what their desktop allows (see shared/ui/port.js). */
const OS = window.BD?.os ?? 'win', CAN = window.BD?.can ?? { front: true, cover: true, tray: true }, PICS_AT = window.BD?.pics ?? 'https://pics.backdrop/', SEP = OS === 'win' ? '\\' : '/';
const by = (win, mac, linux = mac) => ({ win, mac, linux }[OS]), PC = by('PC', 'Mac', 'computer');
let C = null, seq = 0, sent = 0, papersAt = 0;
const say = (word, rest, files) => { const m = `${++seq}\n${word}${rest === undefined ? '' : '\n' + rest}`; if (files) host?.postMessageWithAdditionalObjects(m, files); else host?.postMessage(m); return seq; };
const ask = order => { sent = say('do', order); };                 // answers that were on their way before this one no longer count
const line = t => String(t ?? '').replace(/[\t\r\n]+/g, ' ');

/* settings live in the controller as text; put() shows the new value at once and sends it on */
const put = (k, v) => { C.set[k] = String(v); pull(); ask(`sets\n${k}\t${line(v)}`); };
let held = {}, heldAt = 0;
const putSoon = (k, v) => { C.set[k] = String(v); pull(); held[k] = v; if (!heldAt) heldAt = setTimeout(flush, 50); };              // while a slider is being dragged
function flush() { clearTimeout(heldAt); heldAt = 0; const r = Object.entries(held); held = {}; if (r.length) ask('sets\n' + r.map(([k, v]) => `${k}\t${line(v)}`).join('\n')); const p = [...dirty]; dirty.clear(); if (p.length) papersAt = say('do', 'papers\n' + p.map(id => `${id}\t${pairs(S.wp[id])}`).join('\n')); }
const dirty = new Set(), sendWp = id => { dirty.add(id); if (!heldAt) heldAt = setTimeout(flush, 50); };

function pull() {
  const g = C.set; Object.assign(S, { theme: g.theme, fps: +g.fps, change: g.change, away: g.away, battery: g.battery, sound: g.sound === '1', vol: +g.volume, quiet: g.quiet === '1', limit: +g.limit, mature: g.mature === '1', icons: g.icons, iconsafter: g.iconsafter, iconsback: g.iconsback, pointer: g.pointer, typing: g.typing === '1', accent: g.accent === '1', lock: g.lock === '1', start: C.start, rules: C.rules, keys: Object.fromEntries(Object.keys(NAMES).map(k => [k, g[`key.${k}`] || null])) });
}

/* settings of one wallpaper: "fit=all;zoom=120" there, an object here */
const pairs = o => Object.entries(o ?? {}).filter(([k, v]) => k in WP && v !== WP[k]).map(([k, v]) => `${k}=${v === true ? 1 : v}`).join(';');
const unpair = o => Object.fromEntries(Object.entries(o).filter(([k]) => k in WP).map(([k, v]) => [k, k === 'flip' ? v === '1' : typeof WP[k] === 'number' ? +v : v]));

let started = false;
const ON = {
  init(d) { boot(d); },
  state(d) {
    if (d.n < sent) return; const was = C, s = C = d.s; Object.assign(s.set, held); if (d.n >= papersAt && !dirty.size) S.wp = Object.fromEntries(Object.entries(s.papers).map(([id, p]) => [id, unpair(p)]));
    pull(); S.on = s.on; S.list = plOf(s.list) ? s.list : ''; S.playing = !s.paused && !s.trouble; S.setting = s.busy ? s.now?.id ?? null : null; if (!S.setting) S.now = s.now?.id ?? null; if (s.now) known(s.now); begin(); if (!started) return;
    picSoon(was); redone(); if (was && s.fails !== was.fails) cantPlay(s.failed, s.trouble); else if (was?.busy && !s.busy) settled();
    changed(was);
  },
  facts(d) { const now = Object.keys(d.f).filter(f => F[f] && d.f[f].has && F[f].at !== d.f[f].at); Object.assign(F, d.f); factsIn(); now.forEach(newPic); },
  still(d) { stillIn(d.n, d.ok); },
  picked(d) { addFiles(d.files); },
  apps(d) { appsIn?.(d.apps); }, app(d) { appIn?.(d.app); },
  numbers(d) { numbers(d); },
  looks(d) { S.looks = d.looks; theme(); },
  screens(d) { S.screens = d.screens; screenShape(); },
  max(d) { maxed(d.on); }, maxhot(d) { $('#max').classList.toggle('hot', d.on); },
  items(d) { itemsIn(d.items, d.cache); }, shop(d) { shopIn(d); }, key(d) { keyIn(d); }, coming(d) { comingIn(d); }, steam(d) { steamIn(d); },
  report(d) { toast(d.ok ? 'The report is saved.' : "It couldn't be saved there. Try another folder.", d.ok ? null : { label: 'Try again', fn: () => say('report') }, 5000, !d.ok); },
  gone() { begin(true); toast("Backdrop isn't answering.", { label: 'Try again', fn: () => say('tell') }, 8000, true); },
};
host?.addEventListener('message', e => { ON[e.data?.t]?.(e.data); });
