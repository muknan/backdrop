'use strict';
/* Playlists: the controller keeps and runs them; this window shows and changes them. */
const EVERY = [5, 10, 30, 60, 1440, 'signin', 'never'], DAY = [7, 19], NIGHT = [19, 7];
const plOf = id => S.playlists.find(p => p.id === id);
const inPl = () => S.view === 'playlists' && S.pl ? S.pl : '';                    // the playlist on the page, if one is
const everyText = n => n === 'signin' ? 'when I sign in' : n === 'never' ? 'only when I press Next' : n === 1440 ? 'every day' : n >= 60 && n % 60 === 0 ? (n === 60 ? 'every hour' : `every ${n / 60} hours`) : n === 1 ? 'every minute' : `every ${n} minutes`;
const cap = t => t[0].toUpperCase() + t.slice(1);
/* what it shows and plays: not what is hidden, gone from Steam, or not playable yet. Those keep their place for when they come back */
const itemsOf = p => p.items.filter(id => { const w = get(id); return w && w !== GHOST && shows(w); });

/* ---------- to and from the controller ---------- */
function readLists(text) {
  S.playlists = []; for (const l of text.split('\n')) {
    const c = l.split('\t'), p = S.playlists.at(-1); if (c[0] === 'list' && c[1]) S.playlists.push({ id: c[1], name: c[2], every: c[3] === '-1' ? 'signin' : c[3] === '0' ? 'never' : +c[3] || 30, shuffle: c[4] === '1', hours: +c[5] >= 0 ? [+c[5], +c[6]] : null, items: [] });
    else if ((c[0] === 'item' || c[0] === 'gone') && p && c[1] && !p.items.includes(c[1])) p.items.push(c[1]);
  }
}
const listRows = () => S.playlists.map(p => { const on = new Set(itemsOf(p)); return `list\t${p.id}\t${line(p.name)}\t${{ signin: -1, never: 0 }[p.every] ?? p.every}\t${p.shuffle ? 1 : 0}\t${p.hours?.join('\t') ?? '-1\t-1'}\n` + p.items.map(id => on.has(id) ? `item\t${id}\t${line(get(id).file)}\t${line(get(id).title)}\n` : `gone\t${id}\n`).join(''); }).join('');
function syncLists() { if (!started) return; const t = listRows(); if (t === syncLists.t) return; syncLists.t = t; ask('lists\n' + t); }
/* the first time: the playlists he made in Wallpaper Engine */
function bringLists(text) {
  const seen = new Set(); S.playlists = []; for (const u of Object.values(parse(text) ?? {})) for (const l of Array.isArray(u?.general?.playlists) ? u.general.playlists : []) {
    const items = [...new Set((Array.isArray(l?.items) ? l.items : []).map(i => /[\\/]431960[\\/](\d+)[\\/]/.exec(typeof i === 'string' ? i : i?.file ?? '')?.[1]).filter(Boolean))], name = String(l?.name || 'Playlist').slice(0, 60), s = l?.settings ?? {}, n = Math.round(+s.delay); if (!items.length || seen.has(name)) continue; seen.add(name);
    S.playlists.push({ id: `p${Date.now()}${S.playlists.length}`, name, items, every: /log/i.test(s.mode) ? 'signin' : /never/i.test(s.mode) ? 'never' : /day/i.test(s.mode) ? 1440 : n >= 1 && n <= 1440 ? n : 30, shuffle: s.order === 'random', hours: null });
  }
}

