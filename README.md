# KytyPS5 Native BC-250 — MouseNative v1

Native-feel keyboard/mouse controls for GTA VI (PPSA38500 v01.002.001) on KytyPS5-Native v0.1.9, built and tested on AMD BC-250 under Linux.

## What's new
- **Rotation-budget mouse look** — mouse movement becomes exact camera rotation. Slow pans are precise, fast flicks no longer saturate at one speed or keep turning long after you stop.
- **Guest camera tuning patcher** — at runtime (signature-gated, memory only): slew off, axis-snap off, edge-ramp off, and action scale 4.0 on the look actions, raising the effective turn cap from ~210°/s to ~842°/s.
- **Automatic vehicle mode** — entering a car switches W=R2 (accelerate), S=L2 (brake), LMB=R1 (shoot), RMB hold=L1 (weapon wheel). Getting out switches straight back. No toggle key.
- 2 ms mouse polling for lower input lag.

## Install
1. Download `KytyPS5-Native-BC250-MouseNative-v1.AppImage` and verify it against `SHA256SUMS.txt`:
   `67ce1b5bbcd855c915d4b231dc23270ac20097774ab8c11ab40a88081dc7cb17`
2. Make it executable: `chmod +x KytyPS5-Native-BC250-MouseNative-v1.AppImage`
3. **Back up your current AppImage first**, then replace it or point your launcher/shortcut at this file.

## Recommended in-game settings (Settings → Controller)
- Horizontal / Vertical Look Sensitivity: **14 / 14**
- Horizontal / Vertical Aim Sensitivity: **12 / 12**
- Look Acceleration: **max** · Aim Acceleration: **max**
- Aim Response Curve: **Standard**
- Deadzone (Right Stick): **4**

## Recommended keyboard/mouse map
Paste into the launcher's *Custom controller mapping* field (one `Control=Input` per line). Click the game window to capture the mouse for camera/aim. Note the token is `Left Shift` (with a space) — `L3=LShift` will fail to launch.

Cross=Space
Circle=R
Square=E
Triangle=F
Up=Up
Down=Down
Left=Left
Right=Right
L1=Tab
R1=Q
L2=Mouse:Right
R2=Mouse:Left
L3=Left Shift
R3=C
TouchPad=M
TouchPadMode=F6
LeftStickUp=W
LeftStickDown=S
LeftStickLeft=A
LeftStickRight=D
MouseSensitivity=0.6
Options=Backspace

Adjust `MouseSensitivity` (0.4–1.0) to taste and restart the game session after changes.

## Notes
- The guest patcher is signature-gated for PPSA38500 v01.002.001: on any other build it disables itself and behaves like stock. No game files are modified on disk; restart the game to undo guest patches.
- Source: PR #22 / branch `mouse-native-look` on the fork this release was cut from.
- Camera pipeline constants traced by mnk-mod (PhialsBasement/gta6-mnk-mod). Mouse-look approach inspired by Darner/vodka native mouse work.
# KytyPS5 Native — AMD BC-250

