#!/bin/bash
# Builds the Linux version: linux/build.sh <folder with the pages> [out] [--check]
# Needs g++ 11 or later and the development files of GTK 3, gtk-layer-shell, WebKitGTK 4.1, libsoup 3, libepoxy and mpv. --check adds the sanitizers.
set -euo pipefail
pages=$(cd "$1" && pwd); mkdir -p "${2:-out}"; out=$(cd "${2:-out}" && pwd); cd "$(dirname "$0")/.."
flags=(-std=c++20 -O2 -Wall -Wextra -Wno-misleading-indentation -Wno-deprecated-declarations -Wno-missing-field-initializers -fPIE -fstack-protector-strong -fvisibility=hidden) link=(-pie -Wl,-z,relro,-z,now -Wl,--as-needed)
if [ "${3:-}" = --check ]; then flags+=(-g -fsanitize=address,undefined -fno-omit-frame-pointer); else flags+=(-D_FORTIFY_SOURCE=2); link+=(-s); fi
need() { pkg-config --cflags --libs "$@"; }
# shellcheck disable=SC2046
g++ "${flags[@]}" -o "$out/backdrop" shared/core.cpp linux/main.cpp $(pkg-config --cflags mpv) $(need gtk+-3.0 gio-unix-2.0 gtk-layer-shell-0 libsoup-3.0 epoxy wayland-client x11 xext) -ldl "${link[@]}" & one=$!
# shellcheck disable=SC2046
g++ "${flags[@]}" -o "$out/backdrop-window" linux/window.cpp $(need gtk+-3.0 gio-unix-2.0 webkit2gtk-4.1) "${link[@]}" & two=$!
wait $one; wait $two
rm -rf "$out/ui"; cp -r "$pages" "$out/ui"; python3 tools/make_icon.py --png "$out/icons"; cp "$out/icons/32.png" "$out/tray.png"; ls -la "$out"
