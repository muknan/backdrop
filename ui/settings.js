'use strict';
/* The app's own settings, in groups, with app rules, shortcuts and the list of hidden things. */
const SECS = [['general', 'General', 'E713'], ['playback', 'Playback', 'E768'], ['desktop', 'Desktop', 'E7F4'], ['keys', 'Shortcuts', 'E765'], ['storage', 'Storage', 'EDA2'], ['steam', 'Wallpapers', 'E8B9'], ['about', 'About', 'E946']].filter(([k]) => by(true, !['desktop', 'storage', 'steam'].includes(k), !['desktop', 'storage', 'keys'].includes(k)));          // what only one system has is left out on the others
const SECONDS = { 1: '1 second', 2: '2 seconds', 3: '3 seconds', 5: '5 seconds', 10: '10 seconds', 20: '20 seconds', 30: '30 seconds', 60: '1 minute', 300: '5 minutes' };
const CH = {
  battery: { play: 'Keep playing', saver: by('Pause in battery saver', 'Pause in Low Power Mode', 'Pause in power saver'), always: 'Always pause' }, change: { fade: 'Fade', slow: 'Slow fade', slide: 'Slide', none: 'No effect' },
  icons: { show: 'Always show', idle: 'Fade away when idle', hide: 'Hide' }, iconsafter: SECONDS, iconsback: { move: 'Mouse movement', left: 'Left click', middle: 'Middle click', any: 'Any click' }, pointer: { 0: 'Never', ...SECONDS }, limit: { 5: '5 GB', 10: '10 GB', 20: '20 GB', 50: '50 GB' },
};
const NAMES = { next: 'Next wallpaper', prev: 'Previous wallpaper', pause: 'Pause or play', open: 'Open Backdrop', mute: 'Sound on or off', icons: 'Show or hide desktop icons', onoff: 'Turn off or on' }; if (OS !== 'win') delete NAMES.icons;
const STARTS = by('Start with Windows', 'Open at login', 'Start when I sign in'), keyText = k => !k ? 'None' : OS === 'mac' ? k.replace('Ctrl', 'Control').replace('Alt', 'Option').replace('Cmd', 'Command') : k;
const copiesText = () => { const n = C.films.length; return n ? `${plural(n, 'copy', 'copies')}, ${mbText(C.bytes)}` : 'None yet'; };

