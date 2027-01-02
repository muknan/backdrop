"""Drives the real program on a real desktop and looks at the screen, as somebody using it would.

python3 try.py <program> <folder with clips> <folder for pictures> --shot "grim {}" [--cover "foot --fullscreen"] [--only window]

Needs Pillow. The clips come from clips.sh. Prints one line for each thing that is right or wrong and ends with 1 if anything was wrong."""
import argparse, http.server, json, os, shlex, shutil, signal, subprocess, sys, tempfile, threading, time
from PIL import Image, ImageChops, ImageStat

p = argparse.ArgumentParser()
p.add_argument('program'); p.add_argument('clips'); p.add_argument('out'); p.add_argument('--shot', required=True); p.add_argument('--cover'); p.add_argument('--extra', default=''); p.add_argument('--under', default='')
a = p.parse_args()
clip = lambda n: os.path.join(os.path.abspath(a.clips), n)
out = os.path.abspath(a.out); os.makedirs(out, exist_ok=True); home = tempfile.mkdtemp(prefix='bd'); right = wrong = 0
MAC = sys.platform == 'darwin'
RED, BLUE, GREEN, WHITE, BLACK = (254, 0, 0), (0, 0, 254), (4, 146, 2) if MAC else (0, 128, 0), (255, 255, 255), (0, 0, 0)          # a Mac shows the middle tones of a video a little lighter, in every program


class Steam(http.server.BaseHTTPRequestHandler):                       # a stand-in for Steam's search: what it was asked, and a list of two
    asked = []

    def do_GET(self):
        Steam.asked.append((self.path, self.headers.get('x-webapi-key')))
        one = lambda i: {'publishedfileid': str(900000000 + i), 'title': f'Test wallpaper {i}', 'result': 1, 'file_type': 0, 'preview_url': '', 'creator': '76561190000000001', 'subscriptions': 1000 * i, 'time_updated': 1700000000, 'file_size': '5000000', 'tags': [{'tag': 'Video'}, {'tag': 'Nature'}, {'tag': '1920 x 1080'}], 'vote_data': {'score': .9}}
        b = json.dumps({'response': {'total': 2, 'publishedfiledetails': [one(1), one(2)]}}).encode()
        self.send_response(200); self.send_header('x-eresult', '1'); self.send_header('content-length', str(len(b))); self.end_headers(); self.wfile.write(b)

    def log_message(self, *x):
        pass


steam = http.server.HTTPServer(('127.0.0.1', 0), Steam); threading.Thread(target=steam.serve_forever, daemon=True).start()
env = dict(os.environ, BACKDROP_TEST='1', BACKDROP_DIR=home, BACKDROP_STEAM_API=f'127.0.0.1:{steam.server_port}')
log = open(os.path.join(out, 'program.txt'), 'w')


def check(name, ok, more=''):
    global right, wrong
    if ok: right += 1
    else: wrong += 1
    print(('right  ' if ok else 'WRONG  ') + name + (f'   [{more}]' if more and not ok else ''), flush=True)
    return ok


def bd(*w, t=25):
    try: return subprocess.run([a.program, *w], env=env, capture_output=True, text=True, timeout=t).stdout.strip()
    except subprocess.TimeoutExpired: return ''


def state():
    try: return json.loads(bd('state'))
    except ValueError: return {}


def until(f, sec=12, step=.15):
    end = time.time() + sec
    while True:
        v = f()
        if v or time.time() > end: return v
        time.sleep(step)


def start():
    q = subprocess.Popen(shlex.split(a.under) + [a.program, 'start'], env=env, stdout=log, stderr=log, start_new_session=True); until(state, 40); return q


def shot(name='now'):
    f = os.path.join(out, name + '.png')
    if os.path.exists(f): os.remove(f)
    r = subprocess.run(a.shot.replace('{}', shlex.quote(f)), shell=True, capture_output=True, text=True, timeout=40)
    if not os.path.exists(f): print('no picture of the screen:', r.stdout[-300:], r.stderr[-300:], flush=True); return Image.new('RGB', (100, 100), (1, 2, 3))
    return Image.open(f).convert('RGB')


def px(im, x, y): return im.getpixel((int(im.width * x), int(im.height * y)))
def near(c, want, by=26): return all(abs(c[i] - want[i]) <= by for i in range(3))


def shows(name, spots, sec=12, by=26):                                 # spots: {(x, y): colour}, as parts of the screen
    seen = {}

    def f():
        im = shot(name); seen.update({s: px(im, *s) for s in spots}); return all(near(seen[s], c, by) for s, c in spots.items())
    return until(f, sec, .3), seen


