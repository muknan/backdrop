'use strict';
/* What there is to choose from: Wallpaper Engine's videos on this PC (only ever read) and the files he adds himself. */
const F = {}, META = {};                                            // by file: what Windows says about it, and what the video itself says
let LIB = [], OWN = [], GHOST = null;
const RAW = {}, OPTIONS = {};                                       // by file: the options its artist wrote, and the same sorted out (see options.js)
const GENRES = new Set('Abstract,Animal,Anime,Cartoon,CGI,Cyberpunk,Fantasy,Game,Girls,Guys,Landscape,Medieval,Memes,MMD,Music,Nature,Pixel art,Relaxing,Retro,Sci-Fi,Sports,Technology,Television,Vehicle,Unspecified'.split(','));
const VIDEOS = by(/\.(mp4|m4v|mov|wmv|avi|mkv|webm)$/i, /\.(mp4|m4v|mov)$/i, /\.(mp4|m4v|mov|wmv|avi|mkv|webm)$/i), PICTURES = by(/\.(jpe?g|png|bmp|webp|jxr|tiff?)$/i, /\.(jpe?g|png|bmp|webp|heic|avif|tiff?)$/i, /\.(jpe?g|png|bmp|webp|avif|tiff?)$/i);
const parse = t => { try { return JSON.parse(t); } catch { return null; } };
const nameOf = f => f.slice(f.lastIndexOf(SEP) + 1).replace(/\.[^.]+$/, '');
const RES = /^(\d+ x \d+|Standard Definition|Ultrawide.*|Dual.*|Triple.*|Portrait.*|Other resolution|Dynamic resolution)$/;

function build(items, cache) {
  const c = parse(cache), more = new Map((c?.wallpapers ?? []).map(w => [String(w.workshopid), w])), out = [];
  for (const it of items) {
    const p = parse(it.p), kind = String(p?.type ?? '').toLowerCase(); if (!p || !/^\d+$/.test(it.id)) continue; const live = { scene: 'Scene', web: 'Web' }[kind]; if (live ? OS !== 'win' : kind !== 'video' || typeof p.file !== 'string') continue;
    const own = f => typeof f === 'string' && f && !/(^|[\\/])\.\.([\\/]|$)|:|^[\\/]/.test(f) ? f.replaceAll(/[\\/]/g, SEP) : '', file = live ? 'project.json' : own(p.file); if (!file) continue;                   // a wallpaper may only name a file in its own folder
    if (live) { const k = it.dir + SEP + file; RAW[k] = p.general?.properties; delete OPTIONS[k]; }
    const m = more.get(it.id), tags = String(m?.tags ?? '').split(',').map(t => t.trim()).concat(p.tags ?? []);
    out.push({ id: it.id, title: String(p.title ?? m?.title ?? (live ? 'A wallpaper' : nameOf(file))), file: it.dir + SEP + file, type: live ?? 'Video', ...(live && own(p.preview) ? { preview: it.dir + SEP + own(p.preview) } : {}), steam: it.id, genre: tags.find(t => GENRES.has(t)) ?? '', res: tags.find(t => RES.test(t)) ?? '', rating: tags.find(t => /^(Everyone|Questionable|Mature)$/.test(t)) ?? String(p.contentrating ?? ''), added: +(m?.subscriptiondate || it.at), by: c?.users?.[m?.authorsteamid] ?? '', byId: String(m?.authorsteamid ?? '') });
  }
  LIB = out;
}

/* ---------- what this window keeps ---------- */
const store = () => say('save', JSON.stringify({ v: 1, favs: [...S.favs], hidden: [...S.hidden], sort: S.sort, size: S.size, own: OWN, hid: [...S.hid], hidBy: [...S.hidBy], left: [...S.left], opt: S.opt }));
const all = () => [...OWN, ...LIB], nothing = () => !all().length;
const get = id => OWN.find(w => w.id === id) ?? LIB.find(w => w.id === id) ?? (GHOST?.id === id ? GHOST : undefined);
const known = p => { if (get(p.id)) return; GHOST = { id: p.id, title: p.title, file: p.file, type: PICTURES.test(p.file) ? 'Picture' : /[\\/]project\.json$/i.test(p.file) ? 'Scene' : 'Video', genre: '', res: '', rating: '', added: 0, by: '' }; if (!F[p.file]) say('facts', p.file); };      // on the desktop, but not in the library
const fact = w => F[w?.file], keyOf = w => fact(w)?.key;
const img = w => { const f = fact(w); return f?.has ? `${PICS_AT}${f.pic}${isLive(w) && f.at ? `?${f.at}` : ''}` : ''; };
const light = w => isLive(w) ? recOf(w) : C?.light[keyOf(w)], missingFile = w => fact(w)?.ok === false && !light(w);
const film = w => light(w) ? `https://copies.backdrop/${light(w)}` : fact(w)?.ok && !isLive(w) ? fact(w).url : '';
const shows = w => !S.hidden.has(w.id) && !S.left.has(w.id) && (S.mature || w.rating !== 'Mature');

