'use strict';
/* Discover: finding wallpapers in the Steam Workshop with his own key. The program asks Steam; this page gets the answers and never sees the
   kept key. Subscribe and Remove go through the Steam program on this PC, which downloads and deletes the files. */
const D = new Map(), PEOPLE = new Map();                            // what Steam said about wallpapers and about their artists, by id
const DS = { trend: 'Trending', top: 'Most popular', rated: 'Top rated', recent: 'Newest' }, RANK = { match: 12, trend: 3, top: 9, rated: 0, recent: 1 };
const SHOP = 431960, TYPES = OS === 'win' ? ['Video', 'Scene', 'Web'] : ['Video'];          // scenes and web pages are drawn by Wallpaper Engine itself, and that only runs on Windows
const SIZE_TAGS = ['Standard Definition', '1280 x 720', '1366 x 768', '1920 x 1080', '2560 x 1440', '3840 x 2160', ...['Standard Definition', '2560 x 1080', '3440 x 1440'].map(t => `Ultrawide ${t}`), ...['Standard Definition', '3840 x 1080', '5120 x 1440', '7680 x 2160'].map(t => `Dual ${t}`), ...['Standard Definition', '4096 x 768', '5760 x 1080', '7680 x 1440', '11520 x 2160'].map(t => `Triple ${t}`), ...['Standard Definition', '720 x 1280', '1080 x 1920', '1440 x 2560', '2160 x 3840'].map(t => `Portrait ${t}`), 'Other resolution', 'Dynamic resolution'];
const PICS = /^https:\/\/(images\.steamusercontent\.com|steamuserimages-a\.akamaihd\.net)\//;

/* ---------- asking Steam ---------- */
const asked = new Map(), shop = (what, arg) => new Promise(r => asked.set(say('shop', `${what}\n${typeof arg === 'string' ? arg : JSON.stringify(arg)}`), r));
const shopIn = d => { const r = asked.get(d.n); asked.delete(d.n); r?.({ code: d.code, got: parse(d.body)?.response ?? {} }); };
const sortNow = () => S.dq.trim() ? S.qsort ?? 'match' : S.dsort;
const shopKey = () => S.by ? `by ${S.by}` : JSON.stringify([S.dq.trim().toLowerCase(), S.df, S.dfit, sortNow(), S.mature]);
const lists = new Map(), cur1 = () => lists.get(shopKey());         // one per search, so going back to it is instant