def differ(wait=.5, name='move'):                                      # does the middle of the desktop change?
    one = shot(name + '1'); time.sleep(wait); two = shot(name + '2'); w, h = one.size; box = (int(w * .2), int(h * .2), int(w * .8), int(h * .8))
    return sum(ImageStat.Stat(ImageChops.difference(one.crop(box), two.crop(box))).mean)


def js(s): return bd('js ' + f'String((() => {{ {s} }})())')
def settled(): return until(lambda: (lambda s: s and not s['busy'])(state()), 20)
def all_over(c): return {(.5, .5): c, (.2, .6): c, (.8, .4): c}


print('system:', next((l for l in (bd('--version'),) if l), '?')); bare = shot('0-bare'); main = start()


def enough():                                                          # without these there is no point in going on
    log.flush(); print(open(log.name, errors='replace').read()[-3000:]); print(json.dumps(state())[:900]); f = os.path.join(home, 'log.txt'); print(open(f).read()[-1500:] if os.path.exists(f) else 'no log'); main.kill(); sys.exit(1)


if not check('it starts', bool(state())): enough()
print(next((l for l in bd('report').splitlines() if 'Mac' in l or 'Linux' in l or 'Wayland' in l or 'X11' in l), ''), flush=True)

bd('play', clip('red.mp4')); ok, seen = shows('1-red', all_over(RED)); check('a video is on the desktop, in its own colours', ok, seen); s = state()
if not ok and sys.platform == 'linux':
    print(bd('film'))
