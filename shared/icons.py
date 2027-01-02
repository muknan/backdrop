"""Makes the icon font of the macOS and Linux versions: python3 icons.py <folder>

Windows has Segoe Fluent Icons built in, but it may not be passed on. Microsoft's Fluent System Icons may (MIT, see the licence
file that lands beside the font), so the icons the pages use are taken from there and put at the same places.
Needs fonttools and brotli."""
import io, json, os, sys, urllib.request
from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.ttLib.tables._c_m_a_p import CmapSubtable

AT = 'https://raw.githubusercontent.com/microsoft/fluentui-system-icons/22975127fa97406fba794a2e383b2eabd24a82f9/'
REGULAR = {0xE946: 'info', 0xE922: 'maximize', 0xE713: 'settings', 0xE710: 'add', 0xF384: 'plug_disconnected', 0xEDA2: 'hard_drive', 0xED1A: 'eye_off', 0xEB51: 'heart', 0xE923: 'square_multiple',
  0xE921: 'subtract', 0xE90B: 'text_bullet_list', 0xE8C8: 'copy', 0xE8BB: 'dismiss', 0xE8B9: 'image', 0xE8B7: 'folder', 0xE8B3: 'select_all_on', 0xE896: 'arrow_download', 0xE7F4: 'desktop', 0xE7E8: 'power',
  0xE7BA: 'warning', 0xE7B3: 'eye', 0xE77B: 'person', 0xE774: 'globe', 0xE76C: 'chevron_right', 0xE76B: 'chevron_left', 0xE768: 'play', 0xE767: 'speaker_2', 0xE765: 'keyboard', 0xE74F: 'speaker_mute',
  0xE74D: 'delete', 0xE73E: 'checkmark', 0xE72B: 'arrow_left', 0xE721: 'search', 0xE71C: 'filter', 0xE712: 'more_horizontal', 0xE711: 'dismiss', 0xE70F: 'edit', 0xE70D: 'chevron_down'}
FILLED = {0xF8AE: 'pause', 0xF5B0: 'play', 0xEB52: 'heart', 0xE893: 'next', 0xE892: 'previous'}


def get(name):
    with urllib.request.urlopen(AT + name, timeout=60) as r:
        return r.read()


def part(kind, want):
    names, font = json.loads(get(f'fonts/FluentSystemIcons-{kind}.json')), TTFont(io.BytesIO(get(f'fonts/FluentSystemIcons-{kind}.ttf')))
    at = {to: names[f'ic_fluent_{n}_20_{kind.lower()}'] for to, n in want.items()}
    o = subset.Options(); o.glyph_names = False; o.notdef_outline = True; o.layout_features = []
    s = subset.Subsetter(o); s.populate(unicodes=at.values()); s.subset(font)
    return font, {to: font.getBestCmap()[c] for to, c in at.items()}


def contours(g):
    a = 0
    for e in g.endPtsOfContours: yield a, e + 1, [tuple(p) for p in g.coordinates[a:e + 1]]; a = e + 1


def area(pts): return sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(pts, pts[1:] + pts[:1])) / 2


def inside(p, pts): return sum((a[1] > p[1]) != (b[1] > p[1]) and p[0] < (b[0] - a[0]) * (p[1] - a[1]) / (b[1] - a[1]) + a[0] for a, b in zip(pts, pts[1:] + pts[:1])) % 2 == 1


def wrong_way(g):
    """The parts of an icon that don't run the usual way: clockwise, and a hole the other way round."""
    all_ = list(contours(g)) if g.numberOfContours > 0 else []
    for a, e, pts in all_:
        hole = sum(sum(inside(p, q) for p in pts) * 2 > len(pts) for b, _, q in all_ if b != a) % 2 == 1
        if (area(pts) > 0) != hole: yield a, e


def turn(g):
    """macOS makes small letters a little bolder by the way their parts run: a part that runs against the others gets thinner instead,
    so the third dot of "more" and the cross of the silent speaker were nearly gone there."""
    for a, e in list(wrong_way(g)):
        pts, on = [tuple(p) for p in g.coordinates[a:e]][::-1], list(g.flags[a:e])[::-1]
        for i in range(e - a): g.coordinates[a + i] = pts[i]; g.flags[a + i] = on[i]


def main(out):
    (font, new), (more, filled) = part('Regular', REGULAR), part('Filled', FILLED); order = font.getGlyphOrder()[:]
    assert font['head'].unitsPerEm == more['head'].unitsPerEm
    for to, was in filled.items():
        name = f'filled{to:x}'; font['glyf'].glyphs[name] = more['glyf'][was]; font['hmtx'].metrics[name] = more['hmtx'][was]; order.append(name); new[to] = name
    font.setGlyphOrder(order); font['glyf'].glyphOrder = order
    t = CmapSubtable.newSubtable(4); t.platformID, t.platEncID, t.language, t.cmap = 3, 1, 0, new; font['cmap'].tables = [t]
    # the font says that every icon begins at its left edge, which moves each one left by its own margin: say where it really begins
    for n in order: g = font['glyf'][n]; g.expand(font['glyf']); turn(g); g.recalcBounds(font['glyf']); font['hmtx'][n] = (font['hmtx'][n][0], getattr(g, 'xMin', 0))
    font['name'].names = [n for n in font['name'].names if n.nameID in (0, 1, 2, 5, 13, 14)]
    os.makedirs(out, exist_ok=True); file = os.path.join(out, 'icons.woff2'); font.flavor = 'woff2'; font.save(file)
    with open(os.path.join(out, 'icons-license.txt'), 'wb') as f:
        f.write(b'The icons in icons.woff2 are from Fluent System Icons, https://github.com/microsoft/fluentui-system-icons\n\n' + get('LICENSE'))
    made = TTFont(file); off = {n: (made['hmtx'][n][1], getattr(made['glyf'][n], 'xMin', 0)) for n in made.getGlyphOrder()}; off = {n: v for n, v in off.items() if v[0] != v[1]}; assert not off, off
    against = [n for n in made.getGlyphOrder() if any(wrong_way(made['glyf'][n]))]; assert not against, against
    assert set(made.getBestCmap()) == set(REGULAR) | set(FILLED), 'an icon is missing'
    print(len(new), 'icons,', os.path.getsize(file), 'bytes')


main(sys.argv[1])