function asItem(x) {
  const tags = (x.tags ?? []).map(t => String(t.tag ?? '')), pic = String(x.preview_url ?? '').replace(/^http:/, 'https:'), type = TYPES.find(t => tags.some(g => g.toLowerCase() === t.toLowerCase())); if (x.result !== 1 || !type || tags.includes('Preset') || tags.includes('Asset')) return null;
  return { id: String(x.publishedfileid), title: String(x.title || 'No name'), img: PICS.test(pic) ? pic : '', bytes: +x.file_size || 0, subs: +x.subscriptions || 0, made: +x.time_created || 0, updated: +x.time_updated || 0, type, res: tags.find(t => RES.test(t)) ?? '', genre: tags.find(t => GENRES.has(t)) ?? '', rating: tags.find(t => /^(Everyone|Questionable|Mature)$/.test(t)) ?? '', by: String(x.creator ?? '') };
}
/* Steam has no "at least this big": smaller sizes are left out by their tags, and every answer is checked again here */
function want(l) {
  const f = S.df, rest = { numperpage: 50, appid: SHOP, return_tags: true, return_vote_data: false, return_short_description: false, language: 0 }; if (S.by) return ['by', { ...rest, steamid: S.by, page: l.page, numperpage: 100 }];
  const out = ['Application', 'Preset', 'Asset']; if (!S.mature) out.push('Mature'); if (f.min) out.push(...SIZE_TAGS.filter(t => lines(t) === null ? !f.unk : lines(t) < f.min)); if (S.dfit) out.push(...SIZE_TAGS.filter(oddShape));
  return ['find', { ...rest, query_type: RANK[sortNow()], cursor: l.cursor, requiredtags: ['Wallpaper', TYPES.length < 2 ? TYPES[0] : f.type !== 'Any' && f.type, f.genre].filter(Boolean), excludedtags: [...new Set(out)], match_all_tags: true, search_text: S.dq.trim(), ...(sortNow() === 'trend' ? { days: 7 } : {}), cache_max_age_seconds: 300 }];
}
const fits = d => !S.hid.has(d.id) && (S.mature || d.rating !== 'Mature') && (S.by ? true : !S.hidBy.has(d.by) && passes(d, S.df) && (!S.dfit || !oddShape(d.res)));
const found = l => l.ids.map(i => D.get(i)).filter(fits);
/* A busy Steam turns big searches away, and the next try mostly gets through. An empty answer that can't be true counts as turned away too. */
const WAITS = [300, 700, 1500, 2500];
async function askFor(l, k) {
  const [what, arg] = want(l), broad = what === 'find' && !S.dq.trim() && !S.df.genre;
  for (let n = 0; ; n++) {
    const a = await shop(what, n ? { ...arg, cache_max_age_seconds: 0 } : arg), rows = a.got.publishedfiledetails ?? [];
    if (a.code === 200 && !rows.length && (l.seen ? l.seen < l.total * .9 : broad || +a.got.total > 0)) a.code = 503; if (a.code < 500 || !WAITS[n] || k !== shopKey()) return [a, rows];
    await new Promise(r => setTimeout(r, WAITS[n])); if (k !== shopKey()) return [a, rows];
  }
}
async function fetchMore(fresh) {
  const k = shopKey(); let l = lists.get(k); if (!l || fresh) { l = { ids: [], cursor: '*', page: 1, seen: 0, total: 0, code: 0, at: Date.now() }; lists.delete(k); lists.set(k, l); if (lists.size > 24) lists.delete(lists.keys().next().value); }
  if (l.busy || l.end) return; l.busy = true; showFound(); const had = found(l).length;
  for (let i = 0; i < 4 && !l.end; i++) {                          // a strict filter may drop most of a page: look a little further by itself, then wait for him to scroll
    const [a, rows] = await askFor(l, k); l.code = a.code; if (a.code !== 200) break; l.seen += rows.length; l.total = +a.got.total || 0;
    const next = a.got.next_cursor; l.end = !rows.length || (k.startsWith('by ') ? l.page * 100 >= l.total : !next || next === l.cursor); l.cursor = next; l.page++;
    for (const d of rows.map(asItem)) if (d) { D.set(d.id, d); if (!l.ids.includes(d.id)) l.ids.push(d.id); }
    learnNames(rows.map(x => String(x.creator ?? ''))); if (k !== shopKey() || found(l).length - had >= 20) break;
  }
  l.busy = false; if (k === shopKey()) showFound();
}
/* Steam gives artists as numbers; their names come from a second question, for all new ones at once */
async function learnNames(ids) {
  const n = [...new Set(ids)].filter(i => /^\d{17}$/.test(i) && !PEOPLE.has(i)).slice(0, 100); if (!n.length) return; n.forEach(i => PEOPLE.set(i, '')); const a = await shop('who', n.join(',')); if (a.code !== 200) return n.forEach(i => PEOPLE.delete(i));
  for (const p of a.got.players ?? []) PEOPLE.set(String(p.steamid), String(p.personaname ?? '').trim()); if (S.view !== 'discover' && !sheetId) return; const d = D.get(sheetId); if (d && n.includes(d.by) && !get(sheetId)) details(sheetId); if (S.by && n.includes(S.by)) { const h = $('#page .ttl h1'); if (h) h.textContent = nameBy(S.by); }
}
const nameBy = i => PEOPLE.get(i) || 'This artist';
const byLine = (id, name) => !name && !PEOPLE.get(id) ? '' : `<p class="mut">by ${S.key && /^\d{17}$/.test(id ?? '') ? `<button class="lnk" data-act="byart" data-by="${id}">${esc(name || PEOPLE.get(id))}</button>` : esc(name || PEOPLE.get(id))}</p>`;

