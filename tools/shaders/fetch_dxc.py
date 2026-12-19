#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Download the pinned DirectX Shader Compiler release used to generate the committed DXIL.

DXC is a build-time tool only (it is never linked into or shipped with VICTUS). The archive is
verified against its SHA-256 before extraction. Prints the dxc path; use it as VICTUS_DXC for
tools/shaders/compile_shaders.py (ADR-0466).

    python3 tools/shaders/fetch_dxc.py [--dest DIR]
"""
import argparse
import hashlib
import pathlib
import platform
import sys
import tarfile
import urllib.request
import zipfile

VERSION = "v1.10.2611"
BASE = f"https://github.com/microsoft/DirectXShaderCompiler/releases/download/{VERSION}/"
ASSETS = {
    "Linux": ("linux_dxc_2026_11_25.x86_x64.tar.gz", "71ee050836a94a9086dd8dfae37c7aa82e7bec55743f4601c3c38d6fb648f005",
              "bin/dxc"),
    "Windows": ("dxc_2026_11_26.zip", "c3a3a2ae487b80907671eb2b141749a875fe316f50de228d1bf20eb96374f113", "bin/x64/dxc.exe"),
}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dest", default=str(pathlib.Path(__file__).resolve().parents[2] / "build" / "dxc"))
    a = ap.parse_args()
    system = platform.system()
    if system not in ASSETS or platform.machine().lower() not in ("x86_64", "amd64"):
        sys.exit(f"no pinned DXC release for {system}/{platform.machine()} (Linux and Windows x64 only)")
    name, sha, exe = ASSETS[system]
    dest = pathlib.Path(a.dest)
    tool = dest / exe
    if tool.exists():
        print(tool)
        return
    dest.mkdir(parents=True, exist_ok=True)
    archive = dest / name
    if not archive.exists() or hashlib.sha256(archive.read_bytes()).hexdigest() != sha:
        with urllib.request.urlopen(BASE + name) as r:
            archive.write_bytes(r.read())
    got = hashlib.sha256(archive.read_bytes()).hexdigest()
    if got != sha:
        archive.unlink()
        sys.exit(f"{name}: SHA-256 mismatch (expected {sha}, got {got})")
    if name.endswith(".zip"):
        with zipfile.ZipFile(archive) as z:
            z.extractall(dest)
    else:
        with tarfile.open(archive) as t:
            t.extractall(dest, filter="data")
    tool.chmod(tool.stat().st_mode | 0o111)
    print(tool)


if __name__ == "__main__":
    main()
