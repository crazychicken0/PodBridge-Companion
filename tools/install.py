"""Install PodBridge Companion onto a connected iPod nano 7G (NanoApps already on it).

    python tools/install.py [--drive F:] [--remove-musicdrop]

Copies dist/PodBridge-Companion/Apps/PodBridge.nanoapp (run tools/build.py first) into
the iPod's Apps folder, replacing an older copy, and removes the retired Music Manager app
(NanoSpotify's predecessor of this app). With --remove-musicdrop it also removes Music Drop
(Apps/Music Drop.nanoapp and Apps/Data/NanoSync): Music Drop rebuilds the iPod's library
from its files, which undoes what PodBridge manages.
"""
from __future__ import annotations

import argparse
import shutil
import string
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
APP = ROOT / "dist" / "PodBridge-Companion" / "Apps" / "PodBridge.nanoapp"
RETIRED = ["Apps/Music Manager.nanoapp", "Data/NanoSpotify/manager.tsv"]
MUSICDROP = ["Apps/Music Drop.nanoapp", "Apps/Data/NanoSync"]


def ipods() -> list[Path]:
    out = []
    for letter in string.ascii_uppercase:
        root = Path(f"{letter}:/")
        try:
            if (root / "iPod_Control").is_dir():
                out.append(root)
        except OSError:
            pass
    return out


def remove(root: Path, rel: str):
    p = root / rel
    if p.is_dir():
        shutil.rmtree(p)
    elif p.exists():
        p.unlink()
    else:
        return
    print(f"   removed {rel}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--drive", help="the iPod's drive, e.g. F: (default: the only iPod connected)")
    ap.add_argument("--remove-musicdrop", action="store_true", help="remove Music Drop and its data")
    a = ap.parse_args()
    if not APP.is_dir():
        sys.exit("build first: uv run --with pillow --with pyelftools python tools/build.py")
    roots = ipods()
    if a.drive:
        roots = [r for r in roots if str(r).rstrip(":/\\").upper() == a.drive.rstrip(":/\\").upper()]
    if len(roots) != 1:
        sys.exit("connect one iPod in disk mode (or pass --drive)" if not roots else "more than one iPod: pass --drive")
    root = roots[0]
    if not ((root / "Apps").is_dir() and (root / "Library").is_dir()):
        sys.exit(f"{root} has no NanoApps (Apps/ and Library/): install NanoApps first")
    print(f"iPod at {root}")
    for rel in RETIRED:
        remove(root, rel)
    dst = root / "Apps" / APP.name
    if dst.exists():
        shutil.rmtree(dst)
    shutil.copytree(APP, dst)
    print(f"   Apps/{APP.name}")
    if a.remove_musicdrop:
        for rel in MUSICDROP:
            remove(root, rel)
    elif (root / MUSICDROP[0]).exists():
        print("   !! Music Drop is on this iPod. Its Sync rebuilds the library and undoes PodBridge's;"
              " run again with --remove-musicdrop to remove it.")
    print("Done. Eject the iPod before unplugging it, then let PodBridge sync it once so the app has its lists.")


if __name__ == "__main__":
    main()