const ruleText = r => `When it's ${r.when === 'open' ? 'open' : 'in front'}: ${r.then === 'stop' ? 'stop the wallpaper' : r.then === 'mute' ? 'mute it' : `play “${plOf(r.then)?.name ?? 'a deleted playlist'}”`}`;
function settings() {
  const row = (t, s, c = '') => `<div class="sr"><div>${t}${s ? `<small>${s}</small>` : ''}</div>${c}</div>`;
  const pick = (k, t) => `<button class="btn" data-act="choose" data-k="${k}" aria-haspopup="menu" aria-label="${t}: ${CH[k][S[k]]}. Change">${CH[k][S[k]]}${ic(I.down)}</button>`;
  const seg = (k, t, o) => `<span class="seg" role="group" aria-label="${t}">${Object.entries(o).map(([v, n]) => `<button data-act="seg" data-k="${k}" data-v="${v}" aria-pressed="${String(S[k]) === v}">${n}</button>`).join('')}</span>`;
  const kb = k => `<div class="sr"><div>${NAMES[k]}${C.taken.includes(k) && S.keys[k] ? '<small class="warnt">Another app already uses these keys. Choose others.</small>' : ''}</div><button class="btn keyb" data-act="key" data-k="${k}" aria-label="${NAMES[k]}: ${esc(keyText(S.keys[k]))}. Change">${esc(keyText(S.keys[k]))}</button></div>`;
  const no = k => C.refused?.includes(k) ? '<span class="warnt"> Windows didn\'t allow it on this PC.</span>' : '', box = (...r) => `<div class="sheetl">${r.join('')}</div>`, run = running(), hid = hiddenOnes().length + S.hid.size + S.hidBy.size, n = Object.keys(C.light).length;
  const P = {
    general: () => box(row(STARTS, 'Your wallpaper comes back when you sign in.', sw('start', S.start, STARTS)), row('Appearance', '', seg('theme', 'Appearance', { windows: by('Follow Windows', 'Follow the system'), light: 'Light', dark: 'Dark' })), row('Closing this window', `Your wallpaper keeps playing. ${!CAN.tray ? 'Open Backdrop again whenever you want to change it.' : by('Backdrop stays beside the clock.', 'Backdrop stays in the menu bar.', 'Backdrop stays beside the clock.')}`), CAN.tray ? '' : row('Quit Backdrop', 'Your normal desktop picture comes back.', '<button class="btn" data-act="quit">Quit</button>')),
    playback: () => box(OS !== 'win' ? '' : row('Smoothness', '60 looks smoother in fast scenes and uses more power.', seg('fps', 'Smoothness', { 30: '30 frames', 60: '60 frames' })), row('When the wallpaper changes', '', pick('change', 'When the wallpaper changes')))
      + '<h3>When it stops</h3>' + box(!CAN.front ? '' : row('While you use another app', 'Even when you can still see some of the desktop.', seg('away', 'While you use another app', { play: 'Keep playing', pause: 'Pause' })), row('On battery', '', pick('battery', 'On battery')), row("When you can't see your desktop", CAN.cover ? 'Always stops by itself: behind full windows and games, when locked, and when the screen is off. Each screen on its own.' : 'Always stops by itself: when locked and when the screen is off. This desktop doesn\'t tell Backdrop about windows in front of it.'))
      + '<h3>Sound</h3>' + box(row('Wallpaper sound', 'Only for wallpapers that have some.', sw('sound', S.sound, 'Wallpaper sound')), row('Volume', '', `<span class="vol" ${S.sound ? '' : 'data-off'}><input type="range" id="svol" min="0" max="100" value="${S.vol}" style="--v:${S.vol}%" aria-label="Volume" ${S.sound ? '' : 'disabled'}><output>${S.vol}%</output></span>`), OS !== 'win' ? '' : row('Quiet when another app plays sound', 'Music, videos and calls come first.', sw('quiet', S.quiet, 'Quiet when another app plays sound')))
      + `<h3>App rules</h3>${box(...S.rules.map((r, i) => row(esc(r.app), esc(ruleText(r)), `<span class="row"><button class="btn" data-act="rule" data-i="${i}" aria-label="Change the rule for ${esc(r.app)}">Change</button><button class="btn" data-act="unrule" data-i="${i}" aria-label="Remove the rule for ${esc(r.app)}">Remove</button></span>`)), row(S.rules.length ? 'Another app' : 'Do something different for one app', S.rules.length ? '' : 'For example, stop completely while your video editor is open.', `<button class="btn" data-act="rule">${ic(I.add)}Add a rule</button>`))}`,
    desktop: () => box(row('Desktop icons', C.elsewhere ? '<span class="warnt">Another app is hiding them right now. Until you close it, they may not do what you pick here.</span>' : '', pick('icons', 'Desktop icons')),
      ...(S.icons === 'idle' ? [row('Fade away after', 'Counted from when you last used the desktop.', pick('iconsafter', 'Fade away after')), row('Bring them back with', 'On the desktop itself. With the desktop in front, the arrow keys work too.', pick('iconsback', 'Bring them back with'))] : []))
      + '<h3>Mouse pointer</h3>' + box(row('Hide it after', "While the mouse rests, in every app. Any movement or click brings it back. Games and other full screen apps decide for themselves." + no('p'), pick('pointer', 'Hide the mouse pointer after')), row('Hide it while you type', 'Until you move the mouse again. Shortcuts such as Ctrl + C don\'t count.', sw('typing', S.typing, 'Hide the mouse pointer while you type')))
      + '<h3>From the wallpaper</h3>' + box(      row('Windows colour from the wallpaper', 'Buttons and highlights in Windows, and this window, take their colour from it. Switch it off and your own colour comes back.' + no('c'), sw('accent', S.accent, 'Windows colour from the wallpaper')),
      row('Same picture on the lock screen', "A still from the wallpaper, because Windows doesn't let moving ones run there. Switch it off and your own picture comes back." + no('l'), sw('lock', S.lock, 'Same picture on the lock screen'))),
    keys: () => '<p class="mut lead">They work in any app. Press one to change it, then Backspace to have none.</p>' + box(...Object.keys(NAMES).map(kb)),
    storage: () => box(row('Light copies and recordings', `${copiesText()}. Your original wallpapers are never changed.`, `<button class="btn" data-act="clearlight" ${n ? '' : 'hidden'}>Clear…</button>`), row('Space limit', 'When full, the ones you use least are removed first.', pick('limit', 'Space limit'))),
    steam: () => box(row('Steam Workshop', S.key ? 'Connected with your key.' : 'Not connected.', S.key ? '<button class="btn" data-act="keyoff">Disconnect…</button>' : '<button class="btn pri" data-view="discover">Connect</button>'), row('Show mature wallpapers', 'In Discover and in your library.', sw('mature', S.mature, 'Show mature wallpapers')), row('Hidden wallpapers and artists', hid ? `${hid} hidden.` : 'Nothing is hidden.', hid ? '<button class="btn" data-act="hidden">See them</button>' : '')),
    about: () => box(`<div class="sr"><div>Using right now<small>${run ? 'While your wallpaper plays' : 'While nothing is playing'}, without this window.</small></div><div class="nums"><div><b id="ncpu">–</b>Processor</div>${OS === 'win' ? '<div><b id="ndec">–</b>Video decoder</div>' : ''}<div><b id="nmb">–</b>Memory</div></div></div>`, row('Version', `Backdrop ${esc(S.version)}`), row('Problem report', `Puts the log and your ${PC}'s screen and graphics details in one file. Nothing is sent${OS === 'mac' ? '' : ', and your Steam key is left out'}.`, '<button class="btn" data-act="report">Save…</button>'), row('Reset settings', 'Your library, favourites and playlists stay.', '<button class="btn" data-act="reset">Reset…</button>')),
  };
  const f = document.activeElement?.closest?.('#page .set')?.contains(document.activeElement) ? document.activeElement.dataset : null, at = f?.act && `[data-act="${f.act}"]${['k', 'v', 'i'].map(k => f[k] === undefined ? '' : `[data-${k}="${f[k]}"]`).join('')}`;
  const html = `<div class="set" data-sec="${S.sec}"><h1>Settings</h1><nav class="cats" aria-label="Settings groups">${SECS.map(([k, t, c]) => `<button data-act="sec" data-v="${k}" ${S.sec === k ? 'aria-current="page"' : ''}>${ic(c)}${t}</button>`).join('')}</nav><div class="secs"><h2>${SECS.find(s => s[0] === S.sec)[1]}</h2>${P[S.sec]()}</div></div>`, now = $('#page > .set'); if (now?.dataset.sec === S.sec) morph(now, made(html).firstElementChild); else $('#page').innerHTML = html;
  if (at) $(`#page ${at}`)?.focus({ preventScroll: true });
  const v = $('#svol'); if (v) v.oninput = () => { putSoon('volume', v.value); v.style.setProperty('--v', S.vol + '%'); v.nextElementSibling.textContent = S.vol + '%'; }; measure(); settings.k = settingsKey();
}
/* drawn again only when something on the page is different */
const settingsKey = () => JSON.stringify([S.sec, C.set, C.refused, C.elsewhere, C.rules, S.playlists.map(p => p.name), C.taken, C.start, copiesText(), running(), hiddenOnes().length, S.key, S.hid.size, S.hidBy.size]);
const settingsSync = () => { if (S.view === 'settings' && settings.k !== settingsKey() && !rec && document.activeElement?.id !== 'svol') keepY(settings); };
const running = () => S.on && S.playing && !C.why;

