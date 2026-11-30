#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Giordano Fiacchini
"""Download pinned official OBS headers and matching Qt SDK into .deps; never install globally."""
import hashlib
import pathlib
import shutil
import subprocess
import tarfile
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
DEPS = ROOT / ".deps"
DOWNLOADS = [
    ("obs.tar.gz", "https://codeload.github.com/obsproject/obs-studio/tar.gz/refs/tags/33.0.1",
     "9174ee0e3677c92d0d060bdce4c5d44dfee9fd3afddfb6333f098fd029b8de2b"),
    ("qt.tar.xz", "https://github.com/obsproject/obs-deps/releases/download/2026-07-15/macos-deps-qt6-2026-07-15-universal.tar.xz",
     "d4b8058612a7067e44b2205fe7925ee24e9ec6b15ac8c29d3e6230c70030b102"),
    ("simde.tar.gz", "https://codeload.github.com/simd-everywhere/simde/tar.gz/refs/tags/v0.8.2",
     "ed2a3268658f2f2a9b5367628a85ccd4cf9516460ed8604eed369653d49b25fb"),
]

def main():
    DEPS.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="easy-matrix-sdk-") as directory:
        temporary = pathlib.Path(directory)
        for name, url, digest in DOWNLOADS:
            archive = temporary / name
            print(f"Downloading {url}", flush=True)
            subprocess.run(["curl", "-fL", "--retry", "2", url, "-o", str(archive)], check=True)
            if hashlib.sha256(archive.read_bytes()).hexdigest() != digest:
                raise RuntimeError(f"Checksum mismatch: {name}")
            destination = temporary / name.split(".")[0]
            destination.mkdir()
            with tarfile.open(archive) as source:
                # Python 3.9 on macOS lacks extraction filters. Reject path escapes and links.
                for member in source.getmembers():
                    resolved = (destination / member.name).resolve()
                    if destination.resolve() not in resolved.parents and resolved != destination.resolve():
                        raise RuntimeError(f"Unsafe archive path: {member.name}")
                    if member.issym() or member.islnk():
                        target = ((destination / member.name).parent / member.linkname).resolve()
                        if destination.resolve() not in target.parents:
                            raise RuntimeError(f"Unsafe archive link: {member.name}")
                source.extractall(destination)
            if name.startswith("obs"):
                tree = destination / "obs-studio-33.0.1"
                for relative in ["libobs", "frontend/api"]:
                    target = DEPS / "obs-src" / relative
                    if target.exists():
                        shutil.rmtree(target)
                    shutil.copytree(tree / relative, target)
            elif name.startswith("qt"):
                target = DEPS / "qt6"
                if target.exists():
                    shutil.rmtree(target)
                shutil.copytree(destination, target, symlinks=True)
            else:
                target = DEPS / "simde-0.8.2"
                if target.exists():
                    shutil.rmtree(target)
                shutil.copytree(destination / "simde-0.8.2", target)
    print("SDK ready. See README.md for the build command.")

if __name__ == "__main__":
    main()
