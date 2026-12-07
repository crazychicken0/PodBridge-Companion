"""dlltool for Rust's x86_64-pc-windows-gnu without MinGW: forwards to `zig dlltool`
(LLVM's dlltool), dropping the GNU-only options rustc passes. Used by build.py only
to compile NanoApps' silverutil once."""
import subprocess
import sys

args, out, skip = sys.argv[1:], [], False
DROP_WITH_VALUE = {"--temp-prefix", "-f", "--as-flags"}
DROP = {"--64", "--no-leading-underscore"}
for i, a in enumerate(args):
    if skip:
        skip = False
        continue
    if a in DROP_WITH_VALUE:
        skip = True
        continue
    if a in DROP:
        continue
    out.append(a)
sys.exit(subprocess.call([sys.executable, "-m", "ziglang", "dlltool", *out]))
