'use strict';
/* The filters: the same ones in Library and Discover. */
const F0 = () => ({ type: 'Any', min: 0, genre: '', unk: true });
const MINS = { 0: 'Any', 1080: '1080p', 1440: '1440p', 2160: '4K' };
const dims = r => /(\d+) x (\d+)/.exec(r ?? '');
const oddShape = r => /^(Ultrawide|Dual|Triple|Portrait)/.exec(r ?? '')?.[1];
const lines = r => /^Dynamic/.test(r ?? '') ? 1e5 : !r || /^Other/.test(r) ? null : dims(r) ? Math.min(dims(r)[1], dims(r)[2]) : 480;      // null = the artist gave no size
const sizeText = r => { const d = dims(r), s = oddShape(r); return lines(r) === null ? '' : lines(r) === 1e5 ? 'Any size' : (d ? `${d[1]} × ${d[2]}` : 'Standard definition') + (s ? { Ultrawide: ', ultrawide', Dual: ', two screens', Triple: ', three screens', Portrait: ', portrait' }[s] : ''); };
const mbText = b => { const m = b / 1048576; return m >= 1000 ? `${(m / 1024).toFixed(1)} GB` : m >= 10 ? `${Math.round(m)} MB` : `${Math.max(.1, m).toFixed(1)} MB`; };
const passes = (w, f) => (f.type === 'Any' || w.type === f.type) && (!f.genre || w.genre === f.genre) && (!f.min || (lines(w.res) === null ? f.unk : lines(w.res) >= f.min));
const fcount = f => (f.type !== 'Any') + !!f.min + !!f.genre;
const fwords = f => [f.type !== 'Any' && { Video: 'Videos', Scene: 'Scenes', Web: 'Web', Picture: 'Pictures' }[f.type], f.genre, f.min && `${MINS[f.min]} and up`].filter(Boolean).join(', ');
const cur = () => S.view === 'discover' ? S.df : S.lf;
const flabel = f => fcount(f) ? `Filters, ${fcount(f)} on` : 'Filters';
const filterBtn = f => `<button class="btn" data-act="filter" aria-haspopup="dialog"><span class="wide1 mid"><span>${ic(I.filter)}<span id="fl">${flabel(f)}</span></span><i aria-hidden="true">${ic(I.filter)}Filters, 3 on</i></span></button>`;
const mainScreen = () => S.screens.find(s => s.main) ?? S.screens[0] ?? { w: 1920, h: 1080 };
const sharpMin = () => { const s = mainScreen(), n = Math.min(s.w, s.h); return [1080, 1440, 2160].find(m => m >= n * .9) ?? 2160; };
const sharp = () => { const s = mainScreen(), k = sharpMin(); return `${MINS[k]}${k < 2160 ? ' and up' : ''} looks sharp on your ${s.w} × ${s.h} screen.`; };

function filterPop(b) {
  const f = cur(), far = S.view === 'discover', genres = [...(far ? GENRES : new Set(all().map(w => w.genre)))].filter(g => g && g !== 'Unspecified').sort(), types = far ? ['Video', 'Scene', 'Web'] : ['Video', 'Scene', 'Web', 'Picture'].filter(t => all().some(w => w.type === t));
  const seg = (act, items, on, label) => `<span class="seg wide" role="group" aria-label="${label}">${items.map(([k, t]) => `<button data-act="${act}" data-v="${k}" aria-pressed="${String(on) === String(k)}">${t}</button>`).join('')}</span>`;
  const sr = (k, on, t) => `<div class="fs"><span>${t}</span>${sw(k, on, t)}</div>`;
  pop(b, `<div class="box fbox"><div class="hd"><b>Filters</b><span class="mut" id="fn"></span><button class="btn quiet sm" data-act="fclear">Clear</button></div>
    ${types.length > 1 || f.type !== 'Any' ? `<div class="fg"><span>Type</span>${seg('ftype', ['Any', ...types].map(t => [t, t]), f.type, 'Type')}</div>` : ''}
    <div class="fg"><span>Resolution, at least</span>${seg('fmin', Object.entries(MINS), f.min, 'Resolution, at least')}<small>${sharp()}</small></div>
    ${sr('unk', f.unk, 'Include unknown sizes').replace('class="fs"', 'class="fs" id="funk"')}
    <label class="fg"><span>Genre</span><select class="field" id="fgen"><option value="">Any genre</option>${genres.map(g => `<option ${f.genre === g ? 'selected' : ''}>${esc(g)}</option>`).join('')}</select></label>
    <hr>${far ? sr('dfit', S.dfit, 'Only ones that fit my screen').replace('</span><button', '<small>Leaves out portrait, ultrawide and multi-screen</small></span><button') : ''}${sr('mature', S.mature, 'Show mature wallpapers')}</div>`, 'Filters', false);
  $('#fgen').onchange = e => { cur().genre = e.target.value; ffresh(); }; fsync();
}
function fsync() {                                                  // the parts of the panel and the page that say what the filters are doing
  const far = S.view === 'discover', f = cur(), n = $('#fn'), e = $('#fl'), l = far ? cur1() : null, t = $('#fs'), d = $('#dl'), many = l && !l.busy && l.code === 200; if (e) e.textContent = flabel(f);
  if (t) t.textContent = S.by ? (many ? plural(l.total, 'wallpaper') : '') : fwords(f) || 'Steam Workshop'; if (d) d.textContent = { match: 'Best match', ...DS }[sortNow()];
  if (!n) return; n.textContent = !far ? `${list().length} found` : l?.total || many ? `${l.total.toLocaleString('en')} found` : !l || l.busy ? 'Searching…' : 'No answer'; $('#pop [data-act=fclear]').disabled = !fcount(f); $('#funk').toggleAttribute('data-off', !f.min); $('#funk .sw').disabled = !f.min;
}
function ffresh() { if (S.view === 'discover') { const l = cur1(); if (l && !l.busy && l.code !== 200) lists.delete(shopKey()); $('#page').scrollTop = 0; later('disc', 250, look); } else libGrid(); fsync(); }

const BROWSE = {
  filter: filterPop, ftype: b => { cur().type = b.dataset.v; press(b); ffresh(); }, fmin: b => { cur().min = +b.dataset.v; press(b); ffresh(); },
  fclear: () => { Object.assign(cur(), F0()); const open = !$('#pop').hidden; if (open) rePop(filterPop); ffresh(); if (!open) $('[data-act=filter]')?.focus(); },
};