/* ---------- the page ---------- */
const subs = n => n >= 1e6 ? (n / 1e6).toFixed(1) + 'M' : n >= 1e4 ? Math.round(n / 1e3) + 'K' : n >= 1e3 ? (n / 1e3).toFixed(1) + 'K' : String(n);
const owned = id => !S.left.has(id) && LIB.some(w => w.id === id);
const SUBSCRIBE = by('Subscribe', 'Subscribe on Steam');          // elsewhere Steam's own page does it: it has no way in for other programs there
const gotText = id => { const g = S.got[id]; return g === 'steam' ? 'Waiting for Steam…' : g === 'ask' ? 'Subscribing…' : g === 'start' ? 'Starting Steam…' : g > 0 ? `Downloading… ${g}%` : 'Downloading…'; };
const dsub = d => S.got[d.id] !== undefined ? gotText(d.id) : owned(d.id) ? 'In your library' : `${d.type}<span class="nw"> · ${subs(d.subs)} subscriber${d.subs === 1 ? '' : 's'}</span>`;
function discover() {
  if (!S.key) return keySetup(); if (S.by) return artist();
  $('#page').innerHTML = `<div class="head"><div class="ttl"><h1>Discover</h1><span class="mut" id="fs"></span></div><div class="tools">${searchBox('dq', S.dq, 'Search the Workshop')}<button class="btn" data-act="dsort" aria-haspopup="menu" aria-label="Sort by">${wide('dl', Object.values(DS))}${ic(I.down)}</button>${filterBtn(S.df)}</div></div><div id="res"></div>`; look();
}
const backTo = () => ({ library: 'Library', playlists: 'Playlists' }[S.byFrom] ?? 'Discover');
function artist() {
  const hid = S.hidBy.has(S.by); $('#page').innerHTML = `<button class="btn quiet back" data-act="allby">${ic(I.back)}${backTo()}</button><div class="head"><div class="ttl"><h1>${esc(nameBy(S.by))}</h1><span class="mut" id="fs"></span></div><div class="tools"><button class="btn" data-act="hideby">${ic(hid ? I.eye : I.hide)}${hid ? 'Show in Discover again' : 'Hide from Discover'}</button></div></div><div id="res"></div>`; look();
}
/* what is known already shows at once; anything older than half an hour is asked again, and nothing at all after a minute */
function look() { const l = cur1(); if (l && (l.ids.length || l.end) && l.code === 200 && Date.now() - l.at < (l.ids.length ? 18e5 : 6e4)) return showFound(); fetchMore(true); }
const note4 = code => code === 0 ? [I.offline, "You're offline", 'Discover needs the internet. Everything in your library still works.'] : code === 401 || code === 403 ? [I.warn, "Steam didn't accept your key", 'It may have been removed or replaced on Steam. Connect again with the key from its key page.'] : code === 429 ? [I.warn, 'Too many searches', 'Steam asks for a short break. Try again in a minute.'] : [I.warn, "Steam isn't answering", 'This is on their side. Try again in a minute.'];
const skels = n => '<div class="skel"></div>'.repeat(n);
function showFound() {
  const res = $('#res'), l = cur1(); if (S.view !== 'discover' || !res || !l) return; fsync(); const r = found(l), q = S.dq.trim(), n = fcount(S.df), cards = $$('.card', res);
  if (l.busy && !l.ids.length) { if (cards.length) res.classList.add('wait'); else res.innerHTML = `<div class="grid sq" aria-label="Loading" aria-busy="true">${skels(18)}</div>`; return; } res.classList.remove('wait');
  const end = l.busy ? '<div class="tail mid"><span class="ring"></span></div>' : l.code !== 200 && r.length ? `<div class="tail mid"><p>${l.code === 0 ? "You're offline." : "Steam isn't answering."} <button class="lnk" data-act="dmore">Try again</button></p></div>` : !l.end ? '<div class="tail mid" id="dend"><button class="btn" data-act="dmore">Show more</button></div>' : '';
  if (!r.length && !l.busy) { const [i, h, p] = l.code !== 200 ? note4(l.code) : S.by ? [I.person, 'Nothing to show', S.hid.size ? 'What this artist made is hidden or gone from Steam.' : 'This artist has no wallpapers you can use here.'] : [I.search, q ? `Nothing called “${esc(short(q, 30))}”` : 'Nothing matches these filters', n ? `Your filters are on: ${esc(fwords(S.df))}.` : 'Try fewer or different words.'];
    res.innerHTML = `<div class="empty">${ic(i)}<h2>${h}</h2><p>${p}</p><div class="row">${l.code === 401 || l.code === 403 ? '<button class="btn pri" data-act="newkey">Connect again</button>' : ''}${l.code !== 200 ? `<button class="btn ${l.code === 401 || l.code === 403 ? '' : 'pri'}" data-act="dmore">Try again</button><button class="btn" data-view="library">Go to Library</button>` : S.by ? '' : `${n ? '<button class="btn pri" data-act="fclear">Clear filters</button>' : ''}${q ? `<button class="btn ${n ? '' : 'pri'}" data-act="dclear">Clear search</button>` : ''}${!l.end ? '<button class="btn" data-act="dmore">Look further</button>' : ''}`}</div></div>`; return; }
  const same = cards.length && cards.length <= r.length && cards.every((c, i) => c.dataset.id === r[i].id) ? cards.length : 0, draw = d => farCard(d, S.by ? '' : q);
  if (same) { const g = $('.grid', res); g.insertAdjacentHTML('beforeend', r.slice(same).map(draw).join('')); r.slice(0, same).forEach((d, i) => subNow(cards[i], d)); $('.tail', res)?.remove(); g.insertAdjacentHTML('afterend', end); }          // more of the same list: what is there stays as it is
  else regrid(() => { res.innerHTML = `<div class="grid sq">${r.map(draw).join('')}</div>${end}`; }, showFound.move);
  showFound.move = false; $$('#res .card:not([data-on])').forEach(c => { c.dataset.on = 1; near.observe(c); }); const e = $('#dend'); if (e) more.observe(e);
}
const farCard = (d, q) => `<article class="card" data-id="${d.id}" data-far="1"><button class="shot" data-act="dopen" aria-label="${esc(d.title)}"><canvas></canvas><span class="cap">Details</span></button><button class="ib fav" data-act="dget" aria-label="Subscribe to ${esc(d.title)}" data-tip="Subscribe" ${free(d.id) ? '' : 'hidden'}>${ic(I.get)}</button><button class="ib more" data-act="more" aria-label="More for ${esc(d.title)}" aria-haspopup="menu">${ic(I.more)}</button><h3 title="${esc(d.title)}">${hl(d.title, q)}</h3><p class="sub">${dsub(d)}</p></article>`;
const free = id => S.got[id] === undefined && !owned(id);
const subNow = (c, d) => { const p = $('.sub', c), h = dsub(d); if (p && p.innerHTML !== h) p.innerHTML = h; $('.fav', c).hidden = !free(d.id); };
/* Many of Steam's pictures move. Thirty of them moving at once is noise and work, so a card shows the first frame and moves only under the pointer. */
const thumb = d => d.img && `${d.img}?imw=384&imh=384&ima=fit&impolicy=Letterbox`;
const seen = (margin, fn) => { let o; return { observe: e => (o ??= new IntersectionObserver(es => es.forEach(x => { if (x.isIntersecting) { o.unobserve(x.target); fn(x.target); } }), { root: $('#page'), rootMargin: `${margin}px 0px` })).observe(e) }; };
const near = seen(600, t => {
  const c = $('canvas', t), d = D.get(t.dataset.id); if (!c || !d?.img || c.width !== 300) return; const i = new Image(); i.decoding = 'async';
  i.onload = () => { const k = Math.min(i.naturalWidth, i.naturalHeight), n = Math.min(k, 384); if (!k) return; c.width = c.height = n; c.getContext('2d').drawImage(i, (i.naturalWidth - k) / 2, (i.naturalHeight - k) / 2, k, k, 0, 0, n, n); c.classList.add('on'); }; i.src = thumb(d);
}), more = seen(900, () => fetchMore());
document.addEventListener('pointerover', e => { const s = e.target.closest?.('.card[data-far] .shot'), d = s && D.get(s.parentElement.dataset.id); if (!d?.img || s.dataset.h || still.matches) return; s.dataset.h = 1;
  const t = setTimeout(() => { const i = Object.assign(new Image(), { alt: '', draggable: false }); i.onload = () => { if (s.dataset.h) $('canvas', s).after(i); }; i.src = thumb(d); }, 160); s.addEventListener('pointerleave', () => { clearTimeout(t); delete s.dataset.h; $('img', s)?.remove(); }, { once: true }); });
