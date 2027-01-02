#!/bin/bash
# Builds the macOS version for both kinds of processor, and its disk image: mac/build.sh <folder with the pages> [out]
# Needs Xcode's command line tools, and Python with Pillow for the icon. It is signed for nobody in particular: see the README on the first start.
set -euo pipefail
pages=$(cd "$1" && pwd); mkdir -p "${2:-out}"; out=$(cd "${2:-out}" && pwd); cd "$(dirname "$0")/.."
VERSION=$(sed -n 's/^#define VERSION "\(.*\)"/\1/p' src/version.h); app=$out/Backdrop.app; rm -rf "$app" "$out/obj"; mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources" "$out/obj"
flags=(-std=c++20 -O2 -arch arm64 -arch x86_64 -mmacosx-version-min=13.3 -Wall -Wextra -Wno-misleading-indentation -Wno-missing-field-initializers -Wno-deprecated-declarations -fvisibility=hidden)
clang++ "${flags[@]}" -c -o "$out/obj/core.o" shared/core.cpp & one=$!
clang++ "${flags[@]}" -fobjc-arc -c -o "$out/obj/main.o" mac/main.mm & two=$!
wait $one; wait $two
clang++ -arch arm64 -arch x86_64 -mmacosx-version-min=13.3 -Wl,-dead_strip -o "$app/Contents/MacOS/Backdrop" "$out/obj/core.o" "$out/obj/main.o" -framework Cocoa -framework AVFoundation -framework CoreMedia -framework CoreImage -framework QuartzCore -framework WebKit -framework Carbon -framework IOKit -framework Security -framework ImageIO -framework UniformTypeIdentifiers
strip -x "$app/Contents/MacOS/Backdrop"; sed "s/\${VERSION}/$VERSION/g" mac/Info.plist >"$app/Contents/Info.plist"; plutil -lint "$app/Contents/Info.plist"; cp -R "$pages" "$app/Contents/Resources/ui"
python3 tools/make_icon.py --mac "$out/backdrop.iconset"; iconutil -c icns -o "$app/Contents/Resources/backdrop.icns" "$out/backdrop.iconset"; codesign --force --sign - "$app"; codesign --verify --strict --verbose=2 "$app"
stage=$out/image; rm -rf "$stage"; mkdir -p "$stage"; cp -R "$app" "$stage/"; ln -s /Applications "$stage/Applications"; dmg=$out/Backdrop-$VERSION-macos.dmg; rm -f "$dmg"
for _ in 1 2 3; do hdiutil create -quiet -volname Backdrop -srcfolder "$stage" -ov -format UDZO "$dmg" && break; sleep 3; done          # now and then the system still holds on to it
lipo -info "$app/Contents/MacOS/Backdrop"; ls -la "$out"
