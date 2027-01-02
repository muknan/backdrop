'use strict';
/* The window: the library, the playing bar, menus, dialogs, notices and the keyboard. */
const $ = (s, r = document) => r.querySelector(s), $$ = (s, r = document) => [...r.querySelectorAll(s)];
const esc = s => String(s ?? '').replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
const ic = c => `<i class="ic" aria-hidden="true">&#x${c};</i>`;
const I = { play: 'F5B0', pause: 'F8AE', prev: 'E892', next: 'E893', heart: 'EB51', heartOn: 'EB52', more: 'E712', search: 'E721', x: 'E711', check: 'E73E', add: 'E710', down: 'E70D', vol: 'E767', mute: 'E74F', del: 'E74D', info: 'E946', globe: 'E774', power: 'E7E8', hide: 'ED1A', filter: 'E71C', warn: 'E7BA', left: 'E76B', right: 'E76C', folder: 'E8B7', copy: 'E8C8', all: 'E8B3', back: 'E72B', list: 'E90B', edit: 'E70F', person: 'E77B', eye: 'E7B3', offline: 'F384', get: 'E896' };
const plural = (n, one, many = one + 's') => `${n.toLocaleString('en')} ${n === 1 ? one : many}`;
const short = (t, n = 44) => t.length > n ? t.slice(0, n).trimEnd() + '…' : t;
const still = matchMedia('(prefers-reduced-motion: reduce)');
const S = { view: 'library', now: null, setting: null, on: false, playing: false, q: '', sort: 'recent', favOnly: false, lf: F0(), size: 'm', favs: new Set(), hidden: new Set(), bad: new Map(), sec: 'general', wp: {}, adj: false, y: {}, firstrun: false, noteOff: false, screens: [], looks: {}, version: '', keys: {}, rules: [], playlists: [], list: '', pl: null, key: false, dq: '', dsort: 'trend', qsort: null, df: F0(), dfit: true, by: '', byFrom: 'discover', got: {}, hid: new Map(), hidBy: new Map(), left: new Map(), leaving: '', opt: {}, draft: {}, redo: new Set() };
let jobs = {};
const later = (k, ms, fn) => { clearTimeout(jobs[k]); jobs[k] = setTimeout(fn, ms); };

/* ---------- starting ---------- */
function boot(d) {
  const own = parse(d.own); S.looks = d.looks; S.screens = d.screens; S.version = d.version; S.engine = d.engine; S.key = d.key; screenShape(); maxed(d.max); S.df.min = sharpMin();          // as sharp as this screen can show, until he says otherwise
  if (own) { S.favs = new Set(own.favs ?? []); S.hidden = new Set(own.hidden ?? []); if (SORTS[own.sort]) S.sort = own.sort; if (SIZES[own.size]) S.size = own.size; for (const k of ['hid', 'hidBy', 'left']) S[k] = new Map((Array.isArray(own[k]) ? own[k] : []).filter(x => Array.isArray(x) && /^\d+$/.test(x[0]))); OWN = (own.own ?? []).filter(w => w?.id && w.file && w.title); if (own.opt && typeof own.opt === 'object') S.opt = own.opt; }
  build(d.items, d.cache); if (!own?.opt) S.bringLive = d.config; S.firstrun = !own && LIB.length > 0; if (!own) S.bring = d.config; if (d.lists === null) { bringLists(d.config); S.brought = !!own; } else { readLists(d.lists); syncLists.t = d.lists; } check();
}
/* the first picture waits for both: what is on this PC, and what the controller is doing */
function begin(anyway) {
  if (started || !S.version || (!C && !anyway) || (all().length && !all().some(w => F[w.file]))) return; if (!C) { later('begin', 1500, () => say('tell')); return; } started = true; S.list = plOf(C?.list) ? C.list : ''; factsIn.k = JSON.stringify(all().map(w => [w.id, missingFile(w)]));
  if (S.bring) bringOver(S.bring); S.bring = null; if (C) { if (S.bringLive !== undefined) { bringLive(S.bringLive); store(); } S.bringLive = undefined; sendOptions(); } syncLists(); theme(); document.body.classList.add('ready'); render(); askStills(); maxPlace(); $('#page').focus({ preventScroll: true });
  const b = S.brought ? S.playlists : []; S.brought = false; if (b.length) toast(b.length === 1 ? `Your ${short(b[0].name, 30)} playlist from Wallpaper Engine is here.` : `Your ${b.length} playlists from Wallpaper Engine are here.`, { label: 'Show me', fn: () => { go('playlists'); if (b.length === 1) { S.pl = b[0].id; render(); } } }, 12000);          // he already used Backdrop before it had playlists
}
/* the first time: the speed, volume and flip each one had in Wallpaper Engine, and what he had chosen for his scenes there */
const bringLive = text => bringOver(text, true);
function bringOver(text, live = false) {
  const c = parse(text); for (const u of Object.values(c ?? {})) for (const [path, p] of Object.entries(u?.wproperties ?? {})) {
    const id = /[\\/]431960[\\/](\d+)[\\/]/.exec(path)?.[1], w = id && LIB.find(x => x.id === id), o = p?.Monitor0 ?? p; if (!w || !o || isLive(w) !== live) continue; if (live && !S.opt[id]) { const b = broughtOptions(optsOf(w), o); if (Object.keys(b).length) S.opt[id] = b; } if (S.wp[id]) continue; const n = {}, num = (k, to, a, b) => { const v = Math.round(+o[k]); if (o[k] !== undefined && v >= a && v <= b && v !== WP[to]) n[to] = v; };
    num('rate', 'speed', 25, 200); num('volume', 'vol', 0, 100); if (o.alignmentfliph === true) n.flip = true; if (Object.keys(n).length) { S.wp[id] = n; sendWp(id); } }
}
function screenShape() { const s = mainScreen(); document.documentElement.style.setProperty('--screen', `${s.w} / ${s.h}`); }

