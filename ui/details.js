'use strict';
/* One wallpaper: how it looks (fit, speed, colours) and the details sheet. */
const LOOKS = [['', 'None', ''], ['vivid', 'Vivid', 'saturate(1.45) contrast(1.08)'], ['soft', 'Soft', 'contrast(.86) brightness(1.07) saturate(.9)'], ['warm', 'Warm', 'url(#fwarm)'], ['cool', 'Cool', 'url(#fcool)'], ['night', 'Night', 'url(#fnight)'], ['faded', 'Faded', 'sepia(.4) contrast(.88) brightness(1.06)'], ['mono', 'Mono', 'grayscale(1)']];
const WP = { fit: 'fill', x: 50, y: 50, zoom: 100, speed: 100, vol: 100, flip: false, look: '', b: 100, c: 100, s: 100, h: 0 };
const wp = id => ({ ...WP, ...S.wp[id] });
const altered = id => Object.keys(WP).some(k => wp(id)[k] !== WP[k]);

function setWp(id, patch) {
  const n = { ...S.wp[id], ...patch }; for (const k in WP) if (n[k] === WP[k]) delete n[k]; S.wp[id] = n; sendWp(id);
  $$(`[data-dress="${id}"]`).forEach(e => dress(e, id));
}
const colours = g => [LOOKS.find(l => l[0] === g.look)?.[2], g.b !== 100 && `brightness(${g.b / 100})`, g.c !== 100 && `contrast(${g.c / 100})`, g.s !== 100 && `saturate(${g.s / 100})`, g.h && `hue-rotate(${g.h}deg)`].filter(Boolean).join(' ');
function dressCss(id) {
  const g = wp(id), z = g.zoom / 100, f = colours(g);
  return `object-fit:${{ fill: 'cover', all: 'contain', stretch: 'fill' }[g.fit] ?? 'cover'};object-position:${g.x}% ${g.y}%;` + (f ? `filter:${f};` : '')
    + (z !== 1 || g.flip ? `transform-origin:0 0;transform:${g.flip ? 'translateX(100%) scaleX(-1) ' : ''}translate(${g.x * (1 - z)}%,${g.y * (1 - z)}%) scale(${z});` : '');
}
function dress(el, id) { el.style.cssText = dressCss(id); if (el.tagName === 'VIDEO') el.playbackRate = el.defaultPlaybackRate = wp(id).speed / 100; }

/* does moving it left-right or up-down change anything right now? */
const ratioOf = id => { const w = get(id), k = META[w?.file], m = dims(w?.res); return k ? k.w / k.h : m ? m[1] / m[2] : 16 / 9; };
function room(id, W, H) {                                          // free play in pixels; negative = the picture is bigger than the screen
  const g = wp(id), r = ratioOf(id), z = g.zoom / 100, big = g.fit === 'fill', wide = r > W / H;
  const pw = g.fit === 'stretch' ? W : wide === big ? H * r : W, ph = g.fit === 'stretch' ? H : wide === big ? H : W / r;
  return { x: W - pw * z, y: H - ph * z };
}
const moves = id => { const s = mainScreen(), q = room(id, 1000 * s.w / s.h, 1000); return { x: Math.abs(q.x) > 8, y: Math.abs(q.y) > 8 }; };