const subsNow = () => $$('#res .card[data-far]').forEach(c => { const d = D.get(c.dataset.id); if (d) subNow(c, d); });

/* ---------- one of them ---------- */
const when = s => new Date(s * 1000).toLocaleDateString('en', { year: 'numeric', month: 'long', day: 'numeric' });
function farDetails(d) {
  const st = S.got[d.id], dl = [['Type', d.type], ['Resolution', sizeText(d.res) || 'Not given'], ['Download', d.bytes && mbText(d.bytes)], ['Genre', d.genre !== 'Unspecified' && d.genre], ['Published', d.made && when(d.made)], ['Updated', d.updated > d.made + 86400 && when(d.updated)]].filter(x => x[1]).map(([a, b]) => `<dt>${a}</dt><dd>${esc(b)}</dd>`).join('');
  putSheet(d.id, 'From the Steam Workshop', () => `<div class="pv sqr" id="pv">${d.img ? `<img src="${esc(d.img)}" alt="">` : ''}</div><h2>${esc(d.title)}</h2>${byLine(d.by)}<p class="mut">${d.subs.toLocaleString('en')} subscriber${d.subs === 1 ? '' : 's'}</p>
    <div class="row act">${st !== undefined ? `<button class="btn pri" id="gt" aria-disabled="true"><span class="ring"></span><span>${gotText(d.id)}</span></button><button class="btn" data-act="unwait">Cancel</button>` : owned(d.id) ? '<button class="btn" aria-disabled="true">In your library</button>' : `<button class="btn pri" data-act="getit">${SUBSCRIBE}</button>`}<button class="btn" data-act="smore" aria-label="More" aria-haspopup="menu" data-tip="More">${ic(I.more)}</button></div>
    ${st !== undefined ? `<p class="mut">${st === 'steam' ? 'Press Subscribe on the page that Steam opens.' : 'You can carry on.'} You'll get a message here when it's ready.</p>` : owned(d.id) ? '' : `<p class="mut">Steam downloads it${d.bytes ? ` (${mbText(d.bytes)})` : ''} and it appears in your library.</p>`}
    <div class="grp"><div class="hd"><b>About</b></div><dl>${dl}</dl></div>${farNote(d)}`)();
}
const farNote = d => d.type === 'Video' ? '' : `<div class="grp"><p class="mut">This one is drawn live. Backdrop records it once, which takes up to a minute, and then plays the recording. It won't react to your mouse or music.</p></div>`;
function getIt(id) {
  if (!S.engine) return dialog({ title: "Wallpaper Engine isn't installed", body: `Steam only downloads these wallpapers to a ${PC} that has Wallpaper Engine installed. It doesn't have to be running.`, ok: 'Open its page on Steam', fn: () => say('steam', id) });
  if (S.got[id] !== undefined) return; if (OS !== 'win') { setGot(id, 'steam'); return say('steam', id); } if (S.leaving === id) hideToast(); S.left.delete(id); store(); setGot(id, 'ask'); say('sub', id); if (sheetId === id) $('#sheet [data-act=unwait]')?.focus({ preventScroll: true });
}
/* one wallpaper's progress, or undefined when it is over */
function setGot(id, v) { const was = S.got[id]; if (v === undefined) delete S.got[id]; else S.got[id] = v; coming(); subsNow(); if (sheetId !== id || get(id)) return; const t = $('#gt span + span'); if (t && was !== undefined && v !== undefined) t.textContent = gotText(id); else details(id); }
/* how Steam is getting on with what was asked */
function steamIn(d) {
  const t = short(get(d.id)?.title ?? D.get(d.id)?.title ?? 'it', 40), why = d.code === 11 ? "Steam didn't start. Open it, sign in, and try again." : d.code === 10 ? `Backdrop can't reach Steam on this ${PC}.` : d.code === 13 ? "Steam didn't answer. Check your internet connection and try again." : "Steam didn't accept it. Try again in a minute.";
  if (d.add) { if (S.got[d.id] === undefined) return; if (d.code) { setGot(d.id); return toast(`Couldn't subscribe to “${t}”. ${why}`, { label: 'Open on Steam', fn: () => say('steam', d.id) }, 10000, true); } return setGot(d.id, d.starting ? 'start' : d.at ?? (S.got[d.id] === 'ask' ? 0 : S.got[d.id])); }
  if (d.code && S.left.has(d.id)) { S.left.delete(d.id); store(); redraw(); subsNow(); toast(`Couldn't remove “${t}”. ${why}`, null, 10000, true); }
}
/* He removed one: it goes from the library at once, and Steam is told when he can't undo it any more. */
function removeIt(id) {
  const w = get(id), t = w?.title ?? D.get(id)?.title ?? 'this wallpaper'; if (S.on && (S.now === id || S.setting === id)) return toast('It is on your desktop. Set another wallpaper first.', null, 5000, true);
  dialog({ title: `Remove “${esc(short(t, 60))}”?`, body: "Steam unsubscribes you and deletes its files from this PC. You can find it in Discover again.", ok: 'Remove', bad: 1, fn: () => {
    hideToast(); S.left.set(id, Math.floor(Date.now() / 1000)); store(); say('off', id); say('do', `forget\t${id}`); if (sheetId === id) closeSheet(); S.leaving = id; redraw(); subsNow();
    toast(`Removed “${short(t)}”.`, { label: 'Undo', fn: () => { S.leaving = ''; S.left.delete(id); store(); say('keep', id); redraw(); subsNow(); } }, 6500, false, () => { if (S.leaving === id) { S.leaving = ''; say('unsub', id); } });
  } });
}
const coming = () => say('coming', Object.keys(S.got).join(' '));
function comingIn(d) { if (d.down && ['ask', 'start', 'steam'].includes(S.got[d.id])) setGot(d.id, 0); }
/* it is here: the library has it already when this runs */
function arrived(news) {
  const mine = news.filter(w => S.got[w.id] !== undefined); mine.forEach(w => delete S.got[w.id]); subsNow(); if (sheetId && mine.some(w => w.id === sheetId)) details(sheetId);
  if (news.length) toast(news.length === 1 ? `“${short(news[0].title)}” is in your library.` : `${news.length} new wallpapers are in your library.`, news.length === 1 && get(news[0].id) ? { label: 'Set as wallpaper', fn: () => setWall(news[0].id) } : null, 8000);
}
const dmenu = (a, id) => { const d = D.get(id), n = PEOPLE.get(d.by); menu(a, () => (sheetId === id ? '' : mi('Details', () => details(id), { ic: I.info })) + (free(id) ? mi(SUBSCRIBE, () => getIt(id), { ic: I.get }) : '') + mi('Open on Steam', () => say('steam', id), { ic: I.globe }) + (S.by === d.by ? '' : mi(n ? `More by ${short(n, 24)}` : 'More by this artist', () => goBy(d.by), { ic: I.person })) + '<hr>' + mi('Hide this one', () => hideD(id), { ic: I.hide }) + (S.by === d.by ? '' : mi(n ? `Hide everything by ${short(n, 20)}` : 'Hide everything by this artist', () => hideBy(d.by), { ic: I.hide })) + (owned(id) && OS === 'win' ? mi('Remove…', () => removeIt(id), { ic: I.del, bad: 1 }) : ''), 'Wallpaper actions'); };
function goBy(i) { keepSpot(); S.byFrom = S.view; S.by = i; S.y.by = 0; S.view = 'discover'; if (!PEOPLE.get(i)) learnNames([i]); render(); arrive(); $('#page').focus({ preventScroll: true }); }
const refind = () => { if (S.view !== 'discover') { if (S.view === 'settings') keepY(settings); return; } if (S.by) return keepY(artist); showFound.move = true; showFound(); };
function hideBy(i) { S.hidBy.set(i, nameBy(i)); store(); closeSheet(); refind(); toast(`Hid everything by ${PEOPLE.get(i) ? short(PEOPLE.get(i), 30) : 'this artist'} from Discover.`, { label: 'Undo', fn: () => { S.hidBy.delete(i); store(); refind(); } }, 6500); }
function hideD(id) { S.hid.set(id, D.get(id)?.title ?? ''); store(); if (sheetId === id) closeSheet(); refind(); toast('Hidden from Discover.', { label: 'Undo', fn: () => { S.hid.delete(id); store(); refind(); } }); }