/* ---------- what is on the desktop ---------- */
function mica() { const w = S.on && get(S.now), u = w ? img(w) : ''; $('#mica').style.backgroundImage = u ? `url("${u}")` : 'linear-gradient(160deg,#22384d,#0b151e)'; }
/* something changed that this window didn't ask for, or an answer came */
function changed(was) {
  if (!was || was.set.theme !== C.set.theme) theme(); if (was && (was.set.sound !== C.set.sound || was.now?.id !== C.now?.id) && sheetId) details(sheetId); if (was && was.set.mature !== C.set.mature) redraw(); if (was && was.start !== C.start && S.view === 'playlists') again();
  mica(); paint(); note(); aboutNow(); settingsSync();
}
function setWall(id, list = '') {                                    // list: the playlist it is started from
  const w = get(id); if (!w || S.setting === id) return; if (missingFile(w)) return missing(id);
  if (S.on && S.now === id && !S.setting && !C.trouble && (!list || list === S.list)) { if (!S.playing) playPause(); return; }
  S.setting = id; S.bad.delete(id); paint(); ask(`show\t${id}\t${line(w.file)}\t${line(w.title)}${list ? `\t${list}` : ''}`);
}
function cantPlay(p, trouble) {
  const w = get(p.id), how = C.how, again = S.redo.delete(p.id) || (w && isLive(w) && S.on && S.now === p.id && !trouble); if (!again) S.bad.set(p.id, how); if (S.setting === p.id) S.setting = null; paint(); if (sheetId === p.id) details(p.id);
  const t = `“${short(p.title)}”`, rest = again ? '' : trouble ? '' : ' Your last wallpaper is still on.', retry = { label: 'Try again', fn: () => again ? redo(p.id) : setWall(p.id) };
  if (how === 'open') return toast(`Wallpaper Engine is open. Quit it from its icon beside the clock, so Backdrop can record ${t}.`, w && retry, 15000, true);
  if (how === 'none') return toast(`${t} needs Wallpaper Engine for its recording, and it isn't installed here.${rest}`, null, 8000, true);
  if (how === 'record') return toast(`${t} couldn't be recorded.${again ? light(w) ? ' Its last recording stays.' : ' Its first picture stays.' : rest}`, w && retry, 8000, true);
  toast(`${t} ${how === 'slow' ? 'took too long to start' : "can't be played"}.${rest}`, w && sheetId !== p.id ? { label: 'Why?', fn: () => details(p.id) } : null, 7000, true);
}
const step = d => { const p = d > 0 && plOf(S.list); if (p && itemsOf(p).length < 2) return toast(`“${short(p.name)}” has only this wallpaper.`); ask(d > 0 ? 'next' : 'prev'); };
function playPause() { if (!S.on || C.trouble) { S.on = S.playing = true; ask('on'); } else { S.playing = !S.playing; ask(S.playing ? 'resume' : 'pause'); } paint(); }
function turnOff() { S.on = false; S.setting = null; ask('off'); mica(); paint(); }

/* ---------- small parts ---------- */
const hl = (t, q) => { const i = q ? t.toLowerCase().indexOf(q.toLowerCase()) : -1; return i < 0 ? esc(t) : esc(t.slice(0, i)) + `<mark>${esc(t.slice(i, i + q.length))}</mark>` + esc(t.slice(i + q.length)); };
const searchBox = (id, val, ph) => `<div class="search">${ic(I.search)}<input class="field" type="search" id="${id}" value="${esc(val)}" placeholder="${ph}" aria-label="${ph}" autocomplete="off" spellcheck="false"><button class="ib clr" data-act="clear" data-for="${id}" aria-label="Clear search" ${val ? '' : 'hidden'}>${ic(I.x)}</button></div>`;
const sw = (k, on, label) => `<button class="sw" role="switch" aria-checked="${!!on}" data-act="sw" data-k="${k}" aria-label="${label}"></button>`;
const src = w => img(w) ? `src="${esc(img(w))}"` : '';
function card(w, o = {}) {
  const pick = o.act === 'pick'; return `<article class="card" data-id="${w.id}" ${o.drag ? 'draggable="true"' : ''}><button class="shot" data-act="${o.act ?? 'set'}" aria-label="${pick ? 'Choose' : 'Set as wallpaper:'} ${esc(w.title)}"><img ${src(w)} alt="" draggable="false" decoding="async" ${o.far ? 'loading="lazy"' : ''} data-dress="${w.id}" style="${dressCss(w.id)}">${pick ? `<span class="tick">${ic(I.check)}</span>` : '<span class="cap"></span>'}</button>
  ${pick ? '' : `<button class="ib fav" data-act="fav" aria-pressed="false" aria-label="Favourite" data-tip="Favourite">${ic(I.heart)}</button><button class="ib more" data-act="more" aria-label="More for ${esc(w.title)}" aria-haspopup="menu">${ic(I.more)}</button>`}
  <h3 title="${esc(w.title)}">${hl(w.title, o.q)}</h3></article>`;
}
const HERE = 'On your desktop';
function paint() {
  $$('#page .card').forEach(c => {
    if (c.dataset.far) return; const id = c.dataset.id, w = get(id), busy = S.setting === id, now = S.on && S.now === id && !busy, bad = !!w && missingFile(w), cp = $('.cap', c);
    c.classList.toggle('now', now); c.classList.toggle('busy', busy); c.classList.toggle('bad', bad);
    const f = $('.fav', c), on = S.favs.has(id); if (f.getAttribute('aria-pressed') !== String(on)) { f.setAttribute('aria-pressed', on); f.innerHTML = ic(on ? I.heartOn : I.heart); }
    const h = busy ? busyText(id) : bad ? `${ic(I.warn)}File missing` : now ? `${ic(S.playing ? I.play : I.pause)}${HERE}` : inPl() ? 'Play from here' : 'Set as wallpaper'; if (cp.dataset.h !== h) { cp.dataset.h = h; cp.innerHTML = h; }
  });
  paintNow(); if (S.view === 'playlists') paintLists();
  const sb = $('#sheet [data-act=sset]'); if (sb && sheetId) { const here = S.on && S.now === sheetId && !C.trouble, busy = S.setting === sheetId, h = busy ? busyText(sheetId) : here ? HERE : inPl() ? 'Play from here' : 'Set as wallpaper'; if (sb.dataset.h !== h) { sb.dataset.h = h; sb.innerHTML = h; here || busy ? sb.setAttribute('aria-disabled', 'true') : sb.removeAttribute('aria-disabled'); } }
}
const busyText = id => `<span class="ring"></span>${isLive(get(id)) && !light(get(id)) ? 'Recording…' : 'Setting…'}`;          // a scene shows as soon as there is a first picture of it
function statusText(w) {
  if (!w) return 'Choose one in your library'; if (!get(S.now)) return taping(w) ? taped(w, taping(w)) : 'Setting…'; if (!S.on) return 'Your normal desktop picture is showing'; if (C.trouble) return "It can't be played"; if (!S.playing) return 'Paused';
  if (C.why === 'rule') return `Stopped while ${C.rules.find(r => r.exe.toLowerCase() === C.rule.toLowerCase())?.app ?? C.rule} is open`;
  const p = plOf(S.list), tape = taping(w); if (tape) return taped(w, tape); return { battery: 'Paused to save your battery', covered: 'Stopped while your desktop is covered', app: 'Paused while you use another app', locked: 'Stopped' }[C.why] ?? (p ? `${short(p.name, 30)} playlist${nextText(p)}` : isLive(w) && !light(w) && !C.none.includes(keyOf(w)) ? 'Waiting to be recorded' : w.type === 'Picture' || (isLive(w) && !light(w)) ? 'A still picture' : 'Playing');
}
function paintNow() {
  const w = get(S.now) ?? get(S.setting), n = $('#now'), none = !w, l = w && S.on && C.copy?.key === keyOf(w) ? C.copy : null;
  if (!n.firstChild) n.innerHTML = `<button class="np" data-act="nowinfo"><span class="pic"></span><span class="tx"><b></b><span class="st"></span><span class="prog" hidden><i></i></span></span></button>
    <div class="ctl"><button class="ib" data-act="prev" aria-label="Previous wallpaper" data-tip="Previous">${ic(I.prev)}</button><button class="ib pp" data-act="pp"></button><button class="ib" data-act="next" aria-label="Next wallpaper" data-tip="Next">${ic(I.next)}</button></div>
    <div class="rt"><button class="ib" data-act="sound" aria-label="Sound" data-tip="Sound" aria-haspopup="dialog"></button><button class="ib" id="off" data-act="off"></button></div>`;
  const pic = $('.pic', n), key = S.on && w ? `${w.id} ${img(w)}` : 'off'; if (pic.dataset.k !== key) { pic.dataset.k = key; pic.innerHTML = S.on && w ? `<span class="th"><img ${src(w)} data-dress="${w.id}" style="${dressCss(w.id)}" alt=""></span>` : '<span class="off" style="display:block"></span>'; }
  const set = (el, t) => { if (el.textContent !== t) el.textContent = t; }; set($('.np b', n), !w ? 'No wallpaper yet' : S.on ? w.title : 'Backdrop is off'); set($('.st', n), statusText(w));
  $('.np', n).disabled = !w; $('[data-act=prev]', n).disabled = $('[data-act=next]', n).disabled = nothing(); $('#off').disabled = none; const p = $('.pp', n); p.disabled = none || (S.on && w?.type === 'Picture' && S.playing);
  const np = $('.np', n); if (l) np.dataset.tip = l.live ? light(w) ? 'The last recording plays until then' : 'Only the first time, up to a minute' : `Making a lighter copy, ${l.pct}%`; else delete np.dataset.tip; $('.prog', n).hidden = !l; if (l) $('.prog i', n).style.width = l.pct + '%';
  const run = !none && S.on && S.playing, face = (b, i, t) => { if (b.dataset.f === i + t) return; b.dataset.f = i + t; b.innerHTML = ic(i); b.setAttribute('aria-label', t); b.dataset.tip = t; }; face(p, run ? I.pause : I.play, run ? 'Pause' : 'Play'); face($('#off'), I.power, S.on ? 'Turn off' : 'Turn on');
  const s = $('[data-act=sound]', n), i = S.sound ? I.vol : I.mute; if (s.dataset.f !== i) { s.dataset.f = i; s.innerHTML = ic(i); } n.hidden = S.firstrun;
}
function note() {
  const n = $('#note'), on = !!C.other && !S.noteOff && !S.firstrun && !nothing(); if (n.hidden !== on) { if (!C.other) S.noteOff = false; return; } n.hidden = !on; clearTimeout(jobs.we); if (!on) return;
  n.innerHTML = `${ic(I.warn)}<p>Wallpaper Engine is running too, so two wallpapers are playing at once.</p><button class="btn" data-act="stopwe">Stop Wallpaper Engine</button><button class="ib" data-act="notex" aria-label="Dismiss">${ic(I.x)}</button>`;
}

