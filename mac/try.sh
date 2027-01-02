#!/bin/bash
# Drives the built app on this Mac and looks at the screen: mac/try.sh <Backdrop.app> <clips> <pictures>. For a machine nobody is using.
set -euo pipefail
app=$(cd "$1" && pwd); here=$(cd "$(dirname "$0")/.." && pwd); mkdir -p "$3"; tmp=$(mktemp -d)
cat >"$tmp/cover.swift" <<'END'
import Cocoa
let app = NSApplication.shared; app.setActivationPolicy(.regular); var all: [NSWindow] = []
for s in NSScreen.screens { let w = NSWindow(contentRect: s.frame, styleMask: [.borderless], backing: .buffered, defer: false); w.backgroundColor = .darkGray; w.isOpaque = true; w.orderFrontRegardless(); all.append(w) }
app.activate(ignoringOtherApps: true); app.run()
END
swiftc -o "$tmp/cover" "$tmp/cover.swift"
python3 "$here/shared/try.py" "$app/Contents/MacOS/Backdrop" "$2" "$3" --shot "screencapture -x {}" --cover "$tmp/cover"
