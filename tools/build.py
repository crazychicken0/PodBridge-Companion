"""Build and package PodBridge Companion on any OS (Windows included), no make/WSL.

Does what NanoNET's nano.mk + NanoApps' `start setup` + tools/package.py do, in Python:
compile with arm-none-eabi-gcc using nano.mk's flags, link, make the relocatable .hbapp
(NanoApps' mkrelocapp.py), then package with NanoApps' packager.

    uv run --with pillow --with pyelftools python tools/build.py [--clean] [-j N]

Everything it needs lives in third_party/ (or PBC_THIRD_PARTY; each part can be overridden):
  NSP_TOOLCHAIN  folder with bin/arm-none-eabi-gcc  (default third_party/toolchain)
  NANONET        NanoNET checkout                    (default third_party/NanoNET, fetched if missing)
  NANOAPPS       NanoApps checkout                   (default NanoNET/third_party/NanoApps)
  CARGO          cargo for NanoApps' silverutil      (default third_party/rust/cargo/bin/cargo, else PATH)

Output: dist/PodBridge-Companion/Apps/PodBridge.nanoapp/ and dist/PodBridge-Companion.zip
"""
from __future__ import annotations

import argparse
import os
import plistlib
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import zipfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

NANO = Path(__file__).resolve().parent.parent
ROOT = NANO
TP = Path(os.environ.get("PBC_THIRD_PARTY") or ROOT / "third_party").resolve()
EXE = ".exe" if os.name == "nt" else ""

NANONET_URL = "https://github.com/NGF-ME/NanoNET.git"
NANONET_PIN = "c3d364a22e81e4255750e368b8a98d21eabc5270"
LVGL_URL = "https://github.com/lvgl/lvgl.git"
LVGL_PIN = "829c7a22191e5dc0aceba71c54c09f42c08e3ac5"          # NanoApps' `start` LVGL_PIN
FA_VERSION = "7.2.0"                                              # NanoApps' `start` FA_VERSION
FA_URL = f"https://github.com/FortAwesome/Font-Awesome/releases/download/{FA_VERSION}/fontawesome-free-{FA_VERSION}-desktop.zip"

COMMON = NANO / "common"
APPS = {   # folder -> sources (besides the SDK); the executable name comes from Info.plist
    "app": ["app/companion.c", "common/nsp_util.c", "common/nsp_file.c", "common/nsp_ui.c", "common/pbc_data.c"],
}
SDK_APP = """hb_lv_surface hb_surface_input hb_glyph generated/hb_glyphs hb_mipi hb_gpu hb_touch hb_touch_mb
hb_button hb_fs hb_audio hb_brightness hb_rtc hb_battery hb_prefs hb_heap hb_sysfx hb_trace hb_shared hb_time hb_fpu
hb_silver_app hb_silver_res hb_silver_uitask hb_silver_icon hb_silver_gfx hb_compositor gl hb_reloc hb_reloc_file
hb_app_bundle hb_status_bar hb_media hb_orientation hb_accel hb_image hb_record hb_font hb_text""".split()
LVGL_DIRS = "core display draw font indev layouts misc others stdlib themes tick widgets".split()


def log(msg):
    print(msg, flush=True)


def run(cmd, **kw):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, **kw)
    if r.returncode:
        sys.exit(f"failed: {' '.join(map(str, cmd))[:300]}\n{r.stdout}{r.stderr}")
    return r.stdout


def git_pinned(dest: Path, url: str, commit: str):
    if not (dest / ".git").exists():
        log(f"== fetching {url} @ {commit[:12]}")
        dest.mkdir(parents=True, exist_ok=True)
        run(["git", "init", "-q", dest])
        run(["git", "-C", dest, "remote", "add", "origin", url])
        run(["git", "-C", dest, "fetch", "-q", "--depth", "1", "origin", commit])
        run(["git", "-C", dest, "checkout", "-q", "FETCH_HEAD"])
    head = run(["git", "-C", dest, "rev-parse", "HEAD"]).strip()
    if head != commit:
        log(f"   note: {dest.name} is at {head[:12]}, not the pinned {commit[:12]}")


