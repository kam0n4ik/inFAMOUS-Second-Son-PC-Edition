#!/usr/bin/env python3
"""Compile and run the readback/download-window regression tests (readback_window.h, header-only).

No Vulkan/Windows/SDL dependency: the window math is pure.
"""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def main():
    root = Path(__file__).resolve().parent.parent
    test = root / "tests/readback_window_test.cpp"
    if not test.exists():
        raise SystemExit(f"RED: {test} is missing")
    compiler = os.environ.get("CXX") or next(
        (c for c in ("clang++", "g++", "clang-cl") if shutil.which(c)), None
    )
    if not compiler:
        raise SystemExit("No C++20 compiler found; set CXX.")
    # Honour TMPDIR for managed scratch workspaces; remove the binary even on failure.
    with tempfile.TemporaryDirectory(prefix="sspc-readback-", dir=os.environ.get("TMPDIR")) as tmp:
        exe = Path(tmp) / ("readback_window.exe" if os.name == "nt" else "readback_window")
        sources = [str(test)]
        if Path(compiler).stem.lower() in ("cl", "clang-cl"):
            args = ["/std:c++20", "/EHsc", "/W4", "/WX", f"/I{root / 'src'}", *sources, f"/Fe:{exe}"]
        else:
            args = ["-std=c++20", "-Wall", "-Wextra", "-Werror", "-I", str(root / "src"),
                    *sources, "-o", str(exe)]
        print(f"Compiler: {compiler}", flush=True)
        subprocess.run([compiler, *args], cwd=tmp, check=True)
        subprocess.run([str(exe)], cwd=tmp, check=True)


if __name__ == "__main__":
    main()