/* ---------- the pages ---------- */
const again = move => { if (S.view === 'playlists') regrid(playlists, move); };
const quad = p => { const i = itemsOf(p), few = i.length < 4; return `<span class="quad ${few ? 'one' : ''}">${i.slice(0, few ? 1 : 4).map(id => `<span><img ${src(get(id))} data-dress="${id}" style="${dressCss(id)}" alt=""></span>`).join('')}${i.length ? '' : ic(I.list)}</span>`; };
function playlists() {
  const p = S.pl && plOf(S.pl); if (!p) return allLists(); const items = itemsOf(p), few = p.items.length - items.length, later = p.items.filter(i => LATER.ids.has(i)).length, mature = S.mature ? 0 : p.items.filter(i => get(i)?.rating === 'Mature' && !S.hidden.has(i)).length;
  const tail = !few ? '' : [mature && `${plural(mature, 'mature wallpaper')} ${mature === 1 ? 'is' : 'are'} left out. <button class="lnk" data-act="showmature">Show ${mature === 1 ? 'it' : 'them'}</button>`, later && `${plural(later, 'more')} from Wallpaper Engine ${later === 1 ? "isn't" : "aren't"} shown. Backdrop plays videos and pictures for now.`.replace('mores', 'more')].filter(Boolean).map(t => `<p>${t}</p>`).join('');
  $('#page').innerHTML = `<button class="btn quiet back" data-act="allpl">${ic(I.back)}All playlists</button><div class="head"><div class="ttl"><h1>${esc(p.name)}</h1><span class="mut">${plural(items.length, 'wallpaper')}</span></div><div class="tools"><button class="btn pri" id="plplay" data-act="plplay" ${items.length ? '' : 'hidden'}></button><button class="btn" data-act="addto">${ic(I.add)}Add wallpapers</button><button class="ib" data-act="plmore" aria-label="More for this playlist" aria-haspopup="menu" data-tip="More">${ic(I.more)}</button></div></div>
    <div class="opts"><span class="lab">Change<button class="btn" data-act="every" aria-haspopup="menu">${cap(everyText(p.every))}${ic(I.down)}</button></span><span class="lab" data-tip="No repeats until all have played">${sw('shuffle', p.shuffle, 'Shuffle')}Shuffle</span><span class="lab">Plays<button class="btn" data-act="hours" aria-haspopup="menu">${cap(hoursText(p.hours))}${ic(I.down)}</button></span></div>${p.every === 'signin' && !S.start ? `<p class="mut under">Backdrop doesn't start with Windows yet, so this can't happen by itself. <button class="lnk" data-act="startwin">Start it with Windows</button></p>` : ''}${p.hours ? `<p class="mut under">It takes over by itself at ${hourText(p.hours[0])}. ${after(p)}</p>` : ''}
    ${items.length ? `<div class="grid" id="plg">${items.map((i, n) => card(get(i), { drag: !p.shuffle, far: n > 40 })).join('')}</div>` : `<div class="empty">${ic(I.add)}<h2>${few ? 'Nothing to play here yet' : 'This playlist is empty'}</h2><p>Add a few wallpapers and press Play.</p><div class="row"><button class="btn pri" data-act="addto">Add wallpapers</button></div></div>`}${tail ? `<div class="tail">${tail}</div>` : ''}`;
  paint(); lift();
}
function allLists() {
  S.pl = null; const row = p => `<div class="pl"><button class="open" data-act="openpl" data-pl="${p.id}">${quad(p)}<span><b>${esc(p.name)}</b><span>${plural(itemsOf(p).length, 'wallpaper')}</span><span>${cap((p.hours ? hoursText(p.hours) + ', ' : '') + everyText(p.every).replace('I ', 'you '))}</span><span class="live" hidden>${HERE}</span></span></button><button class="ib go" data-act="plgo" data-pl="${p.id}" ${itemsOf(p).length ? '' : 'hidden'}></button></div>`;
  $('#page').innerHTML = `<div class="head"><div class="ttl"><h1>Playlists</h1></div>${S.playlists.length ? `<div class="tools"><button class="btn pri" data-act="newpl">${ic(I.add)}New playlist</button></div>` : ''}</div>${S.playlists.length ? `<div class="pls">${S.playlists.map(row).join('')}</div>`
    : `<div class="empty">${ic(I.list)}<h2>No playlists yet</h2><p>A playlist changes your wallpaper by itself, as often as you like.</p><div class="row"><button class="btn pri" data-act="newpl">New playlist</button></div></div>`}`; paint(); lift();
}
function paintLists() {
  $$('#page .pl').forEach(e => { const g = $('.go', e), id = g.dataset.pl, live = S.on && S.list === id, on = live && S.playing, t = `${on ? 'Pause' : 'Play'} ${plOf(id)?.name}`; $('.live', e).hidden = !live; if (g.getAttribute('aria-label') === t) return; g.innerHTML = ic(on ? I.pause : I.play); g.setAttribute('aria-label', t); g.dataset.tip = on ? 'Pause' : 'Play'; });
  const b = $('#plplay'), on = S.on && S.playing && S.list === S.pl; if (b && b.dataset.on !== String(on)) { b.dataset.on = on; b.innerHTML = on ? `${ic(I.pause)}Pause` : `${ic(I.play)}Play`; }
}
/* when it changes next, for the bar at the bottom */
function nextText(p) {
  if (p.every === 'signin') return ', changes when you sign in'; if (p.every === 'never' || !C.due) return ''; if (itemsOf(p).length < 2) return ''; if (p.every === 1440) return ', next one tomorrow'; const m = Math.max(1, Math.ceil((C.due - Date.now()) / 60000)); return m < 60 ? `, next in ${m} min` : `, next in ${Math.floor(m / 60)} h${m % 60 ? ` ${m % 60} min` : ''}`;
}
setInterval(() => { if (started && !document.hidden && S.list && S.playing) paintNow(); }, 15000);