/* what it costs right now, asked only while this group is on the screen */
function measure() {
  const on = S.view === 'settings' && S.sec === 'about' && !document.hidden; if (!on) { clearInterval(jobs.cost); jobs.cost = null; return; } if (jobs.cost) return numbers(measure.last);
  const go = () => { if (S.view !== 'settings' || S.sec !== 'about' || document.hidden) return measure(); say('numbers', C.pids.join(' ')); }; measure.last = null; go(); setTimeout(go, 700); jobs.cost = setInterval(go, 2000);
}
function numbers(d) { if (!d || !$('#ncpu')) return; measure.last = d; if (d.cpu < 0) return; $('#ncpu').textContent = d.cpu < .05 ? '0%' : `${d.cpu.toFixed(1)}%`; if ($('#ndec')) $('#ndec').textContent = `${Math.round(d.dec)}%`; $('#nmb').textContent = `${Math.round(d.mb)} MB`; }

/* ---------- looks of the whole app ---------- */
function theme() {
  const r = document.documentElement, dark = S.theme === 'windows' ? S.looks.dark : S.theme === 'dark', a = dark ? S.looks.onDark : S.looks.onLight; r.dataset.theme = dark ? 'dark' : 'light';
  if (a) r.style.setProperty('--accent', a); else r.style.removeProperty('--accent'); if (a) r.style.setProperty('--onaccent', dark ? `color-mix(in srgb, ${a} 18%, #000)` : '#fff'); else r.style.removeProperty('--onaccent');
  if (theme.k !== S.theme + dark) { theme.k = S.theme + dark; say('theme', S.theme); } try { localStorage.theme = S.theme; localStorage.onDark = S.looks.onDark; localStorage.onLight = S.looks.onLight; } catch { /* only for the next first picture */ }
}