/* ---------- library ---------- */
const SORTS = { recent: 'Recently added', name: 'Name', used: 'Most used', size: 'Largest file' }, SIZES = { s: 'Small', m: 'Medium', l: 'Large' };
function list() {
  const q = S.q.trim().toLowerCase(), used = w => C?.used[w.id] ?? 0, big = w => fact(w)?.bytes ?? 0;
  const r = all().filter(w => shows(w) && (!S.favOnly || S.favs.has(w.id)) && passes(w, S.lf) && (!q || w.title.toLowerCase().includes(q)));
  return r.sort({ recent: (a, b) => b.added - a.added || a.title.localeCompare(b.title), name: (a, b) => a.title.localeCompare(b.title), used: (a, b) => used(b) - used(a) || b.added - a.added, size: (a, b) => big(b) - big(a) }[S.sort]);
}

function library() {
  if (nothing()) return $('#page').innerHTML = `<div class="head"><div class="ttl"><h1>Library</h1></div></div><div class="empty">${ic(I.folder)}<h2>No wallpapers yet</h2><p>Add videos and pictures you already have. You can also drop files anywhere in this window.</p><div class="row"><button class="btn pri" data-act="add">Add files</button>${OS === 'mac' ? '' : '<button class="btn" data-view="discover">Find some in Discover</button>'}</div></div>`;
  $('#page').innerHTML = `<div class="head"><div class="ttl"><h1>Library</h1><span class="mut" id="cnt"></span></div><div class="tools">${searchBox('lq', S.q, 'Search your library')}
    <button class="btn" data-act="favonly" aria-pressed="${S.favOnly}" aria-label="Favourites" data-tip="Favourites">${ic(S.favOnly ? I.heartOn : I.heart)}<span class="lbl">Favourites</span></button><button class="btn" data-act="sort" aria-haspopup="menu">${wide('sl', Object.values(SORTS))}${ic(I.down)}</button>${filterBtn(S.lf)}<button class="btn" data-act="add" aria-label="Add files" data-tip="Add files">${ic(I.add)}<span class="lbl">Add files</span></button></div></div><div id="res"></div>`;
  libGrid();
}
/* brings a part of the page in line with new markup and leaves alone what stays as it was: a switch goes on sliding, the focus stays where it is, and rows come and go gently */
const made = html => { const t = document.createElement('template'); t.innerHTML = html; return t.content; }, rowOf = n => n.nodeType === 1 && n.classList.contains('sr') ? n.firstElementChild?.firstChild?.textContent ?? '' : '';
function unfold(e, back) { const p = getComputedStyle(e).paddingTop, f = { height: ['0px', e.offsetHeight + 'px'], minHeight: ['0px', '0px'], paddingBlock: ['0px', p], opacity: [0, 1], overflow: ['clip', 'clip'] }; return e.animate(f, { duration: 190, easing: 'cubic-bezier(.2, .8, .2, 1)', direction: back ? 'reverse' : 'normal', fill: back ? 'both' : 'none' }); }
function leave(e) { if (still.matches || !rowOf(e)) return e.remove(); e.dataset.leaving = 1; e.inert = true; const end = () => e.remove(); unfold(e, true).finished.then(end, end); }
function morph(a, b) {
  for (const x of [...a.attributes]) if (!b.hasAttribute(x.name)) a.removeAttribute(x.name); for (const x of b.attributes) if (a.getAttribute(x.name) !== x.value) a.setAttribute(x.name, x.value); if (a.tagName === 'INPUT' && a.value !== b.value) a.value = b.value;
  const count = new Map(); for (const n of b.childNodes) { const r = rowOf(n); if (r) count.set(r, (count.get(r) ?? 0) + 1); } for (const o of [...a.children]) { const r = rowOf(o); if (!r || o.dataset.leaving) continue; const n = count.get(r) ?? 0; if (n) count.set(r, n - 1); else leave(o); }
  let at = a.firstChild; for (const n of [...b.childNodes]) {
    while (at?.dataset?.leaving) at = at.nextSibling; const r = rowOf(n);
    if (!at || at.nodeName !== n.nodeName || rowOf(at) !== r) { a.insertBefore(n, at); if (r && !still.matches) unfold(n); continue; }
    if (at.nodeType === 1) morph(at, n); else if (at.data !== n.data) at.data = n.data; at = at.nextSibling;
  }
  while (at) { const o = at; at = at.nextSibling; if (!o.dataset?.leaving) o.remove(); }
}
/* a new page around the one part that stays where it is */
function putAround(sel, html) { const t = made(html), n = $(sel, t), o = $(`#page > ${sel}`); if (!n || o?.dataset.of !== n.dataset.of) return $('#page').replaceChildren(t); morph(o, n); const l = [...t.childNodes], i = l.indexOf(n); [...$('#page').childNodes].forEach(c => { if (c !== o) c.remove(); }); o.before(...l.slice(0, i)); o.after(...l.slice(i + 1)); }
/* as wide as the longest thing it can say, so that nothing beside it moves */
const wide = (id, all) => `<span class="wide1"><span id="${id}"></span>${all.map(t => `<i aria-hidden="true">${t}</i>`).join('')}</span>`;
/* redraw a grid without its pictures blinking; with move on, cards glide to their new place */
function regrid(fn, move) {
  const was = new Map($$('#page .card').map(c => [c.dataset.id, [$('.shot', c), move && c.getBoundingClientRect()]])), f = document.activeElement?.closest?.('#page .card')?.dataset.id, fa = f && document.activeElement.dataset.act; fn();
  const now = $$('#page .card'); now.forEach(c => { const o = was.get(c.dataset.id)?.[0], n = $('.shot', c); if (o && o !== n) n.replaceWith(o); }); paint(); if (f) $(`#page .card[data-id="${f}"] [data-act="${fa}"]`)?.focus({ preventScroll: true });
  if (!move || still.matches) return;
  now.map(c => [c, was.get(c.dataset.id)?.[1], c.getBoundingClientRect()]).forEach(([c, a, b]) => { if (b.top > innerHeight) return; if (!a) c.animate({ opacity: [0, 1] }, 200); else if (Math.abs(a.x - b.x) + Math.abs(a.y - b.y) > 1) c.animate({ translate: [`${a.x - b.x}px ${a.y - b.y}px`, '0 0'] }, { duration: 260, easing: 'cubic-bezier(.2, .8, .2, 1)' }); });
}
/* cards make room while one is dragged */
function glide(fn) {
  const r = $$('#plg .card'), was = r.map(c => c.getBoundingClientRect()); fn(); if (still.matches) return;
  r.forEach((c, i) => { const b = c.getBoundingClientRect(), x = was[i].x - b.x, y = was[i].y - b.y; if (!x && !y) return; c.dataset.go = 1; c.animate({ translate: [`${x}px ${y}px`, '0 0'] }, { duration: 160, easing: 'cubic-bezier(.2, .8, .2, 1)' }).finished.catch(() => {}).then(() => { delete c.dataset.go; }); });
}
const libGrid = move => { if (!$('#res')) return library(); regrid(libDraw, move); };
function libDraw() {
  const r = list(), n = all().filter(shows).length, filtered = S.q.trim() || S.favOnly || fcount(S.lf), mature = all().filter(w => w.rating === 'Mature' && !S.hidden.has(w.id)).length, tail = filtered ? '' : [mature && !S.mature && `${plural(mature, 'mature wallpaper')} ${mature === 1 ? 'is' : 'are'} hidden. <button class="lnk" data-act="showmature">Show ${mature === 1 ? 'it' : 'them'}</button>`].filter(Boolean).map(t => `<p>${t}</p>`).join('');
  $('#cnt').textContent = filtered ? `${r.length} of ${plural(n, 'wallpaper')}` : plural(n, 'wallpaper'); $('#sl').textContent = SORTS[S.sort]; $('#fl').textContent = flabel(S.lf);
  $('#res').innerHTML = (r.length ? `<div class="grid">${r.map((w, i) => card(w, { q: S.q.trim(), far: i > 40 })).join('')}</div>` : libNone(n)) + (tail ? `<div class="tail">${tail}</div>` : '');
  const o = r.filter(w => !missingFile(w)).map(w => `\n${w.id}\t${line(w.file)}\t${line(w.title)}`).join(''); if (r.length && o !== libDraw.sent) { libDraw.sent = o; say('do', 'order' + o); }          // Next and Previous follow the list as it looks here
}
function libNone(n0) {
  const q = S.q.trim(), n = fcount(S.lf); if (!n0) return `<div class="empty">${ic(I.folder)}<h2>Nothing to show</h2><p>Everything in your library is hidden.</p><div class="row"><button class="btn pri" data-act="hidden">See what's hidden</button></div></div>`;
  const t = q ? `Nothing called “${esc(short(q, 30))}”` : n ? 'Nothing matches these filters' : 'No favourites here yet';
  return `<div class="empty">${ic(I.search)}<h2>${t}</h2><p>${n ? `Your filters are on: ${esc(fwords(S.lf))}.` : q ? `${S.favOnly ? 'Only your favourites are showing.' : 'Try fewer or different words.'}` : 'Press the heart on any wallpaper to keep it here.'}</p><div class="row">${n ? '<button class="btn pri" data-act="fclear">Clear filters</button>' : ''}${n && !q && !S.favOnly ? '' : `<button class="btn ${n ? '' : 'pri'}" data-act="showall">Show everything</button>`}</div></div>`;
}