/* ---------- playing and changing one ---------- */
function playPl(p) {
  if (!itemsOf(p).length) return toast('Add a wallpaper to it first.'); if (itemsOf(p).every(i => missingFile(get(i)))) return toast('All its files are missing.', null, 5000, true);
  if (S.on && S.list === p.id && !C.trouble) return playPause(); ask(`playlist\t${p.id}`);
}
function setItems(p, items, msg) { const was = p.items; p.items = items; syncLists(); again(true); if (msg) toast(msg, { label: 'Undo', fn: () => { p.items = was; syncLists(); again(true); } }); }
const reorder = (p, order) => { const on = new Set(order), q = [...order]; return p.items.map(i => on.has(i) ? q.shift() : i); };          // the ones that aren't shown keep their place
function move(p, a, b) { const n = itemsOf(p), [x] = n.splice(a, 1); n.splice(b, 0, x); setItems(p, reorder(p, n)); $(`#plg [data-id="${x}"]`)?.scrollIntoView({ block: 'nearest' }); }
function inOrOut(id, plId) {
  const p = plOf(plId), was = p.items, out = was.includes(id), put = v => { p.items = v; syncLists(); again(true); }; put(out ? was.filter(i => i !== id) : [...was, id]);
  toast(`${out ? 'Removed from' : 'Added to'} “${short(p.name)}”.`, { label: 'Undo', fn: () => put(was) });
}
const plMenu = (a, id) => menu(a, () => (S.playlists.length ? '<div class="mh">Playlists</div>' : '') + S.playlists.map(p => mi(p.name, () => inOrOut(id, p.id), { ic: I.list, on: p.items.includes(id) })).join('') + (S.playlists.length ? '<hr>' : '') + mi('New playlist…', () => { picker(null, id); }, { ic: I.add }), 'Playlists');
function picker(p, first) {
  const isNew = !p, chosen = new Set(first ? [first] : []), pool = all().filter(w => shows(w) && !p?.items.includes(w.id)).sort((a, b) => (b.id === first) - (a.id === first) || b.added - a.added || a.title.localeCompare(b.title)); let n = S.playlists.length + 1; while (S.playlists.some(x => x.name === `Playlist ${n}`)) n++;
  if (!pool.length) return isNew ? toast('Add a video or picture to your library first.') : toast('Everything in your library is in it already.');
  openModal(`<div class="in"><h2>${isNew ? 'New playlist' : `Add to “${esc(p.name)}”`}</h2>${isNew ? `<label class="fl"><span>Name</span><input class="field" id="pn" value="Playlist ${n}" maxlength="60" autocomplete="off" spellcheck="false"></label><p class="errt" id="pe"></p>` : ''}<div class="pick">${searchBox('pq', '', 'Search your library')}<button class="btn quiet" id="pall"></button></div><div class="grid" id="pg">${pool.map((w, i) => card(w, { act: 'pick', far: i > 24 })).join('')}</div><p class="mut" id="pnone" hidden>Nothing matches.</p></div><div class="ft"><span class="mut" id="ph" role="status"></span><button class="btn" data-act="mx">Cancel</button><button class="btn pri" id="pok"></button></div>`, 'wide', isNew ? 'New playlist' : 'Add wallpapers');
  const seen = () => $$('#pg .card:not([hidden])'), mark = c => { const on = chosen.has(c.dataset.id); c.classList.toggle('sel', on); $('.shot', c).setAttribute('aria-pressed', on); };
  const upd = () => { const k = chosen.size, b = $('#pok'), v = seen(), every = v.length > 0 && v.every(c => chosen.has(c.dataset.id)); b.textContent = isNew ? 'Create playlist' : k ? `Add ${plural(k, 'wallpaper')}` : 'Add wallpapers'; b.setAttribute('aria-disabled', !k); $('#ph').textContent = k ? `${k} chosen` : 'Choose at least one'; $('#ph').style.color = ''; $('#pall').textContent = every ? 'Choose none' : 'Choose all'; $('#pall').disabled = !v.length; };
  $$('#pg .card').forEach(mark); upd(); if (isNew) { $('#pn').focus(); $('#pn').select(); $('#pn').oninput = () => { $('#pe').textContent = ''; $('#pn').classList.remove('err'); }; } else $('#pq').focus();
  $('#pg').onclick = e => { const c = e.target.closest('.card'); if (!c) return; const id = c.dataset.id; chosen.has(id) ? chosen.delete(id) : chosen.add(id); mark(c); upd(); };
  $('#pall').onclick = () => { const v = seen(), every = v.every(c => chosen.has(c.dataset.id)); v.forEach(c => { every ? chosen.delete(c.dataset.id) : chosen.add(c.dataset.id); mark(c); }); upd(); };
  $('#pq').oninput = e => { const q = e.target.value.trim().toLowerCase(); $$('#pg .card').forEach(c => { c.hidden = !get(c.dataset.id)?.title.toLowerCase().includes(q); }); $('#pnone').hidden = seen().length > 0; $('#modal .clr').hidden = !q; upd(); };
  $('#pok').onclick = () => {
    const nm = isNew ? $('#pn').value.trim() : ''; if (isNew && !nm) { $('#pe').textContent = 'Give it a name.'; $('#pn').classList.add('err'); return $('#pn').focus(); }
    if (!chosen.size) { $('#ph').textContent = 'Choose at least one wallpaper first.'; $('#ph').style.color = 'var(--danger)'; return; }
    const ids = pool.map(w => w.id).filter(i => chosen.has(i)); closeModal(); if (!isNew) return setItems(p, [...p.items, ...ids]);
    const l = { id: 'p' + Date.now(), name: nm, items: ids, every: 30, shuffle: true, hours: null }; S.playlists.push(l); syncLists(); keepSpot(); S.pl = l.id; S.y.pl = 0; S.view = 'playlists'; render(); arrive(); $('#plplay').focus({ preventScroll: true });
  };
  $('#modal').onkeydown = e => { if (e.key === 'Enter' && e.target.id === 'pn') { e.preventDefault(); $('#pok').click(); } };
}