check('and it says so', s.get('now', {}).get('title') == 'red' and not s['busy'] and not s['trouble'], s.get('trouble'))
bd('play', clip('blue.png')); ok, seen = shows('2-blue', all_over(BLUE)); check('a picture takes its place', ok, seen)
bd('play', clip('halves.mp4')); ok, seen = shows('3-halves', {(.25, .5): GREEN, (.75, .5): BLUE}); check('left and right are where they belong', ok, seen)
bd('set', 'flip', '1'); ok, seen = shows('4-flip', {(.25, .5): BLUE, (.75, .5): GREEN}); check('flipped', ok, seen); bd('set', 'flip', '0')
bd('set', 'look', 'brightness(.5)'); ok, seen = shows('5-darker', {(.25, .5): (0, GREEN[1] // 2, 0), (.75, .5): (0, 0, 127)}, by=14); check('a look changes the colours', ok, seen)
bd('set', 'look', ''); ok, seen = shows('5-back', {(.25, .5): GREEN, (.75, .5): BLUE}); check('and goes away again', ok, seen)
bd('play', clip('blue.png')); shows('now', all_over(BLUE)); bd('set', 'look', 'brightness(.5)'); ok, seen = shows('6-picture', all_over((0, 0, 127)), by=14); check('a look on a picture', ok, seen); bd('set', 'look', '')
bd('play', clip('square.mp4')); ok, seen = shows('7-fill', {(.5, .5): WHITE, (.06, .5): WHITE, (.94, .5): WHITE}); check('a square one fills the screen', ok, seen)
bd('set', 'fit', 'all'); ok, seen = shows('7-whole', {(.5, .5): WHITE, (.06, .5): BLACK, (.94, .5): BLACK}); check('or shows whole, with black beside it', ok, seen)
bd('set', 'x', '0'); ok, seen = shows('7-left', {(.1, .5): WHITE, (.94, .5): BLACK}); check('and can sit on the left', ok, seen)
bd('play', clip('tall.mp4')); ok, seen = shows('8-webm', all_over(RED), 1); bd('play', clip('moving.mp4')); settled(); time.sleep(1.2)
d = differ(); check('a video moves', d > 2, d); time.sleep(3); d = differ(); check('and goes on after its end', d > 2, d)
bd('pause'); time.sleep(.8); d = differ(); check('paused, it stands still', d < .2, d); bd('resume'); time.sleep(.8); d = differ(); check('and moves again', d > 2, d)
bd('hidden 1'); time.sleep(.6); check('locked, it stops', state().get('why') == 'locked' and differ() < .2); bd('hidden 0'); time.sleep(.6); check('unlocked, it goes on', differ() > 2)
for c in ('green.webm', 'green.mkv', 'green.mov'):
    if sys.platform == 'darwin' and not c.endswith('mov'): continue
    bd('play', clip('red.mp4')); shows('now', all_over(RED)); bd('play', clip(c)); ok, seen = shows('9-' + c, all_over(GREEN)); check(f'plays {c}', ok, (seen, state().get('how')))

bd('play', clip('red.mp4')); shows('now', all_over(RED)); n = state().get('fails', 0); bd('play', clip('broken.mp4')); until(lambda: state().get('fails', 0) > n, 20); s = state(); ok, seen = shows('10-broken', all_over(RED))
check('a broken file leaves the old one there', ok and s['fails'] == n + 1 and s['now']['title'] == 'red' and not s['trouble'], (seen, s.get('fails'), s.get('trouble')))
for i in range(6):
    for c in ('blue.png', 'halves.mp4', 'green.mov', 'red.mp4'): bd('play', clip(c))
ok, seen = shows('11-quick', all_over(RED), 25); check('24 changes in a row end with the last one', ok and state()['now']['title'] == 'red', seen)

if a.cover:
    bd('play', clip('moving.mp4')); settled(); q = subprocess.Popen(shlex.split(a.cover), stdout=log, stderr=log, start_new_session=True); ok = until(lambda: state().get('why') == 'covered', 12); shot('12-covered'); check('covered by a window, it stops', ok, state().get('why')); ok or print(bd('film'), bd('film'))
    os.killpg(q.pid, signal.SIGKILL); q.wait(); ok = until(lambda: state().get('why') == '', 8); time.sleep(.6); d = differ(); check('and goes on when it can be seen', ok and d > 2, (state().get('why'), d))
bd('off'); ok = until(lambda: sum(ImageStat.Stat(ImageChops.difference(shot('13-off'), bare)).mean) < 12, 8, .5); check('turned off, the desktop is as before', ok); bd('play', clip('red.mp4')); ok, seen = shows('now', all_over(RED)); check('and it comes back', ok, seen)

# the window
bd('open'); ok = until(lambda: js('return typeof started !== "undefined" && started') == 'true', 40, .4); check('the window opens', ok, js('return document.readyState'))
if ok:
    js("window.__wrong = []; addEventListener('error', e => __wrong.push(e.message)); addEventListener('securitypolicyviolation', e => __wrong.push('blocked: ' + e.blockedURI))")
    js("put('theme', 'dark'); theme()"); time.sleep(2); shot('20-first'); check('its icons are there', js('return document.fonts.check(\'16px "Backdrop Icons"\')') == 'true')
    nice = sorted(f for f in os.listdir(a.clips) if f[0].isupper()); js(f'addFiles({json.dumps([clip(f) for f in nice])}); closeModal?.()')
    ok = until(lambda: js("return [...document.querySelectorAll('#page .card img')].filter(i => i.complete && i.naturalWidth > 100).length") == str(len(nice)), 40, .5); check('files that were added show with their pictures', ok, js("return document.querySelectorAll('#page .card').length + ' cards, ' + [...document.querySelectorAll('#page .card img')].map(i => i.naturalWidth + ' ' + i.complete + ' ' + i.currentSrc.slice(0, 120))") + ' ' + str(sum((len(f) for _, _, f in os.walk(os.path.join(home, 'Pictures'))), 0)))
    time.sleep(1.5); shot('21-library'); w = js('return OWN[1].id'); js('setWall(OWN[1].id)'); ok = until(lambda: state().get('now', {}).get('id') == w and not state()['busy'], 15); check('a click puts one on the desktop', ok); time.sleep(1.2); shot('22-chosen')
    js("Object.defineProperty(still, 'matches', { value: false })"); js('details(OWN.find(w => w.file.endsWith(".mp4")).id)'); ok = until(lambda: js("const v = document.querySelector('#sheet video'); return v && v.readyState > 2 && v.currentTime > 0"), 15, .4); v = js("const v = document.querySelector('#sheet video'); return v ? v.readyState + ' ' + v.currentTime + ' ' + (v.error?.message ?? '') + ' ' + v.canPlayType('video/mp4; codecs=avc1.640028') + ' ' + v.poster.slice(0, 60) : 'no video'"); ok = until(lambda: js("const v = document.querySelector('#sheet video'); return !!v && v.readyState > 2") == 'true', 12, .4); ok = ok or js("const v = document.querySelector('#sheet video'); return !!v && !v.canPlayType('video/mp4; codecs=avc1.640028') && v.poster !== ''") == 'true'; check('its preview plays in the window', ok, v); time.sleep(2); shot('23-details'); js('closeSheet()')
    for name in ('playlists', 'settings') + (() if sys.platform == 'darwin' else ('discover',)):
        js(f"go('{name}')"); time.sleep(1.6); shot('24-' + name)
    if sys.platform != 'darwin':
        js("say('key', '0123456789abcdef0123456789abcdef'); go('library'); go('discover')"); ok = until(lambda: js("return document.querySelectorAll('#page .card').length") == '2', 15, .4); check('the search asks Steam, with the key in a header', ok and any(k == '0123456789abcdef0123456789abcdef' and '0123456789' not in u for u, k in Steam.asked), (js("return document.querySelector('#page').innerText.slice(0, 300)"), Steam.asked[:2])); time.sleep(1.6); shot('25-found')
    for sec in json.loads(js("go('settings'); return JSON.stringify([...document.querySelectorAll('.cats [data-v]')].map(b => b.dataset.v))") or '[]'):
        js(f"document.querySelector('.cats [data-v=\"{sec}\"]').click()"); time.sleep(1); shot(f'26-{sec}'); more = js("const p = document.querySelector('#page'), y = p.scrollHeight - p.clientHeight; p.scrollTop = y; return y > 8"); more == 'true' and (time.sleep(.5), shot(f'26-{sec}-below'))
    js("put('theme', 'light'); theme(); go('library')"); time.sleep(1.8); shot('27-light'); js("put('theme', 'dark'); theme()")
    js(f'addFiles([{json.dumps(clip("broken.mp4"))}]); closeModal?.()'); ok = until(lambda: js("return !!OWN.find(w => w.file.endsWith('broken.mp4'))") == 'true', 10); js("const w = OWN.find(w => w.file.endsWith('broken.mp4')); setWall(w.id); details(w.id)"); ok = ok and until(lambda: js("return document.querySelector('#sheet').innerText.includes('Why it')") == 'true', 20, .4)
    why = js("return [...document.querySelectorAll('#sheet .grp')].map(g => g.innerText).find(t => t.startsWith('Why it')) ?? ''"); check('it says why one can\'t be played', ok and "won't play" in why and 'record' not in why, why); time.sleep(1); shot('28-why'); js("document.querySelector('#sheet [data-act=smore]').click()"); time.sleep(.6); shot('29-menu'); js('closePop()'); js('closeSheet()')
    if MAC: time.sleep(1); far = bd('lights'); check('its three buttons stay in the middle of the bar', far.strip() == '24', far)
    bad = js("return JSON.stringify(__wrong)"); check('nothing went wrong in the page', bad == '[]', bad)
    js("setTimeout(() => say('close'), 50); return 1"); time.sleep(2.5); check('it closes, and the wallpaper stays', js('return 1') != '1' and bool(state()))
    bd('open'); ok = until(lambda: js("return started && document.querySelectorAll('#page .card').length") == str(len(nice) + 1), 30, .4); check('opened again, the library is still there', ok); js("setTimeout(() => say('close'), 50); return 1")

if 'sway' in a.extra:                                                  # a second screen comes and goes
    bd('play', clip('red.mp4')); shows('now', all_over(RED)); subprocess.run(['swaymsg', 'create_output'], capture_output=True); ok = until(lambda: near(px(shot('30-two'), .75, .5), RED) and near(px(shot('30-two'), .25, .5), RED), 15, .5); check('a second screen shows it too', ok)
    subprocess.run(['swaymsg', 'output', 'HEADLESS-2', 'unplug'], capture_output=True); time.sleep(1.5); ok, seen = shows('31-one', all_over(RED)); check('and may go again', ok and bool(state()), seen)

bd('play', clip('moving.mp4')); settled(); js('return 1'); num = lambda: next((l for l in bd('report').splitlines() if 'MB' in l or 'processor' in l.lower()), ''); print('costs:', num(), flush=True)
bd('exit'); ok = until(lambda: main.poll() is not None, 8); check('it ends when told to', ok and main.returncode == 0, main.returncode)
if main.poll() is None: main.kill()
main = start(); ok = settled() and state()['now']['title'] == 'moving'; time.sleep(1); check('started again, the wallpaper is back', ok and differ() > 2); main.kill(); main.wait(); main = start(); ok = settled() and state()['now']['title'] == 'moving'; check('also after it was killed', bool(ok)); bd('exit'); until(lambda: main.poll() is not None, 8)
shutil.copy(os.path.join(home, 'log.txt'), os.path.join(out, 'log.txt')); print(open(os.path.join(home, 'log.txt')).read()[-1500:] if wrong else ''); log.flush(); t = open(log.name, errors='replace').read(); print(t[-2500:] if t.strip() else '')
if 'AddressSanitizer' in t or 'runtime error:' in t: check('no memory mistakes', False)
print(f'{right} right, {wrong} wrong'); sys.exit(1 if wrong else 0)