/* ---------- a wallpaper's own actions (its details sheet is in details.js) ---------- */
const back = el => { (el?.isConnected && el.offsetParent ? el : $('#page')).focus({ preventScroll: true }); };
function missing(id) {
  const w = get(id), name = `“${esc(short(w.title, 60))}”`; if (w.steam) dialog({ title: 'This file is missing', body: `${name} was moved or deleted. Steam can download it again: on its page, press Unsubscribe and then Subscribe.`, ok: 'Open on Steam', fn: () => say('steam', w.steam), alt: 'Hide it', altFn: () => hide(id) });
  else dialog({ title: 'This file is missing', body: `${name} was moved or deleted. Put it back where it was, or remove it from your library.`, ok: 'Remove from library', fn: () => drop(id) });
}
const fav = id => { S.favs.has(id) ? S.favs.delete(id) : S.favs.add(id); store(); if (S.view === 'library' && S.favOnly) libGrid(true); else paint(); if (sheetId === id) details(id); if (S.favs.has(id) && !still.matches) $$(`.card[data-id="${id}"] .fav .ic, #sheet [data-act=sfav] .ic`).forEach(i => i.animate({ scale: [1, 1.35, 1] }, { duration: 240, easing: 'ease-out' })); };
function wmenu(a, id) {
  const p = plOf(inPl()), row = p ? itemsOf(p) : [], i = row.indexOf(id);
  menu(a, () => mi(p ? 'Play from here' : 'Set as wallpaper', () => setWall(id, inPl()), { ic: I.play }) + mi('Details and settings', () => details(id), { ic: I.info }) + mi('Add to a playlist', () => plMenu(a, id), { ic: I.add }) + mi(S.favs.has(id) ? 'Remove from favourites' : 'Add to favourites', () => fav(id), { ic: S.favs.has(id) ? I.heartOn : I.heart }) + '<hr>' + (!p ? moreItems(id) : (!p.shuffle && i > 0 ? mi('Move earlier', () => move(p, i, i - 1), { ic: I.left }) : '') + (!p.shuffle && i < row.length - 1 ? mi('Move later', () => move(p, i, i + 1), { ic: I.right }) : '') + mi('Remove from this playlist', () => setItems(p, p.items.filter(x => x !== id), `Removed from “${short(p.name)}”.`), { ic: I.x })), 'Wallpaper actions');
}
function moreItems(id) {                                 // the same lower half in a card's menu and in the details sheet
  const w = get(id), listed = w !== GHOST;
  return (sheetId === id && listed ? mi('Make a copy with these settings…', () => copyWp(id), { ic: I.copy }) + mi('Use these settings for all…', () => forAll(id), { ic: I.all }) + '<hr>' : '') + (w.steam ? mi('Open on Steam', () => say('steam', w.steam), { ic: I.globe }) : '') + mi(by('Show in File Explorer', 'Show in Finder', 'Show in its folder'), () => say('reveal', w.file), { ic: I.folder })
    + (!listed ? '' : w.base ? mi('Delete this copy', () => drop(id), { ic: I.del, bad: 1 }) : w.steam ? mi('Hide from library', () => hide(id), { ic: I.hide }) + (OS === 'win' ? mi('Remove…', () => removeIt(id), { ic: I.del, bad: 1 }) : '') : mi('Remove from library', () => drop(id), { ic: I.x }));
}

