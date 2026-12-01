#!/usr/bin/env python3
"""Compile and run the real gamepad math, without SDL or a test framework.

Requires a C++20 compiler (CXX, clang++, g++, or clang-cl in a VS developer shell).
Does not launch the game or claim to exercise Pad::Host / keyboard-mouse integration.
"""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def main():
    root = Path(__file__).resolve().parent.parent
    compiler = os.environ.get("CXX") or next(
        (c for c in ("clang++", "g++", "clang-cl") if shutil.which(c)), None
    )
    if not compiler:
        raise SystemExit("No C++20 compiler found; set CXX.")
    # Honour TMPDIR for managed scratch workspaces; remove the binary even on failure.
    with tempfile.TemporaryDirectory(prefix="sspc-deadzones-", dir=os.environ.get("TMPDIR")) as tmp:
        exe = Path(tmp) / ("deadzones.exe" if os.name == "nt" else "deadzones")
        sources = [str(root / "tests/physical_stick_deadzone_test.cpp"),
                   str(root / "src/input/gamepad_tuning.cpp")]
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
