# EasyMatrix for OBS Studio

[Italiano](README.it.md)

A video matrix for OBS Studio: send scenes and sources to independent screens and windows (LED walls, projectors, stage monitors, TVs) without touching the main OBS Program, and switch them all at once with presets and **Preview/TAKE**.

<img src="docs/images/easymatrix-panel.png" alt="The EasyMatrix dock in OBS: inputs × outputs matrix in Preview/TAKE, with a pending change in orange and the TAKE button" width="460">

- **Matrix** of scenes/sources → outputs: the same input on several outputs; **Follow Program** follows the OBS Program with its transitions.
- **Direct** or **Preview/TAKE**, with a private transition per output and OBS's transition duration; videos enter with the transition.
- **PGM column**: the OBS Program in the matrix, in normal and Studio Mode, with the same TAKE as the outputs.
- **Presets** in a list or a grid, including the Program scene. With [QuickOverlay](https://github.com/YearNorth/quick-overlay) and [TimeManager](https://github.com/YearNorth/time-manager), a preset's TAKE also puts a title and a timer on air.
- **Canvases**: several outputs showing one picture (LED walls, side-by-side projectors), arranged in a visual editor with their **active area**; single outputs are set up in the same editor.
- **Custom scenes**: layered scenes as large as a canvas, in real proportions, with crop, snapping to centres and alignment.
- **Configurable multiview**: automatic or grid layout, whole canvases, OBS Program and Preview, scenes and sources, VU, signal, system status, clock, light tiles.
- **Remote control** through obs-websocket, which comes with OBS: Bitfocus Companion or a script can route, recall presets by a stable id, TAKE, Discard, switch Direct/Preview, freeze and read the state ([requests and event](docs/INTEGRATION.md)). Whoever has the obs-websocket password can put outputs on air.
- **Test patterns** and output identification to line up the screens.
- Venue labels and mappings kept apart from OBS scene collections; unreadable data is preserved.
- English and Italian, following the OBS language.

Video only: audio stays with OBS. No warping, edge blending or guaranteed sync between displays. Every output costs GPU work.

Requires OBS Studio 33.0.1 on macOS (Apple Silicon) or Windows (x64, or ARM64 with native ARM64 OBS).

EasyMatrix is **free and open source** (GPL-2.0-or-later), with no account or activation. If it is useful to you, you can support its development with an optional payment on [yearnorth.com](https://yearnorth.com/en/easymatrix#get-plugin) or on [Buy Me a Coffee](https://buymeacoffee.com/yearnorth): nothing changes in the plugin.

## Download

Get the latest version from [Releases](https://github.com/YearNorth/easy-matrix/releases/latest):

| System | File |
| --- | --- |
| macOS, Apple Silicon (macOS 13 or later) | `EasyMatrix-<version>-macOS-arm64.zip` |
| Windows x64 (also Windows on ARM with OBS x64) | `EasyMatrix-<version>-Windows-x64.zip` |
| Windows on ARM with native ARM64 OBS | `EasyMatrix-<version>-Windows-arm64.zip` |

`SHA256SUMS.txt` lists the checksums of the downloads; it is not a digital signature. There is no package for Intel Macs or Linux. What has been tested: [Compatibility](docs/COMPATIBILITY.md).

## Install

**macOS.** Close OBS, then copy `easy-matrix.plugin` into `~/Library/Application Support/obs-studio/plugins/`. The package has an ad hoc signature and is not notarized: if macOS blocks it, open **System Settings → Privacy & Security** and choose **Open Anyway**, or run `xattr -dr com.apple.quarantine` on `easy-matrix.plugin`.

**Windows.** Close OBS, then copy the `easy-matrix` folder into `C:\ProgramData\obs-studio\plugins\`, so that `C:\ProgramData\obs-studio\plugins\easy-matrix\easy-matrix.dll` exists. For portable OBS use the `plugins` folder in its root. The DLL has no Authenticode signature.

Restart OBS and open **Docks → EasyMatrix**. Upgrading, data recovery and removal are in the guide.

## Usage

1. In the dock, expand **Outputs** and start an output on a screen, or add a floating window with **+**.
2. Click a crosspoint in the matrix: rows are scenes and sources, columns are outputs. The main OBS Program does not change.
3. Switch to **Preview** to prepare several changes, then press **TAKE** (Cmd/Ctrl+Return) to put them on air together.
4. Save the routes as a **preset** and recall it later with one click.
5. For a LED wall or side-by-side projectors, group outputs into a **canvas** in the canvas editor.

The full guide is in [English](docs/GUIDE_EN.md) and [Italian](docs/GUIDA_IT.md).

| Dock | What it does |
| --- | --- |
| Matrix | Inputs (rows) to outputs (columns): red on air, orange prepared for the next TAKE |
| Outputs | Start and stop each output, its settings, freeze |
| Presets | Save, recall and load into Preview, as a list or a grid |
| Direct / Preview | Every click on air at once, or prepared for the TAKE |
| **TAKE** | Put the prepared changes on air with the chosen transition |
| Multiview | Open the multiview in a window or on a free screen, and choose its layout |

## Build from source

The release packages are built and checked by the maintainer, then published on [Releases](https://github.com/YearNorth/easy-matrix/releases) with their checksums. The repository has no CI builds.

Everything builds from a Mac with the Command Line Tools (no Xcode): macOS against OBS 33.0.1 installed in `/Applications/OBS.app`, Windows as a cross build with clang-cl, lld and the Microsoft SDKs downloaded by xwin (downloading them means accepting their license, shown by the script). Dependency hashes are pinned in the scripts.

```sh
python3 scripts/bootstrap-macos.py
cmake -S . -B build-release-mac -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 -DEASY_MATRIX_BUILD_APP=OFF -DEASY_MATRIX_BUILD_HARNESS=ON
cmake --build build-release-mac --parallel 6
ctest --test-dir build-release-mac --output-on-failure
```

```sh
scripts/bootstrap-windows-cross.sh        # add "arm64" for Windows ARM64
cmake -S . -B build-release-win -DCMAKE_TOOLCHAIN_FILE=cmake/windows-clang-cl.cmake -DCMAKE_BUILD_TYPE=Release -DEASY_MATRIX_BUILD_APP=OFF -DEASY_MATRIX_BUILD_HARNESS=ON
cmake --build build-release-win --parallel 6
scripts/check-windows-dll.sh build-release-win/easy-matrix.dll
```

For native ARM64 use `cmake/windows-arm64-clang-cl.cmake`, the `build-release-win-arm64` folder and `scripts/check-windows-dll.sh build-release-win-arm64/easy-matrix.dll arm64`. A native Visual Studio build on Windows uses `scripts/bootstrap-windows.ps1`, then `cmake -S . -B build -A x64 -DEASY_MATRIX_BUILD_APP=OFF` and `--config Release`.

The plugin uses Qt and libobs from the target OBS: do not ship copies of Qt, libobs, FFmpeg or the NDI runtime with it.

`python3 scripts/package-release.py` builds the packages and `SHA256SUMS.txt` in `release/<version>` (`--packages Windows-arm64` for one package only). `scripts/test-changed.sh` runs the tests the changes need, `--all` runs them all: see [Tests](docs/TESTS.md). The test harness can open projectors on the main screen: do not run it during a live show. Signing with a Developer ID and notarization: [Distribution](docs/DISTRIBUTION.md). How the code works: [Architecture](docs/ARCHITECTURE.md). The sources also contain an experimental standalone app (`-DEASY_MATRIX_BUILD_APP=ON`), not included in the downloads.

## License

GPL-2.0-or-later, see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). The plugin has no telemetry and no automatic updates, and no payment goes through it; routed OBS sources may still use the network. EasyMatrix is a YearNorth product, an independent project not affiliated with OBS Studio. OBS and related marks belong to their respective owners.