/* ---------- menus, dialogs, notices ---------- */
let popFrom = null;
function pop(anchor, html, label, menu = true) {
  const p = $('#pop'); if (!p.hidden && popFrom === anchor) return closePop(); closePop(true); dropTip();
  popFrom = anchor; anchor.setAttribute('aria-expanded', 'true'); p.innerHTML = html; p.setAttribute('role', menu ? 'menu' : 'dialog'); p.setAttribute('aria-label', label); p.hidden = false; hold();
  const b = $('#win').getBoundingClientRect(), a = anchor.getBoundingClientRect(), w = p.offsetWidth, h = p.offsetHeight;
  let x = a.left + w > b.right - 10 ? a.right - w : a.left; x = Math.max(b.left + 8, Math.min(x, b.right - w - 8)); const y = a.bottom + 6 + h > b.bottom - 8 ? Math.max(b.top + 8, a.top - h - 6) : a.bottom + 6;
  p.style.left = x + 'px'; p.style.top = y + 'px'; ($('[aria-checked=true]', p) ?? $('.mi, input, button', p))?.focus({ preventScroll: true });
}
function closePop(quiet) { const p = $('#pop'); if (p.hidden) return; p.hidden = true; p.innerHTML = ''; const f = popFrom; popFrom = null; f?.removeAttribute('aria-expanded'); if (!quiet) back(f); hold(); }
let mfn = [];
const mi = (t, fn, o = {}) => { mfn.push(fn); return `<button class="mi ${o.bad ? 'bad' : ''}" role="${o.on === undefined ? 'menuitem' : 'menuitemradio'}" ${o.on === undefined ? '' : `aria-checked="${!!o.on}"`} data-act="mi" data-i="${mfn.length - 1}">${o.ic ? ic(o.ic) : ''}<span>${esc(t)}</span>${o.on ? `<span class="end">${ic(I.check)}</span>` : ''}</button>`; };
const menu = (a, build, label) => { mfn = []; pop(a, build(), label); };
let modalFrom = null;
function openModal(html, cls, label) { closePop(true); if ($('#modal').hidden) modalFrom = document.activeElement; clearTimeout(jobs.modal); $('#modal').innerHTML = `<div class="dlg ${cls ?? ''}" role="dialog" aria-modal="true" aria-label="${esc(label)}" tabindex="-1">${html}</div>`; $('#modal').hidden = false; $('.dlg').focus(); hold(); }
function closeModal() { const m = $('#modal'); if (m.hidden) return; m.hidden = true; later('modal', 220, () => { if (m.hidden) m.innerHTML = ''; }); back(modalFrom); hold(); }
function dialog(o) {
  openModal(`<div class="in"><h2>${o.title}</h2><p>${o.body}</p></div><div class="ft">${o.alt ? `<button class="btn" id="da">${o.alt}</button>` : ''}<button class="btn" data-act="mx">Cancel</button><button class="btn ${o.bad ? 'bad' : 'pri'}" id="dk">${o.ok}</button></div>`, '', o.title);
  if (o.bad) $('#modal [data-act=mx]').focus(); else $('#dk').focus(); if (o.alt) $('#da').onclick = () => { closeModal(); o.altFn(); }; $('#dk').onclick = () => { closeModal(); o.fn(); };
}
let tEnd = 0, tLeft = 0;
let gone = null;
function toast(msg, act, ms = 5000, passing, end) {          // passing: untrue as soon as the next try works, so settled() takes it away; end: runs once it is gone, unless its button was pressed
  hideToast(); gone = end; const t = $('#toast'); t.dataset.passing = passing ? 1 : ''; t.innerHTML = `<span>${esc(msg)}</span>${act ? '<button class="btn">' + act.label + '</button>' : ''}<button class="ib" aria-label="Dismiss">${ic(I.x)}</button>`; void t.offsetWidth; t.hidden = false;
  if (act) $('.btn', t).onclick = () => { gone = null; hideToast(); act.fn(); }; $('.ib', t).onclick = hideToast;
  tLeft = ms; run(); t.onpointerenter = t.onfocus = pauseT; t.onpointerleave = run; hold();
}
const hideToast = () => { clearTimeout(jobs.toast); $('#toast').hidden = true; const f = gone; gone = null; f?.(); };
const settled = () => { if ($('#toast').dataset.passing) hideToast(); };
const pauseT = () => { clearTimeout(jobs.toast); tLeft = Math.max(1500, tEnd - Date.now()); };
const run = () => { tEnd = Date.now() + tLeft; later('toast', tLeft, hideToast); };
function hold() { const t = $('#toast'), h = !$('#modal').hidden || !$('#pop').hidden; if (h && !t.classList.contains('held')) pauseT(); if (!h && t.classList.contains('held') && !t.hidden) run(); t.classList.toggle('held', h); }
function soundPop(a) {
  pop(a, `<div class="box"><div class="row" style="justify-content:space-between"><b>Wallpaper sound</b>${sw('sound', S.sound, 'Wallpaper sound')}</div><label class="fl"><span class="mut">Volume <span id="vv">${S.vol}</span>%</span><input type="range" id="vol" min="0" max="100" value="${S.vol}" style="--v:${S.vol}%" aria-label="Volume"></label></div>`, 'Sound', false);
  $('#vol').oninput = e => { putSoon('volume', e.target.value); e.target.style.setProperty('--v', S.vol + '%'); $('#vv').textContent = S.vol; if (!S.sound && S.vol) { put('sound', 1); $('#pop .sw').setAttribute('aria-checked', true); paintNow(); } };
}