/* ---------- scenes and web wallpapers: drawn live by Wallpaper Engine, so each is recorded once (see options.js and record.h) ---------- */
const isLive = w => w?.type === 'Scene' || w?.type === 'Web';
const optsOf = w => OPTIONS[w.file] ??= readOptions(RAW[w.file]);
const textOf = (w, own = S.opt[w.id]) => optionText(optsOf(w), own ?? {});
const recsOf = w => C?.films?.filter(n => n.startsWith(keyOf(w) + '-')) ?? [], madeWith = (w, text) => recsOf(w).find(n => n.endsWith(`-${shortHash(text)}.mp4`));
const recOf = w => madeWith(w, textOf(w)) ?? recsOf(w)[0], stale = w => !!recsOf(w).length && !madeWith(w, textOf(w));
const taped = (w, t) => `${light(w) ? 'Recording it again' : "Moves once it's recorded"}, ${t.pct}%`;          // the first time it stands still until then
const taping = w => C?.copy?.live && C.copy.id === w.id ? C.copy : null, queued = w => !!C?.again?.includes(w.id);
function sendOptions() { ask('options\n' + all().filter(isLive).map(w => [w.id, textOf(w)]).filter(x => x[1]).map(x => x.join('\t')).join('\n')); }
function recordAgain(w) { ask(`record\t${w.id}\t${line(w.file)}\t${line(w.title)}`); }
/* the ones he asked to have recorded again: told only when he can't see it happen */
function redone() { for (const id of S.redo) { const w = get(id); if (w && (!madeWith(w, textOf(w)) || taping(w))) continue; S.redo.delete(id); if (w && sheetId !== id && !(S.on && S.now === id)) toast(`“${short(w.title)}” has its new recording.`); } }
/* the recorder also makes the library picture: fetch it once it is there */
function picSoon(was) { const a = was?.copy, b = C.copy, w = get(a?.live ? a.id : b?.live ? b.id : ''); if (w && ((a?.live && a.id !== b?.id) || (b?.live && b.pct >= 9 && !(a?.id === b.id && a.pct >= 9)))) say('facts', w.file); }

/* ---------- pictures for the cards ---------- */
let stillFor = [];
function askStills() {
  const seen = new Set(), rows = []; for (const w of [...list(), ...all()]) { const f = fact(w); if (!f?.ok || f.has || f.asked || seen.has(f.key)) continue; seen.add(f.key); f.asked = true; const from = isLive(w) ? w.preview : w.file; if (from) rows.push(`${stillFor.push(w.file) - 1}\t${line(from)}\t${f.pic}`); }
  if (rows.length) say('stills', rows.join('\n'));
}
function stillIn(n, ok) {
  const file = stillFor[n], f = F[file]; if (!f || !ok) return; f.has = true; newPic(file);
}
function newPic(file) {
  for (const w of [...all(), GHOST]) if (w?.file === file) $$(`img[data-dress="${w.id}"], img[data-of="${w.id}"]`).forEach(i => { i.classList.add('new'); i.onload = () => i.classList.remove('new'); i.src = img(w); });
  if (get(S.now)?.file === file) { mica(); paintNow(); }
}