/* ---------- rows ---------- */
const UNIT = { zoom: v => `${v}%`, speed: v => `${v / 100}×`, vol: v => `${v}%`, x: v => v === 50 ? 'Centre' : `${v}%`, y: v => v === 50 ? 'Centre' : `${v}%`, b: v => `${v}%`, c: v => `${v}%`, s: v => `${v}%`, h: v => `${v}°` };
const range = (attr, v, min, max, stepBy, name, text, off) => `<input type="range" ${attr} min="${min}" max="${max}" step="${stepBy}" value="${v}" style="--v:${(v - min) / (max - min) * 100}%" aria-label="${esc(name)}" aria-valuetext="${esc(text)}" ${off ? 'disabled' : ''}>`;
const wrow = (id, k, name, min, max, stepBy = 1, off = false) => { const v = wp(id)[k]; return `<label class="rw" ${off ? 'data-off' : ''}><span>${name}</span>${range(`data-wp="${k}"`, v, min, max, stepBy, name, UNIT[k](v), off)}<output>${UNIT[k](v)}</output></label>`; };
const tidy = v => String(+(+v).toFixed(2));
function ownRow(r, v) {                                             // one of the artist's own options
  const k = `data-k="${esc(r.k)}"`, n = esc(r.n);
  if (r.t === 'bool') return `<div class="rw two"><span>${n}</span><button class="sw" role="switch" aria-checked="${!!v}" data-act="own" ${k} aria-label="${n}"></button></div>`;
  if (r.t === 'combo') return `<label class="rw two"><span>${n}</span><select class="field" data-own="${esc(r.k)}">${r.o.map(([t, x]) => `<option value="${esc(x)}" ${x === String(v) ? 'selected' : ''}>${esc(t)}</option>`).join('')}</select></label>`;
  if (r.t === 'color') return `<label class="rw two"><span>${n}</span><input type="color" data-own="${esc(r.k)}" value="${esc(v)}"></label>`;
  return `<label class="rw"><span title="${n}">${n}</span>${range(`data-own="${esc(r.k)}"`, v, r.min, r.max, r.step, r.n, tidy(v))}<output>${tidy(v)}</output></label>`;
}
/* an option that only matters while another one is on ("watercaustics.value > 0") */
function applies(r, now) { const m = /^\s*([\w.-]+?)\.value\s*(==|===|!=|!==|>|<|>=|<=)\s*['"]?([^'"\s&|]*)['"]?\s*$/.exec(r.c ?? ''); if (!m || !(m[1] in now)) return true; const a = now[m[1]], b = m[3], n = x => x === true || x === 'true' ? 1 : x === false || x === 'false' ? 0 : Number.isNaN(+x) ? x : +x, x = n(a), y = n(b); return { '==': x === y, '===': x === y, '!=': x !== y, '!==': x !== y, '>': x > y, '<': x < y, '>=': x >= y, '<=': x <= y }[m[2]]; }
const chosen = w => S.draft[w.id] ?? S.opt[w.id] ?? {};
const ownNow = w => Object.fromEntries(optsOf(w).rows.map(r => [r.k, chosen(w)[r.k] ?? r.d]));
function ownPart(w) {
  const { rows, less } = optsOf(w), now = ownNow(w), fit = rows.filter(r => applies(r, now)), all = S.ownAll === w.id || fit.length <= 7; if (!rows.length && !less) return '';
  return `<div class="grp">${head('Its own options', rows.length ? 'oreset' : '', rows.some(r => now[r.k] !== r.d))}${(all ? fit : fit.slice(0, 6)).map(r => ownRow(r, now[r.k])).join('')}
      ${all ? '' : `<button class="btn quiet sm" data-act="ownall">Show all ${fit.length}</button>`}
      ${less ? `<p class="mut hint">${rows.length ? 'Its clock, music and mouse options are left out, because' : 'It only has clock, music or mouse options, and'} a recording can't follow them.</p>` : ''}</div>`;
}
const head = (t, act, on) => `<div class="hd"><b>${t}</b>${act ? `<button class="btn quiet sm" data-act="${act}" ${on ? '' : 'disabled'}>Reset</button>` : ''}</div>`;

