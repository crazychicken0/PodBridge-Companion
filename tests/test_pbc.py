"""Host test for the files shared with PodBridge (common/pbc_data.c), built with `zig cc`.

    uv run --with pytest --with ziglang pytest -q tests
"""
import importlib.util
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).parent
COMMON = HERE.parent / "common"


def _zig() -> list[str]:
    if importlib.util.find_spec("ziglang"):
        return [sys.executable, "-m", "ziglang"]
    return ["uvx", "--from", "ziglang", "python", "-m", "ziglang"]


def test_pbc_data(tmp_path):
    exe = tmp_path / "pbc_test.exe"
    r = subprocess.run(_zig() + ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", f"-I{COMMON}",
                                 str(HERE / "pbc_test.c"), str(COMMON / "pbc_data.c"), "-o", str(exe)],
                       capture_output=True, text=True)
    assert r.returncode == 0, "compile failed:\n" + r.stderr
    r = subprocess.run([str(exe)], capture_output=True)
    assert r.stdout.decode("utf-8").strip() == "ok", r.stdout.decode("utf-8", errors="replace")
