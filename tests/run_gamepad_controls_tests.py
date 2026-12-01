#!/usr/bin/env python3
"""Compile the real controller-action translator with a C++20 compiler; no SDL or test framework.

Native selftests separately exercise contact generation and guest pad integration.
"""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def main():
    root = Path(__file__).resolve().parent.parent
    impl = root / "src/input/gamepad_controls.cpp"
    if not impl.exists():
        raise SystemExit(f"RED: {impl} is missing (the translator implementation is not in this tree yet)")
    compiler = os.environ.get("CXX") or next(
        (c for c in ("clang++", "g++", "clang-cl") if shutil.which(c)), None
    )
    if not compiler:
        raise SystemExit("No C++20 compiler found; set CXX.")
    # Honour TMPDIR for managed scratch workspaces; remove the binary even on failure.
    with tempfile.TemporaryDirectory(prefix="sspc-gamepad-", dir=os.environ.get("TMPDIR")) as tmp:
        exe = Path(tmp) / ("gamepad_controls.exe" if os.name == "nt" else "gamepad_controls")
        sources = [str(root / "tests/gamepad_controls_test.cpp"), str(impl)]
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