/* ---------- first run, frame ---------- */
function firstRun() {
  const pics = list().slice(0, 12), p = S.playlists.find(x => itemsOf(x).length);
  $('#page').innerHTML = `<div class="fr"><div><h1>Your wallpapers are already here</h1><p>Found ${plural(all().length, 'wallpaper')} from Wallpaper Engine${p ? `, with your ${esc(short(p.name, 30))} playlist` : ''}. Nothing was moved or changed.</p><div class="sheetl"><div class="sr"><div>${STARTS}<small>Your wallpaper comes back when you sign in.</small></div>${sw('start', S.start, STARTS)}</div></div><div class="row">${p ? `<button class="btn pri" data-act="frplay" data-pl="${p.id}">Play my ${esc(short(p.name, 30))} playlist</button><button class="btn" data-act="frgo">Look around first</button>` : '<button class="btn pri" data-act="frgo">Choose a wallpaper</button>'}</div></div><div class="wallx" aria-hidden="true">${pics.map(w => `<img ${src(w)} data-of="${w.id}" alt="">`).join('')}</div></div>`;
}
function render() {
  const v = S.view; closePop(true); closeModal(); closeSheet();
  $$('[data-view]').forEach(b => { if (b.closest('#bar-top')) b.dataset.view === v && !S.firstrun ? b.setAttribute('aria-current', 'page') : b.removeAttribute('aria-current'); });
  $('#tabs').style.visibility = $('#gear').style.visibility = S.firstrun ? 'hidden' : '';
  if (S.firstrun) firstRun(); else ({ library, discover, playlists, settings })[v](); note(); $('#page').scrollTop = S.y[spot()] ?? 0; $('#win').dataset.pics = S.size; paintNow(); mica(); lift();
}
const spot = () => inPl() ? 'pl' : S.view === 'discover' && S.by ? 'by' : S.view, keepSpot = () => { if (S.view !== 'settings') S.y[spot()] = $('#page').scrollTop; };          // every page comes back where it was left; Settings starts at its top
const arrive = (e = $('#page')) => { if (!still.matches) e.animate({ opacity: [0, 1], translate: ['0 8px', '0 0'] }, { duration: 170, easing: 'cubic-bezier(.2, .8, .2, 1)' }); };
/* one level back: the mouse's back button and Alt + Left */
function outOne() { if (!$('#pop').hidden) return closePop(); if (!$('#modal').hidden) return closeModal(); if (!$('#sheet').hidden) return closeSheet(); if (inPl()) return A.allpl(); if (S.view === 'discover' && S.by) return A.allby(); if (S.view === 'settings') go('library'); }
const go = v => { keepSpot(); if (spot() === v) S.y[v] = 0; if (S.view === v) S.pl = null; S.by = ''; S.view = v; render(); arrive(); $('#page').focus({ preventScroll: true }); };        // pressing the tab you're on goes to its top
const maxed = on => { const b = $('#max'); b.innerHTML = ic(on ? 'E923' : 'E922'); b.setAttribute('aria-label', on ? 'Restore' : 'Maximise'); maxPlace(); };
/* where the maximise button is, so Windows can offer its snap layouts there */
function maxPlace() { const r = $('#max').getBoundingClientRect(), k = devicePixelRatio, t = [r.left, r.top, r.width, r.height].map(v => Math.round(v * k)).join(' '); if (t !== maxPlace.t) { maxPlace.t = t; say('maxrect', t); } }

/* ---------- clicks ---------- */
const A = {
  set: (b, id) => setWall(id, inPl()), fav: (b, id) => fav(id), more: (b, id) => b.closest('.card').dataset.far ? dmenu(b, id) : wmenu(b, id),
  mi: b => { const fn = mfn[+b.dataset.i]; closePop(); fn(); }, mx: closeModal, sx: closeSheet,
  prev: () => step(-1), next: () => step(1), pp: playPause, off: () => S.on ? turnOff() : playPause(), sound: soundPop, nowinfo: () => S.on ? details(S.now ?? S.setting) : playPause(),
  sort: b => menu(b, () => '<div class="mh">Sort by</div>' + Object.entries(SORTS).map(([k, t]) => mi(t, () => { S.sort = k; store(); libGrid(); $('#page').scrollTop = 0; }, { on: S.sort === k })).join('') + '<hr><div class="mh">Picture size</div>' + Object.entries(SIZES).map(([k, t]) => mi(t, () => { S.size = k; store(); $('#win').dataset.pics = k; $('[data-act=sort]')?.focus(); }, { on: S.size === k })).join(''), 'Sort and picture size'),
  favonly: b => { S.favOnly = !S.favOnly; b.setAttribute('aria-pressed', S.favOnly); b.innerHTML = ic(S.favOnly ? I.heartOn : I.heart) + '<span class="lbl">Favourites</span>'; libGrid(true); }, showall: () => { S.q = ''; S.favOnly = false; S.lf = F0(); library(); $('#page').focus({ preventScroll: true }); }, showmature: () => { put('mature', 1); redraw(); $('#page').focus({ preventScroll: true }); },
  add: () => say('add'), clear: b => { const i = $('#' + b.dataset.for); i.value = ''; i.dispatchEvent(new Event('input', { bubbles: true })); i.focus(); },
  sw: b => { const k = b.dataset.k, on = b.getAttribute('aria-checked') !== 'true'; b.setAttribute('aria-checked', on); if (k === 'shuffle') { plOf(S.pl).shuffle = on; syncLists(); again(); return $('.opts .sw').focus(); } if (k === 'unk') { cur().unk = on; return ffresh(); } if (k === 'dfit') { S.dfit = on; return ffresh(); } if (k === 'start') { C.start = on; pull(); return ask(`sets\nstart\t${on ? 1 : 0}`); } put(k, on ? 1 : 0); if (k === 'mature') { syncLists(); if (S.view === 'library' || S.view === 'discover') ffresh(); } if (k === 'sound') { paintNow(); if (sheetId) details(sheetId); } if (S.view === 'settings') { keepY(settings); if (!$('#pop').hidden) $('#pop .sw')?.focus(); } },
  key: b => record(b), close: () => say('close'), min: () => say('min'), max: () => say('max'),
  stopwe: b => { if (b.dataset.busy) return; b.dataset.busy = 1; b.innerHTML = '<span class="ring"></span>Stopping…'; say('stopother'); let n = 0; const look = () => { say('tell'); if (++n < 10) return later('we', 600, look); $('#note').hidden = true; note(); toast("Wallpaper Engine didn't stop. You can quit it from its own icon beside the clock.", null, 8000, true); }; later('we', 500, look); }, notex: () => { S.noteOff = true; note(); },
  ...SHEET, ...BROWSE, ...LISTS, ...DISCOVER, ...SETTINGS,
  frgo: () => { S.firstrun = false; store(); render(); arrive(); $('#page .shot')?.focus({ preventScroll: true }); }, frplay: b => { A.frgo(); playPl(plOf(b.dataset.pl)); },
};
const press = b => $$('button', b.parentElement).forEach(x => x.setAttribute('aria-pressed', x === b));
const keepY = fn => { const y = $('#page').scrollTop; fn(); $('#page').scrollTop = y; };
const rePop = fn => { const a = popFrom; closePop(true); fn(a); };
/* recording a shortcut: the controller lets go of its own ones meanwhile, or pressing one would run it */
let rec = null;
function record(b) { if (rec === b) return stopRec(); stopRec(); rec = b; say('do', 'keys\toff'); b.classList.add('rec'); b.textContent = 'Press the keys…'; }
function stopRec() { if (!rec) return; const b = rec; rec = null; b.classList.remove('rec'); b.textContent = keyText(S.keys[b.dataset.k]); ask('keys\ton'); }

