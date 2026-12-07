# PodBridge Companion

<img src="docs/icon.png" width="112" alt="PodBridge Companion icon">

An app for the iPod nano 7th generation ([NanoApps](https://github.com/nfzerox/NanoApps), firmware 1.1.2). It lets you remove songs, edit their details (title, artist, album, album artist, genre, year, track) and rename or delete playlists, right on the iPod. The stock Music app can't do any of this. It shows up as **PodBridge** on the home screen.

It works together with [PodBridge](https://github.com/crazychicken0/PodBridge) on your PC, and does nothing without it.

## Install

Download `PodBridge-Companion.zip` from the [latest release](https://github.com/crazychicken0/PodBridge-Companion/releases/latest) and copy its `Apps/PodBridge.nanoapp` folder into `/Apps` on your iPod (NanoApps must already be on it). Then eject, open Settings and go Home (or restart the iPod) so the firmware finds the new app. [PodBridge](https://github.com/crazychicken0/PodBridge) on your PC does the rest.

## How it works

The iPod's music library is two signed databases that PodBridge keeps on the PC side, so the app doesn't change them, or the song files, itself. It writes what you ask for into a change list on the iPod (`/Data/PodBridge/changes.tsv`), and **PodBridge applies it the next time you plug the iPod into your PC**, exactly as if you'd made the change in PodBridge. Until then nothing changes in the Music app, and every waiting change can be undone.

- **Songs**: every song in the Music app, as of the last PodBridge sync, with a filter. Tap a song to:
  - **Edit details.** PodBridge writes them into the song in your PodBridge library on the PC, then updates the iPod's copy.
  - **Remove from iPod.** PodBridge takes the song off the iPod. The copy in your PodBridge library stays, and isn't put back on this iPod.
- **Playlists**: rename or delete a playlist; its songs stay. PodBridge makes the same change in your library's playlist. Smart and Genius playlists aren't listed.
- **Waiting**: changes not applied yet (tap one to undo it), and any that failed at the last sync, with the reason.

The lists come from `songs.tsv` and `playlists.tsv`, which PodBridge writes to `/Data/PodBridge` at every sync. The app is empty until the first sync with a PodBridge that supports it.

Don't use Music Drop (napps.store) on an iPod that PodBridge manages. Its Sync rebuilds the whole library from the files on the iPod, which throws away PodBridge's links, playlists and play counts.

## The files shared with PodBridge

All are in `/Data/PodBridge` on the iPod: UTF-8, one record per line, tab-separated, starting with a `#PodBridge <kind> 1` header. The formats are documented in [`common/pbc_data.h`](common/pbc_data.h) here and in `podbridge/companion.py` in PodBridge, and the two must agree. A new format gets a new version number; the app refuses files in a version it doesn't know.

| File | Written by | Holds |
|---|---|---|
| `changes.tsv` | the app | `remove`, `edit`, `playlist-rename`, `playlist-delete` lines |
| `songs.tsv` | PodBridge | the iPod's songs: path, title, artist, album, album artist, genre, year, track, track count |
| `playlists.tsv` | PodBridge | id, name, song count |
| `status.txt` | PodBridge | last sync time, applied and failed counts, errors |

## Building

**Windows (or any OS), no make/WSL:**

```powershell
uv run --with pillow --with pyelftools python tools/build.py
```

The script uses the Arm GNU Toolchain in `third_party/toolchain` (or `arm-none-eabi-gcc` on your PATH). On the first run it fetches [NanoNET](https://github.com/NGF-ME/NanoNET) (pinned; only its build rules and app-heap helper are used, not the network), LVGL and Font Awesome into `third_party/`. It also builds NanoApps' `silverutil` once with Rust (`third_party/rust`, or `cargo` on your PATH). To share an existing `third_party` folder (NanoSpotify's, say), set `PBC_THIRD_PARTY`.

**Linux/macOS with make:** `make -C app` builds through NanoNET's makefiles (with NanoNET in `third_party/NanoNET`).

**Install on a connected iPod** (NanoApps must already be on it):

```powershell
python tools/install.py            # --drive F: if more than one iPod is connected; --remove-musicdrop to remove Music Drop
```

It also removes Music Manager, the older NanoSpotify app this one replaces.

**Checks without an ARM toolchain:**

```powershell
uv run --with pytest --with ziglang pytest -q tests
uv run --with ziglang python tools/check.py --nanonet <NanoNET> --link
```

## Layout

```
app/          the app: companion.c, Info.plist, Makefile
common/       pbc_data (PodBridge's files), plus UI, file and helper code shared with NanoSpotify
tests/        host test for pbc_data (built with zig)
tools/        build.py, check.py, install.py, make_icon.py (draws app/icon_art.png and the docs/ previews)
docs/         icon previews, napps.store listing text
```

The shared C code comes from [NanoSpotify](https://github.com/crazychicken0/NanoSpotify).