/* ---------- the key ---------- */
function keySetup() {
  $('#page').innerHTML = `<div class="steps"><h1>Connect the Steam Workshop</h1><p class="mut">Once, about a minute. Steam gives you a free key that lets Backdrop search for wallpapers.</p><ol>
    <li><h3>Open Steam's key page</h3><p>Sign in, type any word as the domain name (for example “backdrop”), and agree. Steam may ask you to confirm on your phone.</p><button class="btn" data-act="keypage">${ic(I.globe)}Open the key page</button></li>
    <li><h3>Copy the key and paste it here</h3><p>It's 32 letters and numbers. ${by('Windows encrypts it', 'It is kept in a file only you can read')}, and it only ever goes to Steam.</p><form id="kf" novalidate><div class="row kr"><input class="field" id="kv" type="password" aria-label="Steam key" aria-describedby="ke" autocomplete="off" spellcheck="false" placeholder="Paste your key"><button class="btn pri" id="kb">Connect</button></div><p class="errt" id="ke" role="alert"></p></form></li></ol></div>`;
  $('#kf').onsubmit = e => { e.preventDefault(); const v = $('#kv').value.trim(), b = $('#kb'); if (b.dataset.busy) return; if (!/^[0-9a-f]{32}$/i.test(v)) return keyBad(v ? `A Steam key is 32 letters and numbers. This has ${v.length}.` : 'Paste your key first.'); b.dataset.busy = 1; b.innerHTML = '<span class="ring"></span>Checking…'; $('#ke').textContent = ''; say('key', v); };
  $('#kv').oninput = () => { $('#kv').classList.remove('err'); $('#ke').textContent = ''; };
}
const keyBad = t => { const v = $('#kv'), b = $('#kb'); if (!v) return; delete b.dataset.busy; b.textContent = 'Connect'; v.classList.add('err'); $('#ke').textContent = t; v.focus(); };
function keyIn(d) {
  if (!d.ok) return keyBad(d.code === 0 ? "Steam can't be reached. Check your internet connection and try again." : d.code === 401 || d.code === 403 ? "Steam doesn't accept this key. Copy it again from Steam's key page." : d.code === 200 ? `The key couldn't be saved on this ${PC}. Try again.` : "Steam isn't answering. Try again in a minute.");
  S.key = true; lists.clear(); if (S.view === 'discover') { discover(); arrive(); $('#page').focus({ preventScroll: true }); } if (S.view === 'settings') keepY(settings);
}
const keyOff = () => dialog({ title: 'Disconnect from the Steam Workshop?', body: 'Your key is removed from this ' + PC + ', and Discover asks for it again. Your library stays.', ok: 'Disconnect', bad: 1, fn: () => { S.key = false; S.by = ''; lists.clear(); say('keyoff'); if (S.view === 'settings') keepY(settings); } });