/* ---------- adding, hiding, removing ---------- */
let waiting = null;
const check = () => { const f = [...new Set([...all(), GHOST].filter(Boolean).map(w => w.file))]; if (f.length) say('facts', f.map(line).join('\n')); else factsIn(); };
function addFiles(files) {
  const good = files.filter(f => VIDEOS.test(f) || PICTURES.test(f)), bad = files.length - good.length; if (!files.length) return;
  if (!good.length) return toast(`${bad === 1 ? 'That file' : 'Those files'} can't be used. Backdrop plays videos and pictures.`, null, 6000, true);
  waiting = { good, bad }; say('facts', good.map(line).join('\n'));
}
function added() {
  const { good, bad } = waiting; waiting = null; const same = f => OS === 'linux' ? f : f.toLowerCase(), have = f => all().find(w => same(w.file) === same(f)), fresh = good.filter(f => !have(f) && F[f]?.ok), old = good.filter(have).map(have);
  const now = fresh.map((f, i) => ({ id: 'f' + F[f].key, title: nameOf(f), file: f, type: PICTURES.test(f) ? 'Picture' : 'Video', genre: '', res: '', rating: '', added: Date.now() / 1000 + (fresh.length - i) / 1000, by: '' }));
  old.forEach(w => S.hidden.delete(w.id)); OWN = [...now, ...OWN]; if (S.firstrun) S.firstrun = false; store(); askStills();
  const ids = new Set([...now, ...old].map(w => w.id)), rest = bad ? ` ${plural(bad, 'file')} can't be used.` : '', p = plOf(inPl()), fresher = () => { const c = $$('#page .card').filter(c => ids.has(c.dataset.id)); c.forEach(x => x.classList.add('fresh')); c[0]?.scrollIntoView({ block: 'nearest' }); return c[0]; };
  if (p && ids.size) { const more = [...ids].filter(i => !p.items.includes(i)); closeModal(); setItems(p, [...p.items, ...more], more.length ? `Added ${plural(more.length, 'wallpaper')} to “${short(p.name)}”.${rest}` : ''); if (!more.length) toast(`${ids.size === 1 ? 'It is' : 'They are'} already in “${short(p.name)}”.${rest}`); return void fresher(); }          // dropped on a playlist's page
  if (!now.length) toast(old.length ? (old.length === 1 ? `“${short(old[0].title)}” is already in your library.` : 'Those are already in your library.') + rest : `${good.length === 1 ? 'That file' : 'Those files'} couldn't be read.`, null, 6000, true); else if (rest) toast(`Added ${plural(now.length, 'file')}.${rest}`);
  S.q = ''; S.favOnly = false; S.lf = F0(); if (ids.size) { closeModal(); S.view = 'library'; render(); $('.shot', fresher() ?? document)?.focus({ preventScroll: true }); }
}
const redraw = () => { syncLists(); if (S.view === 'library') libGrid(true); if (S.view === 'playlists') again(true); if (S.view === 'settings') keepY(settings); };
function hide(id) { S.hidden.add(id); store(); say('do', `forget\t${id}`); if (sheetId === id) closeSheet(); redraw(); toast('Hidden from your library.', { label: 'Undo', fn: () => { S.hidden.delete(id); store(); redraw(); } }); }
function drop(id) {                                                 // one of his own files, or a copy he made: the file itself stays where it is
  const w = get(id), at = OWN.indexOf(w), heart = S.favs.has(id), was = S.wp[id]; if (S.on && (S.now === id || S.setting === id)) return toast('It is on your desktop. Set another wallpaper first.', null, 5000, true);
  OWN = OWN.filter(x => x !== w); S.favs.delete(id); store(); say('do', `forget\t${id}`); if (sheetId === id) closeSheet(); redraw();
  toast(w.base ? `Deleted the copy “${short(w.title)}”.` : `Removed “${short(w.title)}” from your library. The file is still there.`, { label: 'Undo', fn: () => { OWN = [...OWN.slice(0, at), w, ...OWN.slice(at)]; if (heart) S.favs.add(id); if (was) { S.wp[id] = was; sendWp(id); } store(); redraw(); } }, 6500);
}
function itemsIn(items, cache) {                                    // Steam brought or removed something while the window was open
  const had = new Set(LIB.map(w => w.id).filter(i => !S.left.has(i))); build(items, cache); tidyLeft(items); check(); const now = LIB.filter(w => !had.has(w.id) && !S.left.has(w.id)); if (!started) return; sendOptions(); if (now.length) arrived(now); else if (S.view === 'discover') subsNow();
}
/* Removed ones whose files Steam has deleted need no remembering, nor do those it brought back since (he subscribed again on Steam's own page) */
function tidyLeft(items) { const at = new Map(items.map(i => [i.id, i.at])), n = S.left.size; for (const [i, t] of S.left) if (i !== S.leaving && !(at.get(i) <= t)) S.left.delete(i); if (S.left.size !== n) store(); }
function factsIn() {
  if (waiting && waiting.good.every(f => F[f])) return added(); begin(); if (!started) return; const k = JSON.stringify(all().map(w => [w.id, missingFile(w)])); if (k !== factsIn.k) { factsIn.k = k; redraw(); if (sheetId && get(sheetId) && !$('#sheet').contains(document.activeElement)) details(sheetId); } else paint(); askStills(); if (GHOST && S.now === GHOST.id) { mica(); paintNow(); }
}
