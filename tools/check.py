"""Compile-check PodBridge Companion for the nano (Cortex-A8, Thumb) without an ARM toolchain.

Uses `zig cc` (pip/uv package "ziglang") with the include paths and defines of NanoNET's
nano.mk. Our sources are compiled with -Werror. With --link, the SDK, NanoNET's libc and
LVGL are compiled too and each app is linked, which reports any function that doesn't
exist on the device. No .hbapp comes out of this: real builds use build.sh with
arm-none-eabi-gcc.

    uv run --with ziglang python tools/check.py --nanonet PATH [--nanoapps PATH] [--tp PATH] [--link]

--nanonet   a NanoNET checkout
--nanoapps  NanoApps checkout with lvgl/ (default: <tp>/NanoApps)
--tp        folder holding tlsf/ and printf/ (default: NanoNET's third_party)
"""
import argparse
import hashlib
import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

NANO = Path(__file__).resolve().parent.parent
APPS = {
    "companion": ["app/companion.c", "common/pbc_data.c", "common/nsp_util.c", "common/nsp_file.c",
                  "common/nsp_ui.c"],
}
SDK_APP = """hb_lv_surface hb_surface_input hb_glyph generated/hb_glyphs hb_mipi hb_gpu hb_touch hb_touch_mb
hb_button hb_fs hb_audio hb_brightness hb_rtc hb_battery hb_prefs hb_heap hb_sysfx hb_trace hb_shared hb_time hb_fpu
hb_silver_app hb_silver_res hb_silver_uitask hb_silver_icon hb_silver_gfx hb_compositor gl hb_reloc hb_reloc_file
hb_app_bundle hb_status_bar hb_media hb_orientation hb_accel hb_image hb_record hb_font hb_text""".split()
LVGL_DIRS = "core display draw font indev layouts misc others stdlib themes tick widgets".split()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--nanonet", required=True, type=Path)
    ap.add_argument("--nanoapps", type=Path)
    ap.add_argument("--tp", type=Path)
    ap.add_argument("--link", action="store_true", help="also link each app against the SDK, libc and LVGL")
    a = ap.parse_args()
    nn = a.nanonet.resolve()
    tp = (a.tp or nn / "third_party").resolve()
    na = (a.nanoapps or tp / "NanoApps").resolve()
    plat, sdk, lvgl = nn / "platform", na / "sdk", na / "lvgl"
    for p in (plat, sdk, lvgl / "lvgl.h", tp / "tlsf", tp / "printf"):
        if not p.exists():
            sys.exit(f"missing: {p}")
    base = [
        "-target", "thumb-freestanding-eabi", "-mcpu=cortex_a8", "-mfloat-abi=soft",
        "-ffreestanding", "-fno-common", "-fno-pic", "-ffunction-sections", "-fdata-sections",
        "-c", "-std=gnu11", "-Os", "-Wno-unused-command-line-argument",
        "-DNANO7", "-DLV_CONF_INCLUDE_SIMPLE", f'-DLV_CONF_PATH="{(plat / "lv_conf.h").as_posix()}"',
        "-DHB_LV_SURFACE_APP", "-DHB_LV_RELOC",
        "-DNANO_MALLOC_POOL=262144u", "-DNANO_MALLOC_GROW=262144u", "-DNANO_MALLOC_OS_RESERVE=524288u",
        f"-I{plat / 'libc/include'}", f"-I{plat / 'os'}", f"-I{sdk}", f"-I{sdk / 'freestanding'}",
        f"-I{tp / 'tlsf'}", f"-I{tp / 'printf/src'}", f"-I{na}", f"-I{lvgl}", f"-I{lvgl / 'src'}",
        f"-I{nn / 'include'}", f"-I{nn / 'client'}", f"-I{NANO / 'common'}",
    ]
    strict = ["-Wall", "-Wextra", "-Wno-unused-parameter", "-Wno-sign-compare", "-Werror"]
    zig = [sys.executable, "-m", "ziglang", "cc"]
    cache = Path(tempfile.gettempdir()) / "pbc-check"
    cache.mkdir(exist_ok=True)

    def compile_one(src: Path, ours: bool):
        key = hashlib.sha1((str(src) + str(src.stat().st_mtime_ns) + " ".join(base)).encode()).hexdigest()[:16]
        obj = cache / f"{src.stem}-{key}.o"
        if obj.exists() and not ours:
            return src, obj, 0, ""
        flags = base + (strict if ours else ["-w"])
        r = subprocess.run(zig + flags + [str(src), "-o", str(obj)], capture_output=True, text=True)
        return src, obj, r.returncode, (r.stdout + r.stderr).strip()

    ours = sorted({NANO / f for files in APPS.values() for f in files})
    failed = 0
    with ThreadPoolExecutor(os.cpu_count() or 4) as pool:
        objs = {}
        for src, obj, rc, out in pool.map(lambda s: compile_one(s, True), ours):
            print(f"{'ok  ' if rc == 0 else 'FAIL'} {src.relative_to(NANO).as_posix()}")
            if out:
                print(out)
            failed += rc != 0
            objs[src] = obj
        if failed or not a.link:
            sys.exit(1 if failed else 0)

        support = [sdk / f"{s}.c" for s in SDK_APP]
        support += [plat / f"libc/src/{s}.c" for s in ("string", "stdlib", "malloc", "stdio")]
        support += [tp / "tlsf/tlsf.c", plat / "os/os.c", nn / "client/nanonet_client.c"]
        for d in LVGL_DIRS:
            support += sorted((lvgl / "src" / d).rglob("*.c"))
        support += [lvgl / "src" / p for p in ("lv_init.c", "libs/qrcode/lv_qrcode.c", "libs/qrcode/qrcodegen.c",
                                               "libs/bin_decoder/lv_bin_decoder.c", "osal/lv_os.c", "osal/lv_os_none.c")]
        support = [s for s in support if s.exists()]
        print(f"compiling {len(support)} SDK / libc / LVGL files (cached after the first run)...")
        sup_objs, bad = [], 0
        for src, obj, rc, out in pool.map(lambda s: compile_one(s, False), support):
            if rc:
                bad += 1
                print(f"  (could not compile {src.name} with clang; its symbols will look missing)\n{out[:400]}")
            else:
                sup_objs.append(obj)

    for app, files in APPS.items():
        elf = cache / f"{app}.elf"

        cmd = [*zig, "-target", "thumb-freestanding-eabi", "-mcpu=cortex_a8", "-nostdlib",
               "-Wl,--gc-sections", "-Wl,-e,payload_entry",
               "-o", str(elf), *[str(objs[NANO / f]) for f in files], *map(str, sup_objs)]
        r = subprocess.run(cmd, capture_output=True, text=True)
        out = r.stdout + r.stderr
        missing = sorted({m for m in re.findall(r"undefined symbol: (\S+)", out)
                          if not m.startswith(("__aeabi", "__gnu", "__udiv", "__div", "__mod", "__umod", "__clz",
                                               "__ashl", "__lshr", "__ashr", "__ffs", "__ctz", "__popcount",
                                               "__mul", "__neg", "__cmp", "__ucmp", "__bswap",
                                               "__bss_start__", "__bss_end__"))})   # the last two: gcc's linker script
        if missing:
            failed += 1
            print(f"LINK {app}: missing on the device: {', '.join(missing)}")
        elif r.returncode and "undefined symbol" not in out:
            failed += 1
            print(f"LINK {app}: failed\n{out[:2000]}")
        else:
            print(f"link {app}: every function resolves")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
