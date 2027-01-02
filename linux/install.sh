#!/bin/sh
# Installs Backdrop for you alone, in your home folder; no administrator needed.
#   ./install.sh            install or update
#   ./install.sh --remove   take it away again (your library and settings stay in ~/.local/share/backdrop)
set -eu
lib="$HOME/.local/lib/backdrop"; bin="$HOME/.local/bin"; share="${XDG_DATA_HOME:-$HOME/.local/share}"; here=$(cd "$(dirname "$0")" && pwd)
[ "$(id -u)" != 0 ] || { echo "Run this as yourself, not as root."; exit 1; }
[ ! -x "$lib/backdrop" ] || "$lib/backdrop" exit >/dev/null 2>&1 || true
rm -rf "$lib"; rm -f "$bin/backdrop" "$share/applications/backdrop.desktop"; for n in 16 24 32 48 64 128 256 512; do rm -f "$share/icons/hicolor/${n}x$n/apps/backdrop.png"; done
if [ "${1:-}" = --remove ]; then rm -f "${XDG_CONFIG_HOME:-$HOME/.config}/autostart/backdrop.desktop"; echo "Backdrop is gone."; exit 0; fi

mkdir -p "$lib" "$bin" "$share/applications"; cp -r "$here/backdrop" "$here/backdrop-window" "$here/ui" "$here/tray.png" "$lib/"; ln -s "$lib/backdrop" "$bin/backdrop"; sed "s|^Exec=backdrop|Exec=\"$lib/backdrop\"|" "$here/backdrop.desktop" >"$share/applications/backdrop.desktop"
for n in 16 24 32 48 64 128 256 512; do mkdir -p "$share/icons/hicolor/${n}x$n/apps"; cp "$here/icons/$n.png" "$share/icons/hicolor/${n}x$n/apps/backdrop.png"; done
missing=$(ldd "$lib/backdrop" "$lib/backdrop-window" | sed -n 's/^[[:space:]]*\(.*\) => not found/\1/p' | sort -u | tr '\n' ' ')
if [ -n "$missing" ]; then echo "Installed, but these libraries are missing: $missing"; echo "They come with your system's packages for GTK 3, gtk-layer-shell, WebKitGTK 4.1 and libsoup 3."; exit 1; fi
if ! { ldconfig -p 2>/dev/null || /sbin/ldconfig -p; } | grep -q 'libmpv\.so'; then echo "Installed, but mpv's library is missing: install libmpv2, mpv-libs or mpv, whichever your system calls it."; exit 1; fi
echo "Backdrop is installed. Find it among your apps, or run: $bin/backdrop"