function settingsOf(id) {
  const w = get(id), g = wp(id), m = moves(id), film = w.type === 'Video', mute = film && !S.sound, colour = ['b', 'c', 's', 'h'].some(k => g[k] !== WP[k]);
  return `<div class="grp">${head('Settings', 'wreset', altered(id))}
      <span class="seg wide" role="group" aria-label="How it fits your screen">${[['fill', 'Fill screen'], ['all', 'Show all'], ['stretch', 'Stretch']].map(([k, t]) => `<button data-act="fit" data-v="${k}" aria-pressed="${g.fit === k}">${t}</button>`).join('')}</span>
      ${wrow(id, 'zoom', 'Zoom', 100, 200)}${wrow(id, 'x', 'Left and right', 0, 100, 1, !m.x)}${wrow(id, 'y', 'Up and down', 0, 100, 1, !m.y)}
      ${w.type === 'Picture' ? '' : wrow(id, 'speed', 'Speed', 25, 200, 5)}${film ? wrow(id, 'vol', 'Volume', 0, 100, 1, mute) + (mute ? '<p class="mut hint">Wallpaper sound is off. <button class="lnk" data-act="wsound">Turn it on</button></p>' : '') : ''}
      <div class="rw two"><span>Flip left to right</span><button class="sw" role="switch" aria-checked="${g.flip}" data-act="flip" aria-label="Flip left to right"></button></div></div>
    <div class="grp"><div class="hd"><b>Look</b></div><div class="looks" role="group" aria-label="Look">${LOOKS.map(([k, t, f]) => `<button data-act="look" data-v="${k}" aria-pressed="${g.look === k}"><span><img ${src(w)} data-of="${id}" alt="" ${f ? `style="filter:${f}"` : ''}></span>${t}</button>`).join('')}</div>
      <button class="fold" data-act="adj" aria-expanded="${!!S.adj}">${ic(I.down)}Adjust colours${colour && !S.adj ? '<span class="mut">changed</span>' : ''}</button>
      <div ${S.adj ? '' : 'hidden'}>${wrow(id, 'b', 'Brightness', 50, 150)}${wrow(id, 'c', 'Contrast', 50, 150)}${wrow(id, 's', 'Saturation', 0, 200)}${wrow(id, 'h', 'Hue', -180, 180)}</div></div>${isLive(w) ? ownPart(w) : ''}`;
}