# ------------------------------------------------------------------ dependencies
class Env:
    def __init__(self):
        tc = Path(os.environ.get("NSP_TOOLCHAIN") or TP / "toolchain")
        self.gcc = tc / "bin" / f"arm-none-eabi-gcc{EXE}"
        self.ar = tc / "bin" / f"arm-none-eabi-ar{EXE}"
        if not self.gcc.exists():
            found = shutil.which("arm-none-eabi-gcc")
            if not found:
                sys.exit(f"arm-none-eabi-gcc not found in {tc / 'bin'} or on PATH: install the Arm GNU Toolchain")
            self.gcc, self.ar = Path(found), Path(found).with_name(f"arm-none-eabi-ar{EXE}")
        self.nanonet = Path(os.environ.get("NANONET") or TP / "NanoNET")
        git_pinned(self.nanonet, NANONET_URL, NANONET_PIN)
        nn_tp = self.nanonet / "third_party"
        if not all((nn_tp / d).exists() for d in ("NanoApps", "tlsf", "printf")):
            log("== NanoNET third-party sources")
            run([sys.executable, self.nanonet / "tools/fetch_deps.py"])
        self.tp = nn_tp
        self.nanoapps = Path(os.environ.get("NANOAPPS") or nn_tp / "NanoApps")
        self.plat, self.sdk, self.lvgl = self.nanonet / "platform", self.nanoapps / "sdk", self.nanoapps / "lvgl"
        git_pinned(self.lvgl, LVGL_URL, LVGL_PIN)
        self.fontawesome()
        cargo = os.environ.get("CARGO") or TP / "rust/cargo/bin" / f"cargo{EXE}"
        self.cargo = Path(cargo) if Path(cargo).exists() else shutil.which("cargo")
        if self.cargo and Path(self.cargo).resolve().is_relative_to((TP / "rust").resolve()):
            # rustup installed into third_party (no PATH change): point it at its homes
            os.environ.setdefault("RUSTUP_HOME", str(TP / "rust/rustup"))
            os.environ.setdefault("CARGO_HOME", str(TP / "rust/cargo"))
        self.libgcc = run([self.gcc, *ARCH, "-print-libgcc-file-name"]).strip()

    def fontawesome(self):
        fa = self.nanoapps / "tools/dependencies/fontawesome"
        if (fa / "metadata/icons.json").is_file() and (fa / "otfs").is_dir():
            return
        log(f"== downloading Font Awesome {FA_VERSION} Free (app icons)")
        with tempfile.TemporaryDirectory() as td:
            zp = Path(td) / "fa.zip"
            urllib.request.urlretrieve(FA_URL, zp)
            with zipfile.ZipFile(zp) as z:
                z.extractall(td)
            inner = Path(td) / f"fontawesome-free-{FA_VERSION}-desktop"
            for sub in ("otfs", "metadata"):
                if (fa / sub).exists():
                    shutil.rmtree(fa / sub)
                shutil.copytree(inner / sub, fa / sub)
            for f in inner.glob("LICENSE*"):
                shutil.copy(f, fa / f.name)

    def cflags(self):
        p, s, l = self.plat, self.sdk, self.lvgl
        return [
            "-fno-pic", "-ffreestanding", "-nostdlib", "-fno-common", "-fno-exceptions",
            "-fno-jump-tables", "-mword-relocations", "-fdata-sections", "-ffunction-sections",
            "-fno-strict-aliasing", "-fno-tree-loop-distribute-patterns", "-Os",
            "-Wall", "-Wextra", "-Wno-unused-parameter", "-Wno-sign-compare",
            f"-I{p / 'libc/include'}", f"-I{p / 'os'}", f"-I{s}", f"-I{s / 'freestanding'}",
            f"-I{self.tp / 'tlsf'}", f"-I{self.tp / 'printf/src'}", "-DNANO7",
            # KIND := app
            "-DLV_CONF_INCLUDE_SIMPLE", f'-DLV_CONF_PATH="{(p / "lv_conf.h").as_posix()}"',
            f"-I{l}", f"-I{l / 'include'}", f"-I{l / 'src'}", "-DHB_LV_SURFACE_APP", "-DHB_LV_RELOC",
            "-Wno-maybe-uninitialized", "-Wno-implicit-fallthrough", "-Wno-unused-variable",
            "-Wno-stringop-overread", "-Wno-unused-function",
            "-DNANO_MALLOC_POOL=262144u", "-DNANO_MALLOC_GROW=262144u", "-DNANO_MALLOC_OS_RESERVE=524288u",
            # our DEFS
            f"-I{self.nanonet / 'include'}", f"-I{self.nanonet / 'client'}", f"-I{COMMON}", f"-I{self.nanoapps}",
        ]


ARCH = ["-mcpu=cortex-a8", "-mthumb", "-mfloat-abi=soft", "-mfpu=neon"]