document.addEventListener('click', e => {
  const t = e.target; if (rec && t !== rec) stopRec();
  if (!$('#pop').hidden && !t.closest('#pop') && !(popFrom && popFrom.contains(t))) closePop(true);
  if (t.id === 'modal') return closeModal();
  const v = t.closest('[data-view]'); if (v) return go(v.dataset.view);
  const b = t.closest('[data-act]'); if (b && A[b.dataset.act]) A[b.dataset.act](b, b.closest('.card')?.dataset.id);
});
document.addEventListener('contextmenu', e => { if (e.target.closest('input')) return; e.preventDefault(); const c = e.target.closest('#page .card'); if (c) A.more($('.more', c), c.dataset.id); });
document.addEventListener('input', e => { const i = e.target; if (i.id === 'lq') { S.q = i.value; $('.search .clr').hidden = !i.value; libGrid(); } if (i.id === 'dq') { S.dq = i.value; $('.search .clr').hidden = !i.value; if (!i.value.trim()) S.qsort = null; fsync(); later('disc', i.value.trim() ? 450 : 60, () => { if (S.view === 'discover' && !S.by) { $('#page').scrollTop = 0; look(); } }); } });
document.addEventListener('keydown', e => {
  if (rec) { e.preventDefault(); if (e.key === 'Escape') return stopRec(); if (['Control', 'Alt', 'Shift', 'Meta', 'AltGraph'].includes(e.key)) return; const b = rec, k = b.dataset.k; if (e.key === 'Backspace') { put(`key.${k}`, ''); settled(); return stopRec(); }
    const key = { ' ': 'Space', ArrowRight: 'Right', ArrowLeft: 'Left', ArrowUp: 'Up', ArrowDown: 'Down' }[e.key] ?? (/^Key[A-Z]$|^Digit\d$/.test(e.code) ? e.code.slice(-1) : e.key.length === 1 ? e.key.toUpperCase() : e.key), cmd = OS === 'mac' && e.metaKey, combo = [e.ctrlKey && 'Ctrl', e.altKey && 'Alt', e.shiftKey && 'Shift', cmd && 'Cmd', key].filter(Boolean);
    if (combo.length < 2 || !(e.ctrlKey || e.altKey || cmd)) { toast(by('Use Ctrl or Alt with another key.', 'Use Control, Option or Command with another key.'), null, 5000, true); return stopRec(); } const c = combo.join(' + '), dup = Object.keys(S.keys).find(x => x !== k && S.keys[x] === c); if (dup) { toast(`${keyText(c)} is already used for “${NAMES[dup]}”.`, null, 5000, true); return stopRec(); }
    put(`key.${k}`, c); settled(); return stopRec(); }
  const p = $('#pop'), m = $('#modal');
  if (e.key === 'Escape') { if (!p.hidden) return closePop(); if (!m.hidden) return closeModal(); if (!$('#sheet').hidden) return closeSheet(); const s = document.activeElement; if (s?.type === 'search' && s.value) return $('.clr', s.parentElement).click(); return; }
  if (!p.hidden && p.getAttribute('role') === 'menu' && ['ArrowDown', 'ArrowUp', 'Home', 'End'].includes(e.key)) { e.preventDefault(); const r = $$('.mi', p), i = r.indexOf(document.activeElement); return r[e.key === 'Home' ? 0 : e.key === 'End' ? r.length - 1 : (i + (e.key === 'ArrowDown' ? 1 : -1) + r.length) % r.length].focus(); }
  if (e.key === 'Tab') { const box = !p.hidden ? p : !m.hidden ? m : null; if (box) { const r = $$('button, input, select, [href]', box).filter(x => x.offsetParent && !x.hidden && !x.disabled), i = r.indexOf(document.activeElement); if (e.shiftKey ? i <= 0 : i === r.length - 1) { e.preventDefault(); r[e.shiftKey ? r.length - 1 : 0]?.focus(); } } return; }
  const typing = /^(INPUT|SELECT)$/.test(document.activeElement?.tagName);
  if (e.altKey && e.key === 'ArrowLeft') { e.preventDefault(); return outOne(); }
  if (((e.key === '/' && !typing) || ((OS === 'mac' ? e.metaKey : e.ctrlKey) && e.key.toLowerCase() === 'f')) && m.hidden) { const s = $('#page .search input'); if (s) { e.preventDefault(); closeSheet(); s.focus(); s.select(); } return; }
  if (!$('#sheet').hidden && m.hidden && p.hidden && !typing && ['ArrowLeft', 'ArrowRight'].includes(e.key)) { e.preventDefault(); return sheetStep(e.key === 'ArrowRight' ? 1 : -1); }
  const c = document.activeElement?.closest?.('.card'); if (!c || typing) return;
  if (e.key.toLowerCase() === 'f' && !e.ctrlKey && m.hidden && !c.dataset.far) return fav(c.dataset.id);
  if (e.key === 'Delete' && m.hidden && S.view === 'library') return get(c.dataset.id)?.steam && !get(c.dataset.id).base ? (OS === 'win' ? removeIt : hide)(c.dataset.id) : drop(c.dataset.id);
  if ((e.key === 'ContextMenu' || (e.shiftKey && e.key === 'F10')) && m.hidden) { e.preventDefault(); A.more($('.more', c), c.dataset.id); return; }
  if (e.key.startsWith('Arrow')) { const r = $$('.card:not([hidden])', c.parentElement), i = r.indexOf(c), cols = r.filter(x => x.offsetTop === r[0].offsetTop).length, n = r[i + { ArrowRight: 1, ArrowLeft: -1, ArrowDown: cols, ArrowUp: -cols }[e.key]]; if (n) { e.preventDefault(); $('.shot', n).focus(); n.scrollIntoView({ block: 'nearest' }); } }
});
/* previews move on hover */
document.addEventListener('pointerover', e => { const s = e.target.closest?.('.card .shot'); if (!s || s.dataset.h || still.matches) return; const w = get(s.closest('.card').dataset.id), u = w && w.type !== 'Picture' && !S.bad.has(w.id) && film(w); if (!u) return; s.dataset.h = 1;
  const t = setTimeout(() => { const v = document.createElement('video'); v.muted = v.loop = v.playsInline = true; v.src = u; dress(v, w.id); v.dataset.dress = w.id; $('img', s).after(v); v.play().then(() => v.classList.add('on')).catch(() => {}); }, 140);
  s.addEventListener('pointerleave', () => { clearTimeout(t); delete s.dataset.h; const v = $('video', s); if (v) { v.removeAttribute('src'); v.load(); v.remove(); } }, { once: true }); });
