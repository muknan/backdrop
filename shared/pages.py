"""Puts the pages of the macOS and Linux versions together: python3 pages.py <out> <folder with icons.woff2>

They are the ones of the Windows version (ui/) with two files added. The rules about what a page may load name files instead of
WebView2's made-up sites."""
import os, re, shutil, sys

out, icons = sys.argv[1:3]
here = os.path.dirname(os.path.abspath(__file__))
shutil.rmtree(out, ignore_errors=True)
shutil.copytree(os.path.join(here, '..', 'ui'), out)
for d in (os.path.join(here, 'ui'), icons):
    for f in os.listdir(d):
        shutil.copy(os.path.join(d, f), out)

page = os.path.join(out, 'index.html')
with open(page, encoding='utf-8', newline='') as f:
    t = f.read()


def swap(a, b):
    global t
    assert t.count(a) == 1, a
    t = t.replace(a, b)


swap(re.search(r'content="(default-src[^"]*)"', t)[1], "default-src 'none'; script-src file:; style-src file: 'unsafe-inline'; font-src file:; "
     "img-src file: https://images.steamusercontent.com https://steamuserimages-a.akamaihd.net data:; media-src file:")
swap('<script src="first.js"></script>', '<script src="port.js"></script>\n<script src="first.js"></script>')
swap('<link rel="stylesheet" href="app.css">', '<link rel="stylesheet" href="app.css">\n<link rel="stylesheet" href="port.css">')
with open(page, 'w', encoding='utf-8', newline='') as f:
    f.write(t)
print('pages in', out)