[![Support development on Ko-fi](https://img.shields.io/badge/Ko--fi-Support%20development-FF5E5B?logo=ko-fi&logoColor=white)](https://ko-fi.com/davidmorazasanchez)

A free, open-source community fork of **[Superkeka's KytyPS5-Native](https://github.com/superkeka/KytyPS5-Native)**, integrating [MastaG's BC-250 work](https://github.com/MastaG/KytyPS5-Native), [Lonewolf's HelixSR](https://github.com/lonewolf0622/HelixSR), and our own launcher, graphics, performance and compatibility improvements.

Built for AMD BC-250 on Linux. No games, firmware, keys, or proprietary neural models are included.

[**Download v0.1.9 release**](https://github.com/dmorazasanchez/KytyPS5-Native---BC-250-HelixSR-/releases/tag/v0.1.9) · [Stable release](https://github.com/dmorazasanchez/KytyPS5-Native---BC-250-HelixSR-/releases/latest) · [All releases](https://github.com/dmorazasanchez/KytyPS5-Native---BC-250-HelixSR-/releases) · [Report an issue](https://github.com/dmorazasanchez/KytyPS5-Native---BC-250-HelixSR-/issues)

**Latest stable release: [v0.1.9](https://github.com/dmorazasanchez/KytyPS5-Native---BC-250-HelixSR-/releases/tag/v0.1.9).** Available through the stable updater or direct download.

## What is new in v0.1.9

- **PPSA38500 native PSSR + HelixSR:** uses original linear HDR colour, motion vectors, depth, exposure and 32-phase jitter. Checkerboard silhouette repair improves reconstruction; fused PSSR/FG guides and merged EOP synchronization reduce redundant work. DLSS Model E and FSR 4 are available; the TAA route remains selectable.
- **PPSA38500 native FSR 3.1 frame generation:** fixed 2x interpolation at 1440p or 2160p for 4K output, coalesced Vulkan barriers, RDNA2 v_msad_u8 optical flow, fused depth clear/scatter, fewer blits and multi-buffer direct detiling. Mailbox/VRR pacing prioritizes real-frame presentation.
- **PPSA38500 live graphics controls:** switch DLSS/FSR 4, internal 1080p/1296p/1440p rendering and frame generation from the PS menu. Yotei retains its existing FSR3/AGC route; the PPSA38500-specific PSSR work is not yet ported.
- **Upstream integration:** Superkeka, MastaG (e5246173) and Etisare (84e86e32): GPU memory mapping, WinMap batching, stream rehead/slot reuse, live VM flushing, APR read-ahead, AMPR cross-engine wakeups, CreatedHandles deadlock fix, lock-free ListedHandlesGen, save-data safety, audio/video and KFD cleanup.
- **BC-250 defaults:** updated memory and synchronization settings, with kernel-dependent WinMap and LiveVmFlush failing closed on unsupported kernels. PR #20 adds optional PRT unsynchronized mapping and diagnostics.
- **Launcher and Decky:** fixed accidental relaunch on exit, desktop-mode button visibility and scrolling dialogs; updated Decky plugin and installation instructions.

See the [v0.1.9 release notes and validation report](https://github.com/dmorazasanchez/KytyPS5-Native---BC-250-HelixSR-/releases/tag/v0.1.9). No universal FPS improvement is claimed; broader gameplay validation remains outstanding.

## Integrated offline trainer update

The supported story-mode profile now has a bundled native trainer in the PS menu. Enable it from Cheats → Integrated trainer (offline). It derives verification data in memory from the user's own exact executable; no game code or guard table is distributed. Kerosene (MIT) and ScriptHook VI NativeDB (CC BY 4.0) are credited in `trainer/`. Some actions depend on separately supplied compatible patches; unsupported actions fail closed. No online use.

## Getting started

1. Download the AppImage and SHA256SUMS from the [v0.1.9 release](https://github.com/dmorazasanchez/KytyPS5-Native---BC-250-HelixSR-/releases/tag/v0.1.9) or the [stable release](https://github.com/dmorazasanchez/KytyPS5-Native---BC-250-HelixSR-/releases/latest).
2. Verify the checksum, make the AppImage executable and launch it.
3. Add a folder or archive containing your legally obtained game files.
4. Start with the Dmorazasanchez performance profile, game-native graphics and frame generation off. Set up optional HelixSR separately if desired.

AppImage and portable TAR packages are available. If FUSE is unavailable, use `--appimage-extract-and-run` or extract the TAR and run `AppRun`.

## Requirements

AMD BC-250 (x86-64-v3), compatible AMDGPU/KFD kernel, Mesa RADV/Vulkan, and X11 or Xwayland. CachyOS is the tested distribution; other distributions must meet the host driver and library requirements. The full bundle currently requires glibc 2.44, GLIBCXX 3.4.35 and CXXABI 1.3.13 (the current native core imports glibc 2.44). Use the built-in system doctor before changing kernel or memory settings.

## Tested games

Historical BC-250 gameplay observations, not guaranteed frame rates. See the [compatibility guide](docs/COMPATIBILITY.md) and release validation reports.

| Game | Historical gameplay observations |
| --- | --- |
| ASTRO BOT | Up to 60 FPS; optional Helix reconstruction. |
| Demon's Souls | Performance mode up to 60 FPS; cinematic mode around 30 FPS, or 60 displayed FPS with FG. |
| Ghost of Yōtei | Performance mode up to 60 FPS; quality and RT modes around 30 FPS, or 60 displayed FPS with FG. |
| Marvel's Wolverine | Performance mode up to 60 FPS; fidelity mode around 30 FPS, or 60 displayed FPS with FG. |

The v0.1.3 release passed 9 fast-core regression tests, a serial archive test, 202 package checks, 283 launcher checks, and 4 updater tests. A real AppImage update and rollback from the installed development v0.1.2 passed in an isolated environment, with test user data preserved. A clean gameplay session with the revised trainer ran for over 12 minutes and exited without a recorded GPU reset or guest exception. The maintainer also successfully tested different trainer actions. Not every individual option or multi-hour endurance is guaranteed. The [source provenance reconciliation](SOURCE-PROVENANCE.md) links the recovered historical build records and verifies matching inherited binary hashes.

## Decky plugin installation

To use the optional Steam Gaming Mode plugin in `decky-plugin/`:

1. Install Decky Loader and enable **Developer Mode** in Decky settings.
2. Build or unpack `decky-plugin/` (see [`decky-plugin/README.md`](decky-plugin/README.md)):
   ```bash
   cd decky-plugin && pnpm install && pnpm run build
   sudo mkdir -p ~/homebrew/plugins/KytyPS5-Native
   sudo cp -r dist main.py package.json plugin.json ~/homebrew/plugins/KytyPS5-Native/
   sudo systemctl restart plugin_loader
   ```
   Or install a prebuilt plugin ZIP via **Quick Access (`...`) -> Decky -> Developer -> Install Plugin from ZIP**.

## Documentation

[Installation](docs/INSTALLATION.md) · [Graphics & HelixSR](docs/GRAPHICS.md) · [Performance](docs/PERFORMANCE.md) · [Compatibility](docs/COMPATIBILITY.md) · [Troubleshooting](docs/TROUBLESHOOTING.md) · [Build](docs/BUILD.md)

## Credits and licenses

This is a community integration, not the original emulator or reconstruction technology. Credit belongs to the original authors.

- [Original Kyty / InoriRus](https://github.com/InoriRus/Kyty) and [KytyPS5 contributors](https://github.com/KytyPS5/KytyPS5), including nmzik.
- [Superkeka](https://github.com/superkeka/KytyPS5-Native) — native emulator, compatibility and foundational GPU work.
- [MastaG](https://github.com/MastaG/KytyPS5-Native) and [BC-250 kernel contributors](https://github.com/MastaG/linux-cachyos-bc250) — driver, memory, streaming, audio and synchronization improvements.
- [Lonewolf0622](https://github.com/lonewolf0622/HelixSR) — original HelixSR project. Neon — graphics and performance integration; David / dmorazasanchez — integration, testing, launcher and packaging.
- [XeMo / OnlyMoisties](https://github.com/OnlyMoisties/basic-menu-src) — original BasicMenu trainer. The integration is free, open source and retains original offline/version checks. Font credit: Daniel Hepper, based on Marcel Sondaar.
- Community patch authors, including GeeOhGee, TeeKay87, ZiZc3, Criminal, HSgod, idarius, TaPiOn-, k4k0gh0st, deFIATer/czupryneq, OverkillLabs3, Eizovoid, zer0day, Celogamez, Wander, Yharnam, ToKaMaK0 and other contributors. Upstream patch sources include [HEN-Cheats-Collection](https://github.com/TeeKay87/HEN-Cheats-Collection), [VI-Patch](https://github.com/ZiZc3/VI-Patch) and [KytyPS5 Modules](https://kytyps5.github.io/KytyPS5-Modules/). Individual catalog entries preserve their upstream credits.
- [AMD FidelityFX](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK), [Exzap ZArchive](https://github.com/Exzap/ZArchive), [Zstandard](https://github.com/facebook/zstd), [LZ4](https://github.com/lz4/lz4), [Eugenio Segala / MAKO](https://github.com/eugeniosegala/MAKO), SharpEmu frontend, and Valve, AMDGPU/DRM and Linux contributors.

Native emulator: GPL-2.0-only with original Kyty MIT notices; launcher adaptation GPL-2.0-or-later. See [LICENSE](LICENSE), [original MIT notice](LICENSES/Kyty-MIT.txt), and [third-party notices](beta/packaging/THIRD-PARTY.md). AI tools assisted implementation and review; upstream human authors retain their credit.

Donations are entirely voluntary and do not unlock builds, trainer features or priority support. Please also support the original developers.