/* ---------- the sheet ---------- */
let sheetId = null, sheetFrom = null;
const lasts = s => s >= 60 ? `${Math.floor(s / 60)} min ${Math.round(s % 60)} s` : s >= 1 ? `${Math.round(s)} s` : '';
function aboutOf(w) {
  const live = isLive(w), m = META[w.file], f = fact(w), key = keyOf(w), copy = live ? taping(w) ? 'Being made' : stale(w) ? 'Recorded with other options' : light(w) ? 'Ready' : C.none.includes(key) ? 'Not needed, nothing moves in it' : missingFile(w) ? '' : 'Made the first time you use it' : w.type !== 'Video' || OS !== 'win' ? '' : C.copy?.key === key ? 'Being made' : light(w) ? 'Ready' : C.none.includes(key) ? 'Not needed, it is already light' : missingFile(w) ? '' : 'Made the first time you use it';
  return [['Type', w.type === 'Web' ? 'Web page' : w.type], ['Length', m?.sec && lasts(m.sec)], ['Resolution', m && !m.copy ? `${m.w} × ${m.h}` : sizeText(w.res)], ['File', f?.bytes > (live ? 1e5 : 0) && mbText(f.bytes)], ['Genre', w.genre !== 'Unspecified' && w.genre], [live ? 'Recording' : 'Light copy', copy]].filter(x => x[1]).map(([a, b]) => `<dt>${a}</dt><dd>${esc(b)}</dd>`).join('');
}
const aboutNow = () => { const d = $('#facts'), w = get(sheetId); if (!d || !w) return; const h = aboutOf(w); if (d.dataset.h !== h) { d.dataset.h = h; d.innerHTML = h; } redoBar(); if (isLive(w) && $('#pv') && $('#pv').dataset.v !== film(w)) details(w.id); };
/* the bar at the bottom: a new recording is needed, or being made */
function redoBar() {
  const b = $('#redo'), w = get(sheetId); if (!b || !w) return; const tape = taping(w), wait = !tape && (queued(w) || S.redo.has(w.id)), differs = textOf(w, chosen(w)) !== textOf(w) || stale(w), key = tape ? 'run' : wait ? 'wait' : differs && !missingFile(w) ? 'ask' : ''; b.hidden = !key;
  if (b.dataset.k !== key) { b.dataset.k = key; b.innerHTML = !key ? '' : key === 'ask' ? '<p>This needs a new recording, up to a minute.</p><button class="btn pri" data-act="redo">Record again</button>' : `<span class="ring"></span><p>${key === 'wait' ? '<span id="rw"></span>' : 'Recording, <span id="rp"></span>%'}<small class="mut">You can close this and carry on.</small></p>`; }
  if (tape) $('#rp').textContent = tape.pct; if (key === 'wait') { const t = C.copy ? C.copy.live ? 'Waiting for another recording to finish' : 'Waiting for a lighter copy to finish' : 'Starting the recording…'; if ($('#rw').textContent !== t) $('#rw').textContent = t; }
}
function redo(id) { const w = get(id); if (!w) return; if (S.draft[id]) { S.opt[id] = S.draft[id]; delete S.draft[id]; store(); } S.redo.add(id); sendOptions(); recordAgain(w); redoBar(); aboutNow(); }
/* while nothing was recorded yet, or when it was already recorded like this before, a change simply counts */
function setOwn(k, v, redraw) {
  const id = sheetId, w = get(id), n = { ...chosen(w), [k]: v }, d = optsOf(w).rows.find(r => r.k === k).d; if (v === d) delete n[k]; setOwnAll(w, n, redraw || optsOf(w).rows.some(r => r.c?.includes(k)));
  const bar = $('#redo'), row = $(`#sheet [data-k="${CSS.escape(k)}"], #sheet [data-own="${CSS.escape(k)}"]`)?.closest('.rw'); if (row && !bar.hidden) { const hid = row.getBoundingClientRect().bottom + 10 - bar.getBoundingClientRect().top; if (hid > 0) $('#sheet').scrollTop += hid; }
}
function setOwnAll(w, n, redraw) {
  const free = (!recsOf(w).length && !taping(w) && !queued(w) && !(S.on && S.now === w.id)) || madeWith(w, textOf(w, n)); if (free) { S.opt[w.id] = n; if (!Object.keys(n).length) delete S.opt[w.id]; delete S.draft[w.id]; store(); later('opts', 250, sendOptions); } else S.draft[w.id] = n;
  if (redraw) details(w.id); else redoBar(); const r = $('#sheet [data-act=oreset]'); if (r) { const now = ownNow(w); r.disabled = !optsOf(w).rows.some(x => now[x.k] !== x.d); }
}
/* draws the sheet; what comes back shows it, with the scroll place and the focus kept if it was this one already */
function putSheet(id, title, body) {
  const sh = $('#sheet'), again = sheetId === id && !sh.hidden, y = sh.scrollTop, old = again ? $('#pv') : null;
  const a = again && sh.contains(document.activeElement) ? document.activeElement.dataset : null;
  const at = a && (a.act ? `[data-act="${a.act}"]${a.v === undefined ? '' : `[data-v="${a.v}"]`}` : a.wp ? `[data-wp="${a.wp}"]` : null);
  const open = !sh.hidden, row = sheetRow(), at0 = row.indexOf(id), stepper = at0 >= 0 && row.length > 1 ? `<button class="ib" data-act="sprev" aria-label="Previous in this list" data-tip="Previous (Left arrow)" ${at0 ? '' : 'disabled'}>${ic(I.left)}</button><button class="ib" data-act="snext" aria-label="Next in this list" data-tip="Next (Right arrow)" ${at0 < row.length - 1 ? '' : 'disabled'}>${ic(I.right)}</button>` : '';
  if (sh.hidden) sheetFrom = document.activeElement; if (!again) S.adj = false; sheetId = id;
  sh.innerHTML = `<div class="top"><span>${title}</span>${stepper}<button class="ib" data-act="sx" aria-label="Close details" data-tip="Close">${ic(I.x)}</button></div>${body()}`;
  if (old && $('#pv') && old.dataset.v === $('#pv').dataset.v && old.className === $('#pv').className && old.firstElementChild?.tagName === $('#pv').firstElementChild?.tagName) { $('#pv').replaceWith(old); $('video', old)?.play().catch(() => {}); }
  return () => { sh.hidden = $('#scrim').hidden = false; if (again) { sh.style.animation = 'none'; sh.scrollTop = y; if (at) $(at, sh)?.focus({ preventScroll: true }); } else { sh.style.animation = open ? 'none' : ''; sh.scrollTop = 0; sh.focus({ preventScroll: true }); } };
}
function details(id) {
  const w = get(id); if (!w) { const d = D.get(id); return d && farDetails(d); } const v = film(w);
  const problem = missingFile(w) ? `<div class="grp"><b>This file is missing</b><p>It was moved or deleted. ${w.steam ? 'Steam can download it again: on its Steam page, press Unsubscribe and then Subscribe.' : 'Put it back where it was, or remove it from your library.'}</p></div>`
    : S.bad.get(id) === 'slow' ? '<div class="grp"><b>Why it didn\'t start</b><p>It took too long. Your ' + PC + ' may have been busy just then, so try it again.</p></div>'
    : S.bad.get(id) && OS === 'win' ? `<div class="grp"><b>Why it didn't start</b><p>${{ open: 'Wallpaper Engine was open. Quit it from its icon beside the clock, then set this one again.', none: 'Backdrop needs Wallpaper Engine to record it, and it isn\'t installed here.' }[S.bad.get(id)] ?? 'Backdrop couldn\'t record it. Try it again. If that doesn\'t help, see if it plays in Wallpaper Engine itself.'}</p></div>`
    : S.bad.has(id) ? `<div class="grp"><b>Why it won't play</b><p>The ${w.type === 'Video' ? 'video' : 'picture'} is damaged or ${OS === 'linux' && w.type === 'Video' ? 'needs a codec this computer doesn\'t have. Fedora gets more codecs from RPM Fusion, openSUSE from Packman' : `uses a format ${by('Windows', 'this Mac', 'Backdrop')} can't read`}. ${w.steam ? 'On its Steam page, press Unsubscribe and then Subscribe to download it again, or hide it.' : 'Try another copy of the file.'}</p></div>` : '';
  const show = putSheet(id, 'Details', () => `
    <div class="pv" id="pv" data-v="${isLive(w) ? esc(v) : ''}">${w.type !== 'Picture' && v && !still.matches ? `<video src="${esc(v)}" ${img(w) ? `poster="${esc(img(w))}"` : ''} data-dress="${id}" muted loop autoplay playsinline></video>` : `<img ${w.type === 'Picture' && fact(w)?.ok && fact(w).url ? `src="${esc(fact(w).url)}"` : src(w)} data-dress="${id}" alt="">`}</div>
    <h2>${esc(w.title)}</h2>${byLine(w.byId, w.by)}<div class="row act"><button class="btn pri" data-act="sset"></button><button class="btn" data-act="sfav" aria-pressed="${S.favs.has(id)}" aria-label="Favourite" data-tip="Favourite">${ic(S.favs.has(id) ? I.heartOn : I.heart)}</button>${w === GHOST ? '' : `<button class="btn" data-act="spl" aria-label="Playlists" aria-haspopup="menu" data-tip="Add to a playlist">${ic(I.add)}</button>`}<button class="btn" data-act="smore" aria-label="More" aria-haspopup="menu" data-tip="More">${ic(I.more)}</button></div>${problem}
    ${settingsOf(id)}
    <div class="grp"><div class="hd"><b>About</b></div><dl id="facts"></dl></div>${isLive(w) && !light(w) && !missingFile(w) && !C.none.includes(keyOf(w)) ? '<div class="grp"><p class="mut">This one is drawn live. Backdrop records it once, which takes up to a minute, and then plays the recording. It won\'t react to your mouse or music.</p></div>' : ''}<div id="redo" class="redo" hidden></div>`);
  aboutNow(); show(); paint(); const pv = $('#pv'), el = pv.firstElementChild; dress(el, id); grab(id);
  const learn = () => { const x = el.videoWidth || el.naturalWidth, h = el.videoHeight || el.naturalHeight; if (!x || !h || (el.tagName === 'IMG' && w.type !== 'Picture')) return; META[w.file] = { w: x, h, sec: el.duration || 0, copy: v.includes('//copies.') }; if (sheetId === id) { grab(id); aboutNow(); } };
  if (!el.dataset.on) { el.dataset.on = 1; el.addEventListener(el.tagName === 'VIDEO' ? 'loadedmetadata' : 'load', learn); learn(); }
  pv.onpointerdown = e => {
    const m = moves(id); if (!m.x && !m.y) return; pv.setPointerCapture(e.pointerId); const g = wp(id), q = room(id, pv.clientWidth, pv.clientHeight), far = v => Math.abs(v) < 24 ? 24 * Math.sign(v || -1) : v, cut = v => Math.round(Math.max(0, Math.min(100, v)));
    pv.onpointermove = v => { const dx = (v.clientX - e.clientX) * (g.flip ? -1 : 1), p = {}; if (m.x) p.x = cut(g.x + 100 * dx / far(q.x)); if (m.y) p.y = cut(g.y + 100 * (v.clientY - e.clientY) / far(q.y)); setWp(id, p); for (const k in p) showRow(k, p[k]); grab(id); };
    pv.onpointerup = pv.onpointercancel = () => { pv.onpointermove = null; };
  };
}
function showRow(k, v) { const i = $(`#sheet [data-wp="${k}"]`); if (!i) return; i.value = v; i.style.setProperty('--v', (v - i.min) / (i.max - i.min) * 100 + '%'); i.setAttribute('aria-valuetext', UNIT[k](v)); i.nextElementSibling.textContent = UNIT[k](v); }
function grab(id) {                                                 // which position sliders do something, and whether Reset has anything to do
  const m = moves(id); $('#pv')?.classList.toggle('can', m.x || m.y); const r = $('#sheet [data-act=wreset]'); if (r) r.disabled = !altered(id);
  for (const k of ['x', 'y']) { const i = $(`#sheet [data-wp="${k}"]`); if (i) { i.disabled = !m[k]; const r = i.closest('.rw'); r.toggleAttribute('data-off', !m[k]); if (m[k]) delete r.dataset.tip; else r.dataset.tip = wp(id).fit === 'fill' ? 'Zoom in to move it this way' : 'The whole picture is showing'; } }
}
function closeSheet() { const sh = $('#sheet'); if (sh.hidden) return; sh.hidden = $('#scrim').hidden = true; $$('video', sh).forEach(v => v.pause()); later('sheet', 240, () => { if (sh.hidden) sh.innerHTML = ''; }); sheetId = null; back(sheetFrom); }
/* left and right through the wallpapers on the page behind, without closing */
const sheetRow = () => $$('#page .card').map(c => c.dataset.id);
function sheetStep(d) {
  const r = sheetRow(), i = r.indexOf(sheetId), id = r[i + d]; if (i < 0 || !id) return; const act = document.activeElement?.dataset.act; details(id);
  const c = $(`#page .card[data-id="${id}"]`); c.scrollIntoView({ block: 'nearest' }); sheetFrom = $('.shot', c); const b = act && $(`#sheet .top [data-act="${act}"]:not(:disabled)`); b?.focus({ preventScroll: true });
}