# ------------------------------------------------------------------ compiling
def stale(obj: Path, src: Path) -> bool:
    if not obj.exists() or obj.stat().st_mtime < src.stat().st_mtime:
        return True
    dep = obj.with_suffix(".d")
    if not dep.exists():
        return True
    t = obj.stat().st_mtime
    text = dep.read_text(errors="replace").replace("\\\n", " ")
    # "obj.o: a.c b.h ..." -- paths may contain "C:" so split after the first ": "
    body = text.split(": ", 1)[1] if ": " in text else ""
    for line in body.splitlines():
        if line.strip().endswith(":"):        # -MP phony targets
            continue
        for d in line.replace("\\ ", "\0").split():
            d = Path(d.replace("\0", " "))
            if d.exists() and d.stat().st_mtime > t:
                return True
    return False


def obj_for(src: Path, objdir: Path) -> Path:
    try:
        rel = src.resolve().relative_to(ROOT)
        name = "nsp/" + rel.as_posix()
    except ValueError:
        name = "ext/" + src.resolve().as_posix().replace(":", "")
    return objdir / Path(name).with_suffix(".o")


def compile_all(env: Env, srcs: list[Path], objdir: Path, jobs: int) -> list[Path]:
    flags = env.cflags()
    todo, objs = [], []
    for s in srcs:
        o = obj_for(s, objdir)
        objs.append(o)
        if stale(o, s):
            todo.append((s, o))

    def one(job):
        s, o = job
        o.parent.mkdir(parents=True, exist_ok=True)
        r = subprocess.run([str(env.gcc), *ARCH, *flags, "-MMD", "-MP", "-c", "-o", str(o), str(s)],
                           capture_output=True, text=True)
        return s, r

    errors = []
    with ThreadPoolExecutor(jobs) as pool:
        for s, r in pool.map(one, todo):
            ours = str(s.resolve()).startswith(str(NANO)) and not str(s.resolve()).startswith(str(TP))
            if r.returncode:
                errors.append(f"{s}:\n{r.stderr}")
            elif ours and r.stderr.strip():
                log(f"warning in {s.name}:\n{r.stderr.strip()}")
    if errors:
        sys.exit("compile errors:\n" + "\n".join(errors))
    if todo:
        log(f"   compiled {len(todo)} file(s)")
    return objs


def build_lvgl(env: Env, objdir: Path, jobs: int) -> Path:
    l = env.lvgl / "src"
    srcs = []
    for d in LVGL_DIRS:
        srcs += sorted((l / d).rglob("*.c"))
    srcs += [l / p for p in ("lv_init.c", "libs/qrcode/lv_qrcode.c", "libs/qrcode/qrcodegen.c",
                             "libs/bin_decoder/lv_bin_decoder.c", "osal/lv_os.c", "osal/lv_os_none.c")]
    log(f"== LVGL ({len(srcs)} files; cached after the first build)")
    objs = compile_all(env, srcs, objdir / "lvgl", jobs)
    lib = objdir / "liblvgl.a"
    if not lib.exists() or any(o.stat().st_mtime > lib.stat().st_mtime for o in objs):
        lib.unlink(missing_ok=True)
        # an @file keeps the command line short enough for Windows
        rsp = objdir / "lvgl.rsp"
        rsp.write_text("\n".join(f'"{o.as_posix()}"' for o in objs))
        run([env.ar, "crs", lib, f"@{rsp}"])
    return lib


def build_app(env: Env, folder: str, objdir: Path, lvgl: Path, jobs: int) -> Path:
    app = NANO / folder
    name = plistlib.loads((app / "Info.plist").read_bytes())["CFBundleExecutable"]
    log(f"== {name}")
    srcs = [NANO / f for f in APPS[folder]] + [env.nanonet / "client/nanonet_client.c"]
    srcs += [env.sdk / f"{s}.c" for s in SDK_APP]
    srcs += [env.plat / f"libc/src/{s}.c" for s in ("string", "stdlib", "malloc", "stdio")]
    srcs += [env.tp / "tlsf/tlsf.c", env.plat / "os/os.c"]
    objs = compile_all(env, srcs, objdir, jobs)
    out = app / "build"
    out.mkdir(exist_ok=True)
    elf = out / f"{name}.reloc.elf"
    rsp = out / f"{name}.link.rsp"
    rsp.write_text("\n".join(f'"{o.as_posix()}"' for o in objs))
    run([env.gcc, *ARCH, "-nostdlib", "-Wl,--gc-sections", "-Wl,--build-id=none", "-Wl,-q",
         "-Wl,-e,payload_entry", "-Wl,-Ttext,0", f"-Wl,-Map,{out / (name + '.map')}",
         "-o", elf, f"@{rsp}", lvgl, env.libgcc])
    hbapp = out / f"{name}.hbapp"
    run([sys.executable, env.nanoapps / "tools/mkrelocapp.py", elf, hbapp, "payload_entry"])
    log(f"   {hbapp}  {hbapp.stat().st_size:,} bytes")
    return hbapp


