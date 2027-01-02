# What changed

## 0.7.3

- Windows: a scene or web wallpaper that you pick for the first time now says why it stands still: "Moves once it's recorded", with how far it is.
  When only its options changed it says "Recording it again", and the last recording plays until then.
- It says that a recording takes "up to a minute" instead of "about a minute".
- The back arrow and "Show all" line up with the text around them.

Which file is yours, and what to do at the first start: see [Get it](https://github.com/muknan/backdrop#get-it).

## 0.7.2

Backdrop now has an installer for Windows, and first versions for macOS and Linux.

### Which file is yours

| Your system | File |
|---|---|
| Windows 11, also on ARM | `windows-setup.exe`, or `windows-x64.zip` to unpack anywhere |
| macOS 13.3 or later, Apple silicon and Intel | `macos.dmg` |
| Ubuntu 22.04 or later, Debian 12 or later, Linux Mint, Pop!_OS | `linux-amd64.deb`, on ARM `linux-arm64.deb` |
| Fedora, openSUSE Tumbleweed | `linux-x86_64.rpm`, on ARM `linux-aarch64.rpm` |
| Arch, Manjaro, EndeavourOS, CachyOS | `arch-x86_64.pkg.tar.zst` |
| Another Linux | `linux-x86_64.tar.gz`, on ARM `linux-aarch64.tar.gz`: unpack it and run `./install.sh` |

### The first start

Backdrop isn't signed with a paid certificate, so your system asks once more.

- **Windows** may say that it protected your PC: choose **More info**, then **Run anyway**.
- **macOS** refuses at first: open **System Settings > Privacy & Security**, scroll down and choose **Open Anyway**.

### On macOS and Linux

- Videos and pictures, looks and settings for each wallpaper, playlists with their own hours, app rules, and the same window
  as on Windows. It stops by itself while the desktop can't be seen.
- Linux can also search the Steam Workshop and uses the video wallpapers Steam has downloaded. Shortcuts are set in your
  desktop's own keyboard settings, with commands such as `backdrop next`.
- Scenes and web wallpapers need Wallpaper Engine, so they stay on Windows.
- Fedora and openSUSE come with few video codecs. If Backdrop says that a video can't be played, add them from RPM Fusion or Packman.
- On GNOME with Wayland the wallpaper can't tell when a window covers it, so it plays on. On desktops that draw icons on the
  desktop, such as KDE, XFCE, Cinnamon and MATE, it can lie over the icons.
- These two are previews. They are tried automatically on real desktops before every release, but few people have used them
  yet. Settings > About can save a problem report.

### On Windows

- An installer for the current user, which needs no administrator, updates over the version before and keeps your library and settings.
- A window that is still opening closes too when Backdrop ends.

`SHA256SUMS.txt` lets you check what you downloaded.