/* ---------- copies, and the same settings for all ---------- */
function copyWp(id) {
  const w = get(id);
  openModal(`<form id="cf"><div class="in"><h2>Make a copy</h2><p>The copy starts with the settings this one has now. You can then change either one. It takes no extra space${isLive(w) ? ' until its options need their own recording' : ''}.</p><label class="fl"><span>Name of the copy</span><input class="field" id="cn" maxlength="80" value="${esc(short(w.title, 60))} (copy)"></label><p class="errt" id="ce"></p></div><div class="ft"><button type="button" class="btn" data-act="mx">Cancel</button><button class="btn pri">Make a copy</button></div></form>`, '', 'Make a copy');
  $('#cn').focus(); $('#cn').select(); $('#cn').oninput = () => { $('#ce').textContent = ''; $('#cn').classList.remove('err'); };
  $('#cf').onsubmit = e => {
    e.preventDefault(); const t = $('#cn').value.trim(); if (!t) { $('#ce').textContent = 'Give it a name.'; $('#cn').classList.add('err'); return $('#cn').focus(); }
    const n = { ...w, id: 'c' + Date.now(), base: w.base ?? w.id, title: t, added: Date.now() / 1000 }; OWN = [n, ...OWN]; S.wp[n.id] = { ...S.wp[id] }; sendWp(n.id); if (isLive(w)) { S.opt[n.id] = { ...chosen(w) }; sendOptions(); } store();
    closeModal(); if (S.view === 'library') libGrid(); toast(`“${short(t)}” is in your library.`, { label: 'Open it', fn: () => details(n.id) }, 7000);
  };
}
function forAll(id) {
  const g = wp(id), part = Object.fromEntries(['speed', 'look', 'b', 'c', 's', 'h', 'vol'].map(k => [k, g[k]])), n = all().length;
  dialog({ title: `Use this speed, volume and look for all ${n}?`, body: 'Every wallpaper in your library gets the speed, volume, look and colours this one has now. How each one fits your screen stays as it is.', ok: 'Use for all', fn: () => {
    const was = structuredClone(S.wp); all().forEach(w => setWp(w.id, part)); if (sheetId) details(sheetId); toast(`All ${n} wallpapers use these settings now.`, { label: 'Undo', fn: () => { S.wp = was; all().forEach(w => sendWp(w.id)); $$('[data-dress]').forEach(e => dress(e, e.dataset.dress)); if (sheetId) details(sheetId); } }, 8000); } });
}