document.addEventListener('error', e => { if (e.target.tagName === 'IMG') e.target.removeAttribute('src'); }, true);
/* tooltips stay inside the window */
let tip; const dropTip = () => { clearTimeout(jobs.tip); tip?.remove(); tip = null; };
document.addEventListener('pointerover', e => { const b = e.target.closest?.('[data-tip]'); if (b && b === dropTip.on && tip) return; dropTip(); dropTip.on = b; if (!b || b.getAttribute('aria-expanded') === 'true') return; later('tip', 350, () => { if (!b.isConnected || !b.matches(':hover')) return; tip = Object.assign(document.createElement('div'), { id: 'tip', textContent: b.dataset.tip }); document.body.append(tip); const r = b.getBoundingClientRect(), w = tip.offsetWidth, h = tip.offsetHeight; tip.style.left = Math.max(6, Math.min(innerWidth - w - 6, r.left + r.width / 2 - w / 2)) + 'px'; tip.style.top = (r.bottom + h + 12 > innerHeight || b.closest('#now') ? r.top - h - 7 : r.bottom + 7) + 'px'; }); });
document.addEventListener('pointerdown', dropTip); document.documentElement.addEventListener('pointerleave', dropTip);
['mousedown', 'mouseup'].forEach(t => document.addEventListener(t, e => { if (e.button !== 3) return; e.preventDefault(); if (t === 'mouseup') outOne(); }));
/* the header is lifted off the pictures only while it is stuck to the top */
const lift = () => { const g = $('#page'), h = $('#page > .head'); g.classList.toggle('down', !!h && g.scrollTop > 6 && h.getBoundingClientRect().top <= g.getBoundingClientRect().top + 1); if (h) { g.style.setProperty('--hh', h.offsetHeight + 'px'); g.style.setProperty('--gut', g.offsetWidth - g.clientWidth + 'px'); } };
$('#page').addEventListener('scroll', lift, { passive: true }); addEventListener('resize', () => { lift(); maxPlace(); if (!$('#pop').hidden) closePop(); });
/* Ctrl + scroll changes the picture size, as in File Explorer */
let sized = 0; $('#win').addEventListener('wheel', e => { if (!e.ctrlKey) return; e.preventDefault(); if (!$('#page .grid') || Date.now() - sized < 180) return; const k = Object.keys(SIZES), v = k[k.indexOf(S.size) + (e.deltaY < 0 ? 1 : -1)]; if (!v) return; sized = Date.now(); S.size = v; store(); $('#win').dataset.pics = v; }, { passive: false });
/* dropping files, and putting a playlist in order; nothing else can be dragged in or out */
let dragId = null; const dz = document.documentElement;
dz.addEventListener('dragstart', e => { const c = e.target.closest?.('#plg .card[draggable]'); if (!c) return e.preventDefault(); dragId = c.dataset.id; dropTip(); e.dataTransfer.effectAllowed = 'move'; e.dataTransfer.setData('text/plain', ''); setTimeout(() => c.classList.add('drag')); });
dz.addEventListener('dragenter', e => { e.preventDefault(); if (dragId) e.dataTransfer.dropEffect = 'move'; });          // without this, letting go right after crossing onto another picture counts as nowhere
dz.addEventListener('dragover', e => { e.preventDefault(); if (dragId) { e.dataTransfer.dropEffect = 'move'; const o = e.target.closest?.('#plg .card'), c = $(`#plg [data-id="${dragId}"]`); if (o && c && o !== c && !o.dataset.go) { const b = o.getBoundingClientRect(), after = e.clientX > b.left + b.width / 2, at = after ? o.nextElementSibling : o; if (at !== c && !(after && o.nextElementSibling === c)) glide(() => o.parentElement.insertBefore(c, at)); } return; } const f = [...e.dataTransfer.types].includes('Files') && started; e.dataTransfer.dropEffect = f ? 'copy' : 'none'; if (f && $('#drop').hidden) { const p = plOf(inPl()); $('#drop span').textContent = `Drop to add to ${p ? `“${short(p.name)}”` : 'your library'}`; $('#drop').hidden = false; } });
dz.addEventListener('dragleave', e => { if (!e.relatedTarget) $('#drop').hidden = true; });
const dropped = keep => { if (!dragId) return; dragId = null; const p = plOf(inPl()), n = $$('#plg .card').map(c => c.dataset.id); if (keep && p && n.join() !== itemsOf(p).join()) setItems(p, reorder(p, n)); else again(true); };
dz.addEventListener('dragend', () => dropped(false));
dz.addEventListener('drop', e => { e.preventDefault(); $('#drop').hidden = true; if (dragId) return dropped(true); if (started && e.dataTransfer.files.length) say('drop', '', e.dataTransfer.files); });
/* coming back to the window: files may have moved meanwhile. Hidden: nothing moves in here */
addEventListener('focus', () => { if (started) check(); }); addEventListener('blur', stopRec);
document.addEventListener('visibilitychange', () => { const v = $('#sheet video'); if (v) document.hidden ? v.pause() : v.play().catch(() => {}); if (document.hidden) $$('.shot video').forEach(x => x.remove()); else if (started) measure(); });
addEventListener('pagehide', flush);
say('ready');
