#!/usr/bin/env python3
"""Compile and run the compute push-descriptor shadow HELPER UNIT tests.

The C++ test includes the repository's real vk_push_shadow.h and must be built against the real
Khronos <vulkan/vulkan_core.h>; a hand-written ABI mirror is explicitly rejected by the test.
No Vulkan loader, device, shader or GPU is needed or used: the test exercises only the pure
comparison/record logic and simulates executor state transitions (bank isolation, layout reset).

Compiler selection: CXX, then clang++/g++/clang-cl on PATH.
Headers: VULKAN_HEADERS_INCLUDE=<dir containing vulkan/vulkan_core.h> (required when the compiler
does not find the headers on its own; the Windows build cache supplies this). On Linux with no
headers and no VULKAN_HEADERS_INCLUDE, the runner reports NOT RUN and exits 2 -- it never falls
back to a fake header or silently passes.

This runner does not clone or install anything: provide the headers via VULKAN_HEADERS_INCLUDE
(or a system install). Its job is to compile and run, not to fetch dependencies.
"""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def compiler_command():
    compiler = os.environ.get("CXX") or next(
        (c for c in ("clang++", "g++", "clang-cl") if shutil.which(c)), None
    )
    if compiler is None:
        raise SystemExit("No C++20 compiler found: set CXX or install clang++/g++/clang-cl.")
    is_msvc_style = Path(compiler).stem.lower() in ("cl", "clang-cl")
    return compiler, is_msvc_style


def header_roots():
    roots = []
    env = os.environ.get("VULKAN_HEADERS_INCLUDE", "").strip()
    if env:
        roots.extend(p for p in env.split(os.pathsep) if p)
    # Compiler's own known include paths are used implicitly when no explicit root is supplied.
    return roots


def have_real_vulkan_header(roots):
    return any((Path(r) / "vulkan" / "vulkan_core.h").is_file() for r in roots)


def build_and_run(compiler, is_msvc_style, roots, source, include_dirs, exe):
    if is_msvc_style:
        args = ["/std:c++20", "/EHsc", "/W4", "/WX"]
        args += [f"/I{d}" for d in include_dirs]
        args += [str(source), f"/Fe:{exe}"]
    else:
        args = ["-std=c++20", "-Wall", "-Wextra", "-Werror"]
        args += [item for d in include_dirs for item in ("-I", str(d))]
        args += [str(source), "-o", str(exe)]
    print("Compiler:", compiler, flush=True)
    if roots:
        print("Vulkan headers:", os.pathsep.join(roots), flush=True)
    subprocess.run([compiler, *args], cwd=exe.parent, check=True)
    subprocess.run([str(exe)], cwd=exe.parent, check=True)


def main():
    root = Path(__file__).resolve().parent.parent
    source = root / "tests" / "push_descriptor_shadow_test.cpp"
    helper = root / "src" / "runtime" / "gpu" / "vulkan" / "vk_push_shadow.h"
    for path in (source, helper):
        if not path.is_file():
            raise SystemExit(f"RED: {path} is missing")

    compiler, is_msvc_style = compiler_command()
    roots = header_roots()

    # On Windows the build cache normally provides the headers via the environment or the compiler's
    # default include paths. On Linux, without an explicit root and without a system header, stop
    # honestly instead of substituting a stub. A quick probe compile decides whether the compiler can
    # already see the real header (no need to guess system include directories).
    if not roots:
        probe = "#include <vulkan/vulkan_core.h>\n#ifndef VULKAN_CORE_H_\n#error missing\n#endif\nint main(){}\n"
        with tempfile.TemporaryDirectory(prefix="sspc-vk-probe-", dir=os.environ.get("TMPDIR")) as probe_dir:
            probe_cpp = Path(probe_dir) / "probe.cpp"
            probe_cpp.write_text(probe, encoding="utf-8")
            probe_exe = Path(probe_dir) / "probe"
            if is_msvc_style:
                probe_args = ["/std:c++20", "/EHsc", str(probe_cpp), f"/Fe:{probe_exe}"]
            else:
                probe_args = ["-std=c++20", str(probe_cpp), "-o", str(probe_exe)]
            ok = subprocess.run([compiler, *probe_args], cwd=probe_dir,
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0
        if not ok:
            print("NOT RUN: no real Vulkan headers found.", file=sys.stderr, flush=True)
            print("Set VULKAN_HEADERS_INCLUDE to a directory containing vulkan/vulkan_core.h "
                  "(e.g. the Vulkan-Headers include/ directory).", file=sys.stderr, flush=True)
            return 2

    include_dirs = list(roots) + [str(root / "src")]
    with tempfile.TemporaryDirectory(prefix="sspc-push-shadow-", dir=os.environ.get("TMPDIR")) as tmp:
        exe = Path(tmp) / ("push_descriptor_shadow_test.exe" if os.name == "nt" else "push_descriptor_shadow_test")
        build_and_run(compiler, is_msvc_style, roots, source, include_dirs, exe)
    return 0


if __name__ == "__main__":
    sys.exit(main())