const DISCOVER = {
  dopen: (b, id) => details(id), dmore: b => { const l = cur1(); if (!l || l.busy) return; if (b.classList.contains('btn')) b.innerHTML = '<span class="ring"></span>Trying…'; if (l.code !== 200 && !l.ids.length) return fetchMore(true); fetchMore(); },
  dclear: () => { S.dq = ''; S.qsort = null; discover(); $('#dq')?.focus(); }, newkey: () => { S.key = false; keySetup(); $('#kv').focus(); },
  dsort: b => { const q = S.dq.trim(); menu(b, () => Object.entries(q ? { match: 'Best match', ...DS } : DS).map(([k, t]) => mi(t, () => { if (q) S.qsort = k; else S.dsort = k; $('#page').scrollTop = 0; look(); }, { on: sortNow() === k })).join(''), 'Sort by'); },
  allby: () => { const v = S.byFrom ?? 'discover'; S.by = ''; S.view = v; render(); arrive(); $('#page').focus({ preventScroll: true }); }, byart: b => goBy(b.dataset.by),
  hideby: () => { if (S.hidBy.has(S.by)) { S.hidBy.delete(S.by); store(); keepY(artist); return toast(`${short(nameBy(S.by), 40)} shows in Discover again.`); } hideBy(S.by); },
  getit: () => getIt(sheetId), dget: (b, id) => getIt(id), unwait: () => { const id = sheetId; setGot(id); say('unsub', id); $('#sheet [data-act=getit]')?.focus({ preventScroll: true }); }, keypage: () => say('keypage'), keyoff: keyOff,
};
