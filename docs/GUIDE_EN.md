# EasyMatrix 2.2 — user guide

Independent video routing for OBS Studio. EasyMatrix by YearNorth. Version 2.2.1, GPL-2.0-or-later.

EasyMatrix is **free and open source**: download it from the [GitHub releases](https://github.com/YearNorth/easy-matrix/releases/latest), use, modify and redistribute it under the GPL. It works offline, with no account and no activation; OBS sources that need the network still do. If you find it useful, you can support its development with an optional payment on the [EasyMatrix page](https://yearnorth.com/en/easymatrix) or with [Buy Me a Coffee](https://buymeacoffee.com/yearnorth).

## Requirements

Use **OBS Studio 33.0.1** and the matching architecture: **Apple Silicon / arm64** on macOS, **x64** or **ARM64** on Windows. What matters is how OBS runs, not the computer: see [Windows on ARM](#windows-on-arm). An OBS process running through Rosetta needs another binary, which is not available. Other OBS versions are not guaranteed. See `COMPATIBILITY.md` for tested systems and limitations.

Before upgrading, export your scene collection and back up `plugin_config/easy-matrix/mappings.json` from the OBS settings directory. Close OBS before replacing the plugin.

## macOS installation

Extract `EasyMatrix-2.2.1-macOS-arm64.zip`. In Finder, use **Go → Go to Folder…** to open `~/Library/Application Support/obs-studio/plugins/`. Create the directory if needed and copy `easy-matrix.plugin` into it. Back up any previous copy elsewhere. Restart OBS and open **Docks → EasyMatrix**. The **i** button shows the version.

The standard package is **ad hoc signed and is not Apple notarized**. If macOS blocks it, verify the download's origin and checksum, then use **System Settings → Privacy & Security → Open Anyway**, if available. You can explicitly authorize just this copy with OBS closed:

```sh
xattr -dr com.apple.quarantine "$HOME/Library/Application Support/obs-studio/plugins/easy-matrix.plugin"
```

This removes quarantine from this plugin and allows this unnotarized code to execute. No `sudo` is needed. Keep system-wide Gatekeeper protection enabled. Extracting a new download can apply quarantine again.

## Windows installation

Extract `EasyMatrix-2.2.1-Windows-x64.zip`, or `EasyMatrix-2.2.1-Windows-arm64.zip` for native ARM64 OBS. Copy its `easy-matrix` directory into `%ProgramData%\obs-studio\plugins\`, creating missing directories. The DLL must end up at `%ProgramData%\obs-studio\plugins\easy-matrix\easy-matrix.dll`, next to the `data` directory. Administrative permissions may be required.

When upgrading older packages, move **only** the old `easy-matrix.dll` out of `C:\Program Files\obs-studio\obs-plugins\64bit\`, or out of the old `plugins\easy-matrix\bin\64bit\` directory, and keep it as a backup. Restart OBS and open **Docks → EasyMatrix**.

For **portable OBS**, use `<OBS directory>\plugins\easy-matrix\easy-matrix.dll` instead. Portable OBS ignores ProgramData plugins. This package follows the [OBS 33 plugin layout](https://obsproject.com/kb/legacy-plugin-developer-info). The DLL has no Authenticode signature. Do not install extra Qt or libobs DLLs; the plugin uses those shipped with OBS.

### Windows on ARM

On a Windows ARM PC, pick the package that matches how OBS runs:

- **Native ARM64 OBS** (OBS's `OBS-Studio-33.0.1-Windows-arm64.zip` package): use `EasyMatrix-2.2.1-Windows-arm64.zip`.
- **x64 OBS under emulation** (for example installed with the `.exe` installer, which is x64 only): use `EasyMatrix-2.2.1-Windows-x64.zip`.

To check, with OBS running: **Task Manager → Details**, right-click the column header → **Select columns → Architecture**; the `obs64.exe` row reads **ARM64** or **x64**. The wrong DLL is not loaded and the EasyMatrix dock does not appear. Both packages install to the same paths. The ARM64 DLL has been tested in native ARM64 OBS 33.0.1 on Windows 11 ARM in a virtual machine: see `COMPATIBILITY.md`.

## Routing

The interface currently uses Italian labels. Rows are scene/source inputs; columns are outputs. Clicking a crosspoint selects an input for one output without changing the main OBS Program. **Follow Program** follows the actual Program output, including transitions.

![The EasyMatrix dock: inputs × outputs matrix in Preview/TAKE, with a pending change in orange](images/easymatrix-panel.png)

Expand **Outputs** and press its output's play button. **+** adds a floating video window; the gear opens its label and mapping settings. **Esc** in a projector stops that output. Loading a collection or restarting OBS never starts projectors automatically.

**Control-room screens.** The **Options** menu opens with **In the matrix**: a ticked row is in the matrix, an unticked one is left out. It applies to **OBS Program** (see below) and to the screens, all ticked at first. Untick the control room's screens: OBS's (marked "OBS is here") and the multiview's. They leave the matrix, the outputs list, the automatic multiview and the lists of the canvas and layout editors, and never show an output: if one is running, EasyMatrix asks before stopping it. They stay available for a full-screen multiview. Routes and presets saved for that screen do not change: tick it again and everything is back. The choice is not automatic, since OBS's window can move to another screen; it is this computer's choice, kept with the mappings. Hand-made multiview layouts stay as they are.

![The Options menu, opening with In the matrix](images/easymatrix-options.png)

Red means on air (with the warning sign when in error); orange indicates a pending TAKE or a warning; grey means stopped. A minimized window reads **Hidden**. The output row shows the current source and an arrow to the prepared source.

**Freeze.** The snowflake button in an output's row holds it on its last picture: for an emergency, or to fix something without the audience seeing it. The picture is taken once and then drawn still, at no cost per frame. Behind it everything goes on: a click, a preset or a TAKE changes the route, which goes on air (active, videos playing) unseen. Releasing the freeze goes from the still picture to what is on air with the chosen transition (with a Cut, at once). On a canvas the freeze holds all its outputs, with one picture: the wall stays whole. The row says **Freeze** in orange, and the multiview adds “FREEZE” to the name. The freeze ends when the output stops (on a canvas, when all of them stop) or when the canvases change, and it is never saved.

## Preview, TAKE and presets

In **Direct** every click goes on air at once, with the chosen transition (with a Cut, instantly). **Preview** prepares changes; **TAKE**, in the row at the bottom of the panel, applies them with the chosen transition. In the transition menu **Follow Program** uses the transition chosen in OBS, even when it changes; or pick an OBS transition for EasyMatrix only, independent of Program's. The **duration** is one: OBS's transition duration, changed in OBS. So a TAKE and a Program transition started together end together. Stingers and cuts have their own duration. **Discard** cancels prepared changes. TAKE shortcut: **Command Return** on Mac, **Ctrl Return** on Windows, while the dock has focus.

**OBS Program.** In the **Options** menu, tick **OBS Program** to put OBS's Program in the matrix: what goes to the stream and the recording, as one more column of the matrix, before the outputs. It takes OBS scenes only. In Direct a click puts the scene on Program at once, with OBS's transition (in the matrix the column is called **PGM**). In Studio Mode OBS does not take a new transition while one is running: a scene clicked meanwhile stays orange and goes on air as soon as the transition ends; clicking the scene on air cancels the wait. In Preview it prepares it: one **TAKE** puts outputs and Program on air together, and with the shared duration the transitions end together. With OBS in Studio Mode the prepared scene goes to OBS's preview too; from then on, a change of the preview in OBS is followed, and taking it in OBS clears the preparation. The preview OBS already has on its own is never taken as a preparation. Presets save the Program scene too and recall it with the outputs. To have the same video on the LED wall and in the stream, in sync and with one audio, use the **same source** in the custom scene and in the 16:9 OBS scene: it is one player, which does not restart moving from one to the other. The column is off at first, since it drives the stream, and the setting is saved with the mappings.

The **Presets** tab offers list and grid views. Saving in Preview mode stores the prepared routes; otherwise it stores the current routes. **Load into Preview** loads a preset for editing without switching the outputs. A preset is a complete snapshot: outputs absent from it become black. Presets never change output mapping.

![Presets as a list, with a preset in Preview and the TAKE row](images/easymatrix-presets-list.png)

![Presets as a grid, with the title and timer icons](images/easymatrix-presets-grid.png)

**Titles and timers in presets.** With **QuickOverlay** and **TimeManager** installed (1.0.0 or later), a preset's TAKE can also put a title and a timer on air, as a vision mixer's memories: "Talk 1" puts the speaker on the outputs, their lower third and their countdown. When a preset is saved, the window offers the title ready in QuickOverlay and the timer ready in TimeManager (with nothing ready, the one on air): tick them to include them; they start unticked. Later, with a right click on the preset in the list, **Title** and **Timer** are picked from the list of titles and timers, or **None**. With nothing ticked the preset's TAKE puts no title or timer on air, and does not take off those on air. The preset remembers the title and the timer by their code, not their text: correct a name in QuickOverlay and the preset uses the corrected one. In **Preview** the recall prepares them in the two plugins (the orange dot) without touching what is on air; EasyMatrix's **TAKE** puts outputs, title and timer on air together, each with its own transition and OBS's duration, so they end together; the timer starts as with TimeManager's TAKE. Only what the preset prepared goes on air, even if another title was chosen in QuickOverlay's panel meanwhile. **Discard** forgets the prepared title and timer too. In **Direct** the recall puts them on air at once. To take a title or timer off, use QuickOverlay's and TimeManager's panels, which stay independent. In the preset list two small icons, a lower third and a stopwatch, show that a preset includes a title and a timer; hovering shows which. The icons turn orange when a title or timer is gone (row removed from the rundown, timer deleted, plugin not installed): the recall skips it and says so. Without the two plugins presets keep their title and timer and recall only the outputs.

The multiview button opens a window or uses a free physical screen. It shows output Program and, in Preview mode, Preview, with Preview on the left. A **canvas** is one tile, its whole picture in its real proportions (for example 32:9), with the seams between screens marked and each screen named; test patterns show in their own screen's part. With the PGM column on, the first tile is **OBS's Program**, red, what goes to the stream; beside it, in Studio Mode or in Preview, the scene that goes on air at the next TAKE. Tiles are laid out in rows, all as high, as wide as their proportions say, as large as possible.

![The automatic multiview: Preview in orange and Program in red for canvases and outputs](images/easymatrix-multiview.png)

**Multiview layouts.** What is described above is the **Automatic** layout, which updates itself as you add outputs or canvases. In the multiview menu, under **Layout**, choose another layout or **Edit layouts…**. In the editor press **New** (empty, or "As the automatic one" to start from it), give it a name, then tick on the left what to show: each output or canvas **on air** and **next** as separate tiles, **OBS Program** and **OBS Preview**, **custom scenes**, any OBS **scene** or **source** (watched only, never put on air), **System status** and the **Clock**. The preview is the real multiview, in its proportions: drag tiles on the grid, or their corner to enlarge them, or type column, row, width and height; arrows move, with Shift they resize. For each tile choose whether to show **name**, **tally**, **resolution**, **VU** and **signal**. **Arrange** puts things in order (OBS Program large, each output with its next picture beside it, canvases wide). A scene's or source's tally is red when it is on air anywhere, OBS Program or an output, green when it is in OBS's preview. A "next" tile in Direct says so rather than staying black.

- **VU**: two bars on the right side, green, yellow above −20 dBFS and red above −9 (the OBS mixer's thresholds), with a held peak. For OBS Program it is the mix of track 1; for an output or a canvas, the source on air; for a source, its own OBS meter. Without audio the bars stay empty.
- **Signal**: a green or red LED in the top left; when the source has no picture the tile dims with *NO SIGNAL* (a capture or NDI that stopped sending frames), *ERROR* or *STOPPED* (a media in error, ended or stopped), *MISSING* (source deleted). For an output it is the source on air. Checked twice a second.
- **System status**: real and expected frame rate, render time, late and skipped frames, OBS's CPU and memory, the GPU and the dropped frames of each active output (streaming, recording, replay, virtual camera), each with a green, orange or red dot judged on the last 5 seconds. Where the system does not tell the GPU, "n/a".
- **Clock**: this computer's time, large, with the date.

In the multiview menu, **Always on top** keeps the multiview above every window, OBS included; it is this computer's choice, saved with the mappings, and the multiview opens again where it was.

**Light tiles.** Scenes, sources and custom scenes in the multiview are drawn once, into a smaller picture shared by every tile, window and editor preview showing them. In the multiview menu choose the **rate** (full, half, a third, a quarter of OBS's: fractions, so updates are regular) and the maximum **resolution** (270p, 360p, 540p, 720p, full); half and 540p at first, this computer's choices kept with the mappings. OBS Preview always updates every frame; outputs, canvases and OBS Program are drawn as they are, at full rate. Every change is on the multiview at once; **Cancel** puts everything back. Layouts are saved with the scene collection; a deleted source leaves its tile marked "missing". They come from the MultiMonitor plugin, which stays available on its own for those who do not use EasyMatrix. Stop the output on a screen before using that screen for fullscreen multiview.

## Mapping, displays and persistence

Every screen is arranged in one place: the **canvas editor**. In its list, after the canvases, come the **outputs on their own**: for each choose **fit**, **fill**, **stretch** or **1:1** and the **active area**, in the fields or drawn with the mouse (for an output of a canvas, holding Cmd, or Ctrl on Windows). The active area is the part of the output's pixels that shows the picture, as a LED processor that takes 1920 × 1080 but uses panels on part of it: the rest stays black. It also applies to each output of a canvas, in that output's pixels: its part of the picture goes there, unchanged. To compose or crop sources, use a **custom scene**, with its layers' crop. The output's gear keeps the name, window size, reopening with the screen and the **Arrange in the canvas…** button, which opens the editor on that output; a source crop set with an earlier version stays while ticked. Changes apply immediately; **Cancel** restores the previous settings. Set physical display resolution in the operating system.

The panel follows the language chosen in OBS: Italian when OBS is in Italian, English otherwise.

**Test patterns.** The test pattern button beside the multiview button lines up screens in the room. For each output choose **Colour bars**, **Grid** or **Identification**; **Identify all outputs** and **Remove all test patterns** act on every output at once. Bars and grid replace the picture and fill the whole output, whatever its mapping: the grid has white lines on the first and last pixels, a centre cross, diagonals and a circle, and outlines the active area in orange. Identification stays over the picture on air, with the output's number, name, screen and size, and a border in a colour of its own. While a pattern is on, the output row is orange and reads **Test**, and the multiview shows the pattern too. Test patterns are never saved: OBS always starts without them.

**Canvas.** A canvas makes several outputs show one picture: a LED wall driven by two outputs, projectors side by side, stacked screens. The **Canvas** button, beside the test pattern button, opens the editor: press **New**, give it a name, tick the outputs and drag them into place. They snap to the edges of the others; the arrow keys move them by 1 pixel, by 10 with Shift. **Side by side**, **Stacked** and **Grid** arrange them in one click, and the X, Y, width and height fields give the exact position. Each output starts at its real resolution; for a LED processor that takes another size, change its width and height. Scaling says how the source fills the whole canvas. While you edit, the canvas outputs show their identification and every change goes on air at once; **Cancel** puts everything back.

In the matrix the canvas is one column, with its name: a click, black, a preset or a TAKE apply to all its outputs, which always show the first one's source. A preset saved before the canvas is recalled with the first output's source. In the settings of a canvas output, scaling, area and crop are set aside while the output belongs to it. Canvases describe the installation: they are saved with the mappings in `plugin_config/easy-matrix/mappings.json`, not in the scene collection.

**Projector blending.** Two projectors side by side overlap a little, so that the seam does not show; in the overlap, though, the light is doubled. With **Blending** on, in the canvas editor, each output fades towards its own edge where another covers it: together they are as bright as one. The zones come from the overlaps, in a grid too (each fades towards the ones beside it, not the diagonal one) and with the active area. To overlap them, type the pixels in **Overlap** and press **Side by side**, **Stacked** or **Grid**; in the editor's view the zones darken towards the edge. **Gamma** is the projectors', usually 2.2: if the zone looks brighter than the rest lower it, if it looks darker raise it. The multiview shows the whole canvas, without fades. Geometric correction, matching colour and brightness, and black level stay with the projectors (in dark scenes the overlap stays slightly brighter). Test patterns are not faded, so the two projectors' grids can be lined up.

![The canvas editor: three outputs side by side with overlap and blending](images/easymatrix-canvas.png)

**Custom scenes.** In OBS every scene has the size of the canvas; a canvas of two 1920×1080 outputs side by side is 3840×1080 instead. A custom scene has the size of its canvas and is made of layers: each one is an OBS scene or source that already exists (slides, camera, logo, an animated background), in a rectangle of the canvas. The **Custom scenes** button, beside the canvas button, opens the editor: press **New**, choose the canvas, then **Add layer**. A new layer comes in at its real size in the middle of the canvas, or fitted to the canvas when larger. Drag layers to move them, the white corner to resize them, the small squares on the sides to stretch one side. Edges **and centres** snap to the canvas, to each dashed output and to the other layers, and to the same width or height as another; a light-blue line says to what. **Alt** (Option on Mac) leaves the layer free.

Sizes follow the source: EasyMatrix knows its resolution, even of a video that is not playing (read a moment from a private, muted copy of the file), and says below the fields, for example, "Source 1920 × 1080 px · scale 33%" (orange over 100%, that is enlarged). With **Proportions** on, the default, resizing or typing a width brings the right height with it; **Shift** while dragging does the opposite. Only the part of the rectangle the picture really reaches is coloured: with "Fit" the bands show. **1:1** puts one source pixel per canvas pixel; **Fit to source** shrinks the rectangle onto the picture, taking the bands away without moving it; **Align** brings the layer to the edges or the centre of the canvas or of an output.

**Crop**: the pixels taken off the source on each side, as OBS's Crop, with the same numbers. Type them in the fields, or drag a side holding **Cmd** (Ctrl on Windows): the picture keeps its scale, the rectangle shrinks by what is taken off, and the whole source shows faintly meanwhile. **Fill** puts a layer exactly on one output or on the whole canvas; scaling says how the content fills its rectangle. The top layer in the list is in front. **Duplicate** makes a variant to edit.

Custom scenes are the first inputs in the matrix, marked "Custom scene": send them to the canvas with a click, a preset or a TAKE. A 3840×1080 background on a 3840×1080 canvas is drawn at its full resolution. If the scene is on air, the editor says so: every change shows at once. Custom scenes are saved with the show, in the scene collection; if a source is deleted from OBS, its layer stays in the list as "missing" and comes back when the source does. Audio of the sources in a custom scene is heard only if they are already in the OBS mix.

**Active sources and videos.** For OBS a source on Program is *active*; one shown elsewhere (preview, projectors) is only *showing*; with default settings a media source only plays once it becomes active. EasyMatrix makes the sources on air on running outputs active, as on Program: videos play, and start again from the top when they come back on air if set to "Restart playback when source becomes active". In a TAKE the incoming scene's videos enter held on their first frame and start once the transition has ended, while the outgoing scene's videos run to the end. The same source used on the outputs and on Program is one player: it does not restart when it moves from one to the other and stops only when it is on air nowhere. Tally lights and plugins that read the active state also see what the outputs show as on air. The multiview, the Preview previews and black never make anything active.

Disconnecting a screen stops its output. **Reopen when the screen comes back** optionally reopens it after the display settles; this is off by default. Stopping the output cancels the waiting restart. Identical screens and adapters without serial numbers may need reassignment after restarting OBS or changing cables. Removing an offline output also removes it from presets.

Routes and presets are stored in the OBS scene collection. Labels, mapping and restart options live separately in `plugin_config/easy-matrix/mappings.json`. Unreadable collection data is preserved; after an edit, the original is retained under `easy-matrix-preserved`. Invalid mapping files are copied to a `.non-letto` recovery file before a replacement can be saved. If recovery copying fails, the original is protected from overwriting. Check the dock notice and OBS log for recovery errors.

## Troubleshooting and removal

If the dock is missing, check architecture, OBS version, installation path, duplicate copies and macOS quarantine. OBS Safe Mode disables third-party plugins. If an output is black, check source availability, assignment, output start, Preview mode, crop and active area. In **Help → Log Files → View Current Log**, search for `EasyMatrix`. A useful bug report includes plugin/OBS version, OS, architecture, GPU, display connection, reproduction steps and a log with private information removed.

Video only: no audio routing, warping, edge blending or guaranteed synchronization between outputs. Check GPU load and rendering lag with your actual sources and displays before production use.

To uninstall, close OBS and remove only the installed `easy-matrix.plugin` bundle or `easy-matrix` directory. Mapping and collection data remain for reinstallation. When downgrading, also restore your configuration backups.