/* ---------- app rules ---------- */
let appsIn = null, appIn = null;
const sendRules = r => { C.rules = r; pull(); ask('rules' + r.map(x => `\n${line(x.exe)}\t${line(x.app)}\t${x.when}\t${x.then === 'stop' || x.then === 'mute' ? x.then : `list:${x.then}`}`).join('')); };
function ruleBox(i) {
  const old = i === undefined ? null : S.rules[i], r = old ?? { exe: '', app: '', when: 'open', then: 'stop' }, apps = new Map(); [...S.rules, r].forEach(x => { if (x.exe) apps.set(x.exe.toLowerCase(), x); });
  openModal(`<form id="rl"><div class="in"><h2>${old ? 'Change this rule' : 'Add an app rule'}</h2>
    <label class="fl"><span>App</span><select class="field" id="ra"></select></label><p class="errt" id="rae"></p>
    <div class="fl"><span>When</span><span class="seg wide" role="group" aria-label="When">${[['open', "It's open"], ...(CAN.front ? [['front', "It's in front"]] : [])].map(([k, t]) => `<button type="button" data-act="press" data-v="${k}" aria-pressed="${r.when === k}">${t}</button>`).join('')}</span></div>
    <label class="fl"><span>Then</span><select class="field" id="rt"><option value="stop">Stop the wallpaper</option><option value="mute" ${r.then === 'mute' ? 'selected' : ''}>Mute the wallpaper</option>${S.playlists.map(p => `<option value="${esc(p.id)}" ${r.then === p.id ? 'selected' : ''}>Play “${esc(p.name)}”</option>`).join('')}</select></label></div>
    <div class="ft"><button type="button" class="btn" data-act="mx">Cancel</button><button class="btn pri">${old ? 'Save' : 'Add rule'}</button></div></form>`, '', old ? 'Change this rule' : 'Add an app rule');
  const a = $('#ra'), bad = t => { $('#rae').textContent = t; a.classList.toggle('err', !!t); }; let chosen = r.exe.toLowerCase();
  const fill = () => { a.innerHTML = `<option value="">Choose an app</option>${[...apps].sort((x, y) => x[1].app.localeCompare(y[1].app)).map(([k, x]) => `<option value="${esc(k)}" ${k === chosen ? 'selected' : ''}>${esc(x.app)}</option>`).join('')}${OS === 'linux' ? '' : `<option value="*">Another app on this ${PC}…</option>`}`; };
  fill(); appsIn = l => { l.forEach(x => { const k = x.exe.toLowerCase(); if (!apps.has(k)) apps.set(k, x); }); if (a.isConnected) fill(); }; say('apps');
  appIn = x => { if (!a.isConnected) return; if (x) { const k = x.exe.toLowerCase(); if (!apps.has(k)) apps.set(k, x); chosen = k; } fill(); a.focus(); };
  a.focus(); a.onchange = () => { bad(''); if (a.value === '*') { a.value = chosen; say('app'); } else chosen = a.value; };
  $('#rl').onsubmit = e => {
    e.preventDefault(); const x = apps.get(chosen), n = x && { exe: x.exe, app: x.app, when: $('#rl [aria-pressed=true]').dataset.v, then: $('#rt').value };
    if (!n) { bad('Choose an app first.'); return a.focus(); } if (S.rules.some((x, j) => j !== i && x.exe.toLowerCase() === chosen && x.when === n.when)) { bad(`${n.app} already has a rule for when it's ${n.when === 'open' ? 'open' : 'in front'}.`); return a.focus(); }
    sendRules(old ? S.rules.map((x, j) => j === i ? n : x) : [...S.rules, n]); closeModal(); keepY(settings);
  };
}