/* ---------- its hours ---------- */
const hourText = h => `${h % 12 || 12} ${h < 12 ? 'AM' : 'PM'}`, sameH = (a, b) => a?.join() === b?.join();
const hoursText = h => !h ? 'any time' : `${hourText(h[0])} to ${hourText(h[1])}`;
const inH = (h, x) => h[0] < h[1] ? x >= h[0] && x < h[1] : x >= h[0] || x < h[1];
const clash = (p, h) => S.playlists.find(o => o !== p && o.hours && [...Array(24).keys()].some(x => inH(h, x) && inH(o.hours, x)));
const clashText = c => `“${short(c.name)}” already plays ${hoursText(c.hours)}. Two playlists can't share an hour.`;
const after = p => { const n = S.playlists.find(o => o !== p && o.hours && o.hours[0] === p.hours[1]); return n ? `“${esc(n.name)}” follows at ${hourText(p.hours[1])}.` : `At ${hourText(p.hours[1])}, what was on before comes back.`; };
function setHours(p, h) { const c = h && clash(p, h); if (c) return toast(clashText(c), null, 6500, true); settled(); p.hours = h; syncLists(); keepY(playlists); $('[data-act=hours]')?.focus(); }
function hoursMenu(a) {
  const p = plOf(S.pl), own = p.hours && !sameH(p.hours, DAY) && !sameH(p.hours, NIGHT);
  menu(a, () => mi('Any time, when I start it', () => setHours(p, null), { on: !p.hours }) + mi(`Day, ${hoursText(DAY)}`, () => setHours(p, DAY), { on: sameH(p.hours, DAY) }) + mi(`Night, ${hoursText(NIGHT)}`, () => setHours(p, NIGHT), { on: sameH(p.hours, NIGHT) }) + (own ? mi(cap(hoursText(p.hours)), () => {}, { on: true }) : '') + '<hr>' + mi('Choose the hours…', () => {
    const h = p.hours ?? [18, 23], o = v => [...Array(24).keys()].map(x => `<option value="${x}" ${x === v ? 'selected' : ''}>${hourText(x)}</option>`).join('');
    openModal(`<form id="hf"><div class="in"><h2>When “${esc(p.name)}” plays</h2><div class="pair"><label class="fl"><span>From</span><select class="field" id="h0">${o(h[0])}</select></label><label class="fl"><span>Until</span><select class="field" id="h1">${o(h[1])}</select></label></div><p class="errt" id="he"></p></div><div class="ft"><button type="button" class="btn" data-act="mx">Cancel</button><button class="btn pri">Save</button></div></form>`, '', 'When this playlist plays');
    $('#h0').focus(); $('#h0').onchange = $('#h1').onchange = () => { $('#he').textContent = ''; }; $('#hf').onsubmit = e => { e.preventDefault(); const n = [+$('#h0').value, +$('#h1').value], c = clash(p, n); if (n[0] === n[1] || c) { $('#he').textContent = n[0] === n[1] ? 'Choose two different hours.' : clashText(c); return; } closeModal(); setHours(p, n); };
  }), 'When it plays');
}
function everyMenu(a) {
  const p = plOf(S.pl), set = v => { p.every = v; syncLists(); keepY(playlists); $('[data-act=every]')?.focus(); }, opts = EVERY.includes(p.every) ? EVERY : [...EVERY.slice(0, 5), p.every].sort((x, y) => x - y).concat('signin', 'never');
  menu(a, () => opts.map(v => mi(cap(everyText(v)), () => set(v), { on: p.every === v })).join('') + '<hr>' + mi('Type one…', () => {
    openModal(`<form id="ef"><div class="in"><h2>Change the wallpaper every</h2><label class="fl"><span>Minutes, from 1 to 1,440</span><input class="field" id="ev" inputmode="numeric" autocomplete="off" value="${+p.every || 30}"></label><p class="errt" id="ee"></p></div><div class="ft"><button type="button" class="btn" data-act="mx">Cancel</button><button class="btn pri" id="es">Save</button></div></form>`, '', 'Change the wallpaper every');
    const n = () => { const s = $('#ev').value.replace(/[,\s]/g, ''); return /^\d+$/.test(s) && +s >= 1 && +s <= 1440 ? +s : null; }, chk = () => { const ok = n() !== null; $('#es').setAttribute('aria-disabled', !ok); $('#ev').classList.toggle('err', !ok); $('#ee').textContent = ok ? '' : 'Type a whole number from 1 to 1,440.'; };
    $('#ev').focus(); $('#ev').select(); $('#ev').oninput = chk; $('#ef').onsubmit = e => { e.preventDefault(); chk(); const v = n(); if (v !== null) { closeModal(); set(v); } };
  }), 'How often to change');
}
function rename(p) {
  openModal(`<form id="rf"><div class="in"><h2>Rename playlist</h2><label class="fl"><span>Name</span><input class="field" id="rn" maxlength="60" autocomplete="off" spellcheck="false" value="${esc(p.name)}"></label><p class="errt" id="re"></p></div><div class="ft"><button type="button" class="btn" data-act="mx">Cancel</button><button class="btn pri">Save</button></div></form>`, '', 'Rename playlist'); $('#rn').focus(); $('#rn').select();
  $('#rn').oninput = () => { $('#re').textContent = ''; $('#rn').classList.remove('err'); }; $('#rf').onsubmit = e => { e.preventDefault(); const v = $('#rn').value.trim(); if (!v) { $('#re').textContent = 'Give it a name.'; $('#rn').classList.add('err'); return $('#rn').focus(); } p.name = v; syncLists(); closeModal(); keepY(playlists); paintNow(); $('[data-act=plmore]')?.focus({ preventScroll: true }); };
}
function dropList(p) {
  dialog({ title: `Delete “${esc(p.name)}”?`, body: 'The wallpapers stay in your library.', ok: 'Delete', bad: 1, fn: () => {
    const at = S.playlists.indexOf(p), live = S.on && S.list === p.id && S.now; S.playlists.splice(at, 1); syncLists(); S.pl = null; render(); $('#page').focus({ preventScroll: true });
    toast(`Deleted “${short(p.name)}”.`, { label: 'Undo', fn: () => { S.playlists.splice(at, 0, p); syncLists(); const w = live && S.now === live && !S.list && get(live); if (w) ask(`show\t${w.id}\t${line(w.file)}\t${line(w.title)}\t${p.id}`); if (S.view === 'playlists') render(); } }, 6500);
  } });
}

const LISTS = {
  openpl: b => { keepSpot(); S.pl = b.dataset.pl; S.y.pl = 0; render(); arrive(); $('.back').focus({ preventScroll: true }); }, allpl: () => { const was = S.pl; S.pl = null; render(); arrive(); $(`.pl .open[data-pl="${was}"]`)?.focus({ preventScroll: true }); },
  newpl: () => picker(), addto: () => picker(plOf(S.pl)), every: everyMenu, hours: hoursMenu, plplay: () => playPl(plOf(S.pl)), plgo: b => playPl(plOf(b.dataset.pl)), pick() {},
  plmore: b => { const p = plOf(S.pl); menu(b, () => mi('Rename…', () => rename(p), { ic: I.edit }) + '<hr>' + mi('Delete playlist…', () => dropList(p), { ic: I.del, bad: 1 }), 'Playlist actions'); },
  startwin: () => { C.start = true; pull(); ask('sets\nstart\t1'); keepY(playlists); $('[data-act=every]')?.focus(); toast('Backdrop starts with Windows from now on.'); },
};