# ------------------------------------------------------------------ packaging
def build_screens(env: Env):
    """tools/hb_silverdb.bin from tools/screens (NanoApps' build_apps.build_screens, Windows-safe)."""
    na = env.nanoapps
    db = na / "tools/hb_silverdb.bin"
    screens = na / "tools/screens"
    if db.exists() and db.stat().st_mtime >= max(f.stat().st_mtime for f in screens.iterdir()):
        return
    if not env.cargo:
        sys.exit("cargo (Rust) is needed once to build NanoApps' silverutil; set CARGO=... or install Rust")
    crate = na / "tools/dependencies/silverutil"
    su = crate / "target/release" / f"silverutil{EXE}"
    if not su.exists():
        log("== building silverutil (Rust, once)")
        renv = dict(os.environ)
        if os.name == "nt" and not shutil.which("dlltool"):
            # rustc's windows-gnu target wants MinGW's dlltool: use zig's (pip "ziglang")
            shim = crate / "target" / "dlltool.cmd"
            shim.parent.mkdir(parents=True, exist_ok=True)
            shim.write_text(f'@"{sys.executable}" "{Path(__file__).with_name("dlltool_shim.py")}" %*\r\n')
            renv["RUSTFLAGS"] = (renv.get("RUSTFLAGS", "") + f" -Cdlltool={shim}").strip()
        run([env.cargo, "build", "--release", "--locked"], cwd=crate, env=renv)
    run([su, "create", screens, db])


def package(env: Env, hbapps: dict[str, Path]):
    log("== packaging")
    build_screens(env)
    sys.path.insert(0, str(env.nanoapps / "tools"))
    import build_apps                      # noqa: E402  (NanoApps' packager)
    import package_app as pa              # noqa: E402

    build_apps.build_screens = lambda: None          # done above, without a Unix-only path
    real_run = subprocess.run

    def run_fixed(cmd, *a, **kw):                     # it calls "python3", absent on Windows
        if isinstance(cmd, list) and cmd and cmd[0] == "python3":
            cmd = [sys.executable, *cmd[1:]]
        return real_run(cmd, *a, **kw)
    build_apps.subprocess.run = run_fixed

    dist = NANO / "dist"
    stage = dist / "PodBridge-Companion"
    if stage.exists():
        shutil.rmtree(stage)
    for folder, blob in hbapps.items():
        name = blob.stem
        slot = env.nanoapps / "apps" / name             # the packager only looks in its apps/
        if slot.exists():
            shutil.rmtree(slot)
        (slot / "build").mkdir(parents=True)
        shutil.copyfile(NANO / folder / "Info.plist", slot / "Info.plist")
        if (NANO / folder / "icon_art.png").exists():      # drawn on the glossy disc (tools/make_icon.py)
            shutil.copyfile(NANO / folder / "icon_art.png", slot / "icon_art.png")
        shutil.copyfile(blob, slot / "build" / blob.name)
        try:
            zpath = Path(pa.package_app(name, dist / f"{name}.zip"))
        finally:
            shutil.rmtree(slot, ignore_errors=True)
        with zipfile.ZipFile(zpath) as z:
            for info in z.infolist():
                if not info.is_dir():
                    dst = stage / "Apps" / info.filename
                    dst.parent.mkdir(parents=True, exist_ok=True)
                    dst.write_bytes(z.read(info))
        zpath.unlink()
    build_apps.subprocess.run = real_run
    archive = dist / "PodBridge-Companion.zip"
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
        for f in sorted(stage.rglob("*")):
            if f.is_file():
                z.write(f, f.relative_to(stage))
    for f in sorted(stage.rglob("*")):
        if f.is_file():
            log(f"{f.stat().st_size:>10,}  {f.relative_to(stage)}")
    log(f"zip: {archive}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--clean", action="store_true", help="delete build outputs first")
    ap.add_argument("-j", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--no-package", action="store_true")
    a = ap.parse_args()
    objdir = NANO / "build-obj"
    if a.clean:
        shutil.rmtree(objdir, ignore_errors=True)
        shutil.rmtree(NANO / "dist", ignore_errors=True)
        for f in APPS:
            shutil.rmtree(NANO / f / "build", ignore_errors=True)
    env = Env()
    lvgl = build_lvgl(env, objdir, a.j)
    hbapps = {f: build_app(env, f, objdir / "app", lvgl, a.j) for f in APPS}
    if not a.no_package:
        package(env, hbapps)


if __name__ == "__main__":
    main()