/* ---------- hidden things ---------- */
const hiddenOnes = () => [...S.hidden].map(get).filter(Boolean);
function hiddenBox() {
  const row = (k, i, t, s) => `<div class="hr"><div>${esc(t)}<small>${s}</small></div><button class="btn" data-act="unhide" data-k="${k}" data-i="${i}" aria-label="Show ${esc(t)} again">Show again</button></div>`;
  openModal(`<div class="in"><h2>Hidden</h2>${[...hiddenOnes().map(w => row('hidden', w.id, w.title, 'In your library')), ...[...S.hidBy].map(([i, n]) => row('hidBy', i, n || 'An artist', 'Everything by this artist, in Discover')), ...[...S.hid].map(([i, t]) => row('hid', i, t || 'A wallpaper', 'In Discover'))].join('') || '<p>Nothing is hidden any more.</p>'}</div><div class="ft"><button class="btn pri" data-act="mx">Done</button></div>`, '', 'Hidden');
}

const SETTINGS = {
  sec: b => { const other = S.sec !== b.dataset.v; S.sec = b.dataset.v; settings(); $('#page').scrollTop = 0; if (other) arrive($('.secs')); $(`.cats [data-v=${S.sec}]`).focus({ preventScroll: true }); },
  choose: b => { const k = b.dataset.k; menu(b, () => Object.entries(CH[k]).filter(([v]) => v !== 'idle' || C.fades).map(([v, t]) => mi(t, () => { put(k, v); keepY(settings); $(`[data-act=choose][data-k=${k}]`)?.focus({ preventScroll: true }); }, { on: String(S[k]) === v })).join(''), b.getAttribute('aria-label')); },
  seg: b => { put(b.dataset.k, b.dataset.v); press(b); if (b.dataset.k === 'theme') theme(); }, press: b => press(b),
  rule: b => ruleBox(b.dataset.i === undefined ? undefined : +b.dataset.i), unrule: b => { const was = S.rules, r = was[+b.dataset.i]; sendRules(was.filter(x => x !== r)); keepY(settings); toast(`Removed the rule for ${r.app}.`, { label: 'Undo', fn: () => { sendRules(was); if (S.view === 'settings') keepY(settings); } }); },
  hidden: hiddenBox, unhide: b => { hideToast(); S[b.dataset.k].delete(b.dataset.i); store(); redraw(); const f = modalFrom; hiddenBox(); modalFrom = f; },
  clearlight: () => dialog({ title: 'Clear all light copies and recordings?', body: `Your original wallpapers stay. Each one is made again the next time you use that wallpaper. For a scene or web wallpaper that takes up to a minute.`, ok: 'Clear', bad: 1, fn: () => { ask('clear'); back($('[data-act=choose][data-k=limit]')); } }),
  report: () => say('report'), quit: () => say('do', 'exit'),
  reset: () => dialog({ title: 'Reset all settings?', body: 'Everything in Settings goes back to how it started, including shortcuts and app rules. Your library, favourites, playlists, Steam key and the settings of each wallpaper stay.', ok: 'Reset', bad: 1, fn: () => {
    const was = { ...C.set }, rules = S.rules, start = S.start, to = (set, r, st) => { C.set = { ...set }; C.start = st; pull(); ask('sets\n' + Object.entries(set).map(([k, v]) => `${k}\t${line(v)}`).join('\n') + `\nstart\t${st ? 1 : 0}`); sendRules(r); theme(); paintNow(); if (S.view === 'settings') keepY(settings); };
    to({ ...C.def, icons: was.icons === 'hide' ? 'hide' : 'show' }, [], false); toast('Settings are back to how they started.', { label: 'Undo', fn: () => to(was, rules, start) }, 8000); } }),
};