const SHEET = {
  sset: b => { if (b.getAttribute('aria-disabled') === 'true') return; setWall(sheetId, inPl()); }, spl: b => plMenu(b, sheetId), sprev: () => sheetStep(-1), snext: () => sheetStep(1), sfav: () => fav(sheetId), smore: b => get(sheetId) ? menu(b, () => moreItems(sheetId), 'More') : dmenu(b, sheetId),
  fit: b => { setWp(sheetId, { fit: b.dataset.v }); details(sheetId); }, look: b => { setWp(sheetId, { look: b.dataset.v }); press(b); grab(sheetId); }, flip: b => { setWp(sheetId, { flip: !wp(sheetId).flip }); b.setAttribute('aria-checked', wp(sheetId).flip); grab(sheetId); },
  own: b => setOwn(b.dataset.k, b.getAttribute('aria-checked') !== 'true', true), ownall: () => { S.ownAll = sheetId; details(sheetId); $('#sheet').focus({ preventScroll: true }); }, redo: () => { redo(sheetId); $('#sheet').focus({ preventScroll: true }); },
  oreset: () => { const w = get(sheetId), was = chosen(w); setOwnAll(w, {}, true); toast("Its options are back to the artist's own.", { label: 'Undo', fn: () => setOwnAll(w, was, sheetId === w.id) }); },
  adj: () => { S.adj = !S.adj; details(sheetId); }, wsound: () => { put('sound', 1); paintNow(); details(sheetId); },
  wreset: () => { const id = sheetId, was = S.wp[id]; S.wp[id] = {}; setWp(id, {}); details(id); toast('Settings are back to normal.', { label: 'Undo', fn: () => { S.wp[id] = was; setWp(id, {}); if (sheetId === id) details(id); } }); },
};
document.addEventListener('input', e => {
  const i = e.target, k = i.dataset?.own; if (!sheetId || !k || !i.closest('#sheet')) return; const r = optsOf(get(sheetId)).rows.find(x => x.k === k);
  if (r.t === 'slider') { i.style.setProperty('--v', (i.value - i.min) / (i.max - i.min) * 100 + '%'); i.setAttribute('aria-valuetext', tidy(i.value)); i.nextElementSibling.textContent = tidy(i.value); } setOwn(k, r.t === 'slider' ? +i.value : i.value, r.t === 'combo');
});
document.addEventListener('input', e => { const i = e.target, k = i.dataset?.wp; if (!sheetId || !k) return; const v = +i.value; setWp(sheetId, { [k]: v }); showRow(k, v); grab(sheetId); });
