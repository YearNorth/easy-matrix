#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Giordano Fiacchini
"""Stage, verify and archive the OBS plugin; never install into the user's OBS."""
import argparse
import hashlib
import json
import pathlib
import plistlib
import re
import shutil
import stat
import subprocess
import tempfile
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
DOCS = {
    "docs/PACKAGE_README.md": "README.md",
    "docs/GUIDA_IT.md": "GUIDA_IT.md",
    "docs/GUIDE_EN.md": "GUIDE_EN.md",
    "docs/COMPATIBILITY.md": "COMPATIBILITY.md",
    "CHANGELOG.md": "CHANGELOG.md",
    "LICENSE": "LICENSE",
    "THIRD_PARTY_NOTICES.md": "THIRD_PARTY_NOTICES.md",
}
# Package name -> architecture that check-windows-dll.sh verifies.
WINDOWS = {"Windows-x64": "x64", "Windows-arm64": "arm64"}
PACKAGES = ("macOS-arm64", *WINDOWS, "source")


def run(*args):
    return subprocess.run([str(a) for a in args], check=True, text=True, capture_output=True).stdout


def archive(folder, output):
    # Stable order/timestamps, no Finder metadata or absolute paths. Signatures are embedded
    # in the Mach-O and _CodeSignature files; no quarantine/xattrs are copied from this host.
    with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as zipped:
        for path in sorted(folder.rglob("*")):
            if path.is_dir():
                continue
            if path.is_symlink():
                raise RuntimeError(f"Unexpected symlink in release: {path}")
            info = zipfile.ZipInfo(path.relative_to(folder.parent).as_posix(), (2026, 11, 18, 0, 0, 0))
            info.create_system = 3
            info.compress_type = zipfile.ZIP_DEFLATED
            mode = 0o755 if path.stat().st_mode & stat.S_IXUSR else 0o644
            info.external_attr = (stat.S_IFREG | mode) << 16
            zipped.writestr(info, path.read_bytes())
    with zipfile.ZipFile(output) as zipped:
        if zipped.testzip():
            raise RuntimeError(f"Archive integrity failed: {output}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mac-build", type=pathlib.Path, default=ROOT / "build-release-mac")
    parser.add_argument("--windows-build", type=pathlib.Path, default=ROOT / "build-release-win")
    parser.add_argument("--windows-arm64-build", type=pathlib.Path, default=ROOT / "build-release-win-arm64")
    parser.add_argument("--packages", default=",".join(PACKAGES),
                        help="Comma-separated subset of " + ", ".join(PACKAGES) + "; packages already in "
                        "the output folder and not listed stay untouched and keep their manifest entries")
    parser.add_argument("--output", type=pathlib.Path)
    parser.add_argument("--mac-sign-identity", default="-", help="Developer ID identity; default: ad hoc")
    args = parser.parse_args()
    selected = [name.strip() for name in args.packages.split(",") if name.strip()]
    if not selected or any(name not in PACKAGES for name in selected):
        parser.error(f"--packages takes a subset of {', '.join(PACKAGES)}")
    builds = {"macOS-arm64": args.mac_build, "Windows-x64": args.windows_build,
              "Windows-arm64": args.windows_arm64_build}
    builds = {platform: build for platform, build in builds.items() if platform in selected}
    version = re.search(r"project\(easy-matrix VERSION ([\d.]+)", (ROOT / "CMakeLists.txt").read_text())[1]
    output = args.output or ROOT / "release" / version
    output.mkdir(parents=True, exist_ok=True)
    for build in builds.values():
        cache = (build / "CMakeCache.txt").read_text()
        if f"CMAKE_PROJECT_VERSION:STATIC={version}\n" not in cache:
            raise RuntimeError(f"Build version differs from {version}: {build}")
        if "EASY_MATRIX_BUILD_APP:BOOL=OFF" not in cache:
            raise RuntimeError(f"Release must exclude the standalone app: {build}")
        if "CMAKE_BUILD_TYPE:STRING=Release" not in cache:
            raise RuntimeError(f"Release build required: {build}")
        print(run("cmake", "--build", build, "--parallel", "6"))
    for platform, build in builds.items():
        if platform in WINDOWS:
            print(run(ROOT / "scripts/check-windows-dll.sh", build / "easy-matrix.dll", WINDOWS[platform]))
    artifacts = []
    with tempfile.TemporaryDirectory(prefix="easy-matrix-release-") as tmp:
        staging = pathlib.Path(tmp)
        for platform, build in builds.items():
            folder = staging / f"EasyMatrix-{version}-{platform}"
            folder.mkdir()
            print(run("cmake", "--install", build, "--prefix", folder, "--strip"))
            for source, target in DOCS.items():
                shutil.copy2(ROOT / source, folder / target)
            if platform == "macOS-arm64":
                bundle = folder / "easy-matrix.plugin"
                binary = bundle / "Contents/MacOS/easy-matrix"
                with (bundle / "Contents/Info.plist").open("rb") as file:
                    if plistlib.load(file)["CFBundleShortVersionString"] != version:
                        raise RuntimeError("macOS bundle version mismatch")
                if run("lipo", "-archs", binary).strip() != "arm64":
                    raise RuntimeError("Expected a thin arm64 binary")
                deps = run("otool", "-L", binary)
                paths = run("otool", "-l", binary)
                if any(marker in deps + paths for marker in ("/Users/", "/opt/homebrew/", "/.deps/", "/Applications/OBS.app")):
                    raise RuntimeError("Development library paths found in installed binary")
                sign_args = ["codesign", "--force", "--sign", args.mac_sign_identity]
                if args.mac_sign_identity != "-":
                    sign_args.extend(["--timestamp", "--options", "runtime"])
                run(*sign_args, bundle)
                run("codesign", "--verify", "--strict", "--verbose=2", bundle)
            else:
                data = folder / "easy-matrix/data"
                data.mkdir(parents=True, exist_ok=True)
                (data / "README.txt").write_text("EasyMatrix 1.0 uses no external runtime data files.\n")
                print(run(ROOT / "scripts/check-windows-dll.sh", folder / "easy-matrix/easy-matrix.dll", WINDOWS[platform]))
            destination = output / f"{folder.name}.zip"
            archive(folder, destination)
            # Check the archive users actually receive, rather than just the staging tree.
            if platform == "macOS-arm64":
                extracted = staging / "extracted"
                with zipfile.ZipFile(destination) as zipped:
                    zipped.extractall(extracted)
                extracted_bundle = extracted / folder.name / "easy-matrix.plugin"
                # zipfile extraction does not restore Unix permissions.
                (extracted_bundle / "Contents/MacOS/easy-matrix").chmod(0o755)
                run("codesign", "--verify", "--strict", "--verbose=2", extracted_bundle)
            artifacts.append(destination)
        if "source" in selected:
            source = staging / f"EasyMatrix-{version}-source"
            source.mkdir()
            for directory in ("src", "tests", "scripts", "cmake", "docs", "data"):
                # The internal notes stay out, as in the public repository (scripts/publish-public.sh).
                shutil.copytree(ROOT / directory, source / directory,
                                ignore=shutil.ignore_patterns("__pycache__", ".DS_Store", "*.pyc",
                                                              "VALIDATION.md", "RELEASE_AUDIT_1.0.md"))
            for filename in ("CMakeLists.txt", "README.md", "LICENSE", "CHANGELOG.md", "THIRD_PARTY_NOTICES.md", ".gitignore"):
                shutil.copy2(ROOT / filename, source / filename)
            source_zip = output / f"{source.name}.zip"
            archive(source, source_zip)
            artifacts.append(source_zip)
    entries = {path.name: {"file": path.name, "bytes": path.stat().st_size,
                           "sha256": hashlib.sha256(path.read_bytes()).hexdigest()} for path in artifacts}
    manifest_path = output / "release-manifest.json"
    if len(selected) < len(PACKAGES) and manifest_path.exists():
        # Keep the packages of this version that were not rebuilt, after checking they are unchanged.
        for entry in json.loads(manifest_path.read_text())["artifacts"]:
            if entry["file"] in entries:
                continue
            kept = output / entry["file"]
            if not kept.exists() or hashlib.sha256(kept.read_bytes()).hexdigest() != entry["sha256"]:
                raise RuntimeError(f"{kept} is missing or differs from release-manifest.json")
            entries[entry["file"]] = entry
    order = {f"EasyMatrix-{version}-{name}.zip": index for index, name in enumerate(PACKAGES)}
    entries = sorted(entries.values(), key=lambda entry: order.get(entry["file"], len(order)))
    files = {entry["file"] for entry in entries}
    manifest = {
        "name": "EasyMatrix", "version": version, "obs": "33.0.1", "qt": "6.11.1",
        "revision": "2026-11-21-yearnorth",
        "macOS": {"architecture": "arm64", "deploymentTarget": "13.0",
                  "signing": "ad hoc" if args.mac_sign_identity == "-" else "Developer ID",
                  "notarization": "not performed by this script"},
        "windows": {"architecture": "x64", "authenticode": False, "layout": "OBS 33 ProgramData / portable plugins"},
        "artifacts": entries,
    }
    if f"EasyMatrix-{version}-Windows-arm64.zip" in files:
        # Native ARM64 OBS (Windows-arm64 build of OBS 33.0.1, Qt 6.11.1 arm64 from obs-deps 2026-07-15).
        manifest["windowsArm64"] = {"architecture": "arm64", "authenticode": False,
                                    "obs": "33.0.1 Windows-arm64", "qtDeps": "obs-deps 2026-07-15",
                                    "layout": "OBS 33 ProgramData / portable plugins"}
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n")
    sums = "".join(f"{entry['sha256']}  {entry['file']}\n" for entry in entries)
    sums += f"{hashlib.sha256(manifest_path.read_bytes()).hexdigest()}  {manifest_path.name}\n"
    (output / "SHA256SUMS.txt").write_text(sums)
    print(f"Verified packages ready in {output}")


if __name__ == "__main__":
    main()
