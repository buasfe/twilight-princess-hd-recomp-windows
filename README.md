# Twilight Princess HD: Recompiled — Windows Edition

Windows Edition is a native Windows x86-64 Vulkan recompilation maintained by [buasfe](https://github.com/buasfe). It builds on [AsadSi’s Twilight Princess HD recompilation](https://github.com/AsadSi/twilight-princess-hd-recomp) and the [ZeldaWWHDRecomp](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp) recompiler, Cafe OS runtime and graphics infrastructure. Setup verifies and translates the Wii U executable from your own game dump, then links it with the native runtime on your PC.

## Windows setup

**[Download TwilightPrincessHD-Windows-Setup-x64.zip](https://github.com/buasfe/twilight-princess-hd-recomp-windows/releases/download/v1.0.0/TwilightPrincessHD-Windows-Setup-x64.zip)**

This Windows 11 x86-64 edition requires a compatible Vulkan driver, an internet connection for the first build, and your own copy of **Twilight Princess HD for Wii U, USA Rev 2 (v81)**.

1. Extract the entire ZIP into a writable folder and open **Twilight Princess HD.exe**.
2. Choose an install folder and point Setup at your Wii U game files. An extracted folder with **code**, **content** and **meta** is the simplest input.
3. Let Setup download and verify the compiler, then build the game locally. Open the same launcher again to play.

**Updating from an earlier version:** the launcher you already have cannot update itself, so download the new ZIP. Save in the game first, extract the new ZIP into a new folder, open it and choose **Update an earlier version...**, then the folder of the earlier release or of the installed game. Setup reuses your game files, saves, settings and controls, so no keys or disc image are needed. If the game was installed inside the earlier release folder, they are copied and that folder stays as it is. If it was installed in a folder of its own, that installation is updated where it is after its saves and settings are copied to `save/backups`. From then on, start the game with the new **Twilight Princess HD.exe**. The old launcher would offer to rebuild its own older version.

**Saves carry over, save states do not.** Normal saves made inside the game (the Quest Log) from earlier versions work in v1.0.0. Save states, the snapshots in the F1 **Saves** tab, only load in the exact version that made them, so states from earlier versions and test builds do not load in v1.0.0. Before you update, load your state in the old version and save in the game.

To optionally use the GameCube cinematic, choose **Title-screen cinematic** when setup finishes or hold **Shift** while opening the launcher. Select your own USA GameCube ISO and a local copy of FFmpeg. The default is the normal Wii U title screen. [Cinematic setup](docs/title-attract-movie.md)

The ZIP includes the builder, tools and runtime components. Your game files, locally compiled executable and cinematic stay on your PC. Hold **Shift** or pass **--setup** to repair an install, use a different folder or import a Wii U or Cemu save.

By using the Windows setup, you agree to the Microsoft Distributable Code restrictions in the bundled Python licence. [Python licence and third-party terms](https://docs.python.org/3.13/license.html)

![The Windows setup welcome screen](docs/installer/welcome.png)

| Choose your game files | Follow local build progress |
| --- | --- |
| ![File selection for a disc image, Cemu archive or extracted game folder](docs/installer/game-files.png) | ![The setup progress screen during a local game build](docs/installer/build-progress.png) |

The original source release is still available. [20th Anniversary Preview](https://github.com/buasfe/twilight-princess-hd-recomp-windows/releases/tag/v0.1.0-windows-preview.1)

## Development progress

| Area | Implementation and verification |
| --- | --- |
| Windows and saves | The anniversary build was tested on Windows 11 with Vulkan, audio, save and reload, and Ordon gameplay, including 21:9 and 2× internal resolution. Later isolated installs generated, compiled and linked USA Rev 2 game code with the checksum-verified compiler. Launcher detection and a Vulkan smoke test passed on the final private integration package. |
| Controllers and button prompts | Xbox Series input was tested in Wii U GamePad and Pro Controller modes. The maintainer also used a physical PS5 DualSense extensively and confirmed that controller input and PlayStation prompts work. F1 **Controls** manages controller mode, bindings, dead zones and prompt style. The controller fixes cover reconnects, input after closing F1 and idle menu scrolling. Binding-aware Xbox, PlayStation and Original Wii U prompts were visually checked in the Ordon HUD and Quest Log. Tests cover custom bindings and hotplug policy. Automatic PlayStation style selection on a physical DualSense still needs a dedicated check with F1 set to **Auto**. |
| 60 FPS HUD and animation | In Windows/Vulkan previews, dialogue glow remained steady and Epona’s spur icons stayed in place. A later preview confirmed the reins no longer jumped between 60 FPS frames, with the original occasional clipping still visible. At 120 FPS the forest that used to slow the game down was measured at full speed, and the lantern's light, the Twilight's squares and the HUD's button glow were checked picture by picture. The 60, 120 and 240 FPS options interpolate presentation from the original 30 Hz gameplay clock. |
| Ultrawide UI | HUD, dialogue, item wheel, Collection, Golden Bugs, Fish Journal, quest log and maps were looked at in the game at 21:9, and the main menus at 16:10 and 32:9. Item-get screens, shops and Match Window at other shapes were not. |
| Title-screen cinematics | Earlier isolated previews confirmed playback from a local GameCube ISO after the HD opening, a return to the opening and controller skipping with a DualSense. |

Changes and known issues of each version are in the [changelog](CHANGELOG.md). Hardware and full-game progression coverage are limited.

## Game files and compatibility

- The supported input is **Twilight Princess HD for Wii U, USA Rev 2 (v81)**, title ID `00050000-1019E500`. Setup accepts an extracted folder containing `code/Zelda.rpx`, `content/` and `meta/`, a compatible Cemu `.wua` archive, or a `.wud` or `.wux` disc image. Use individual local disc and common-key files for encrypted images. Multi-entry Cemu `keys.txt` import is unsupported. The final private installation check used an extracted folder. Other regions, revisions and update combinations remain outside the tested game inputs.
- Windows testing targets x86-64 with a Vulkan 1.3 driver or Vulkan 1.1/1.2 with `VK_KHR_dynamic_rendering` and the required dependencies. Use Setup’s **Check Vulkan compatibility** on laptops and dual-GPU machines. The [Windows build guide](docs/windows.md) has the source-build requirements.
- The default install folder is `data/` beside the launcher. Keep any extracted game folder used in place at its selected path.
- F1 **Controls → Button prompts** offers Auto and manual styles. Auto uses the detected controller family. Virtual controllers can report a different family, so select PlayStation or Xbox explicitly when needed. [Controller prompt notes](docs/button-glyphs-development.md)

## Build from source

1. Follow the [Windows build guide](docs/windows.md) to prepare Vulkan headers, LLVM-MinGW, CMake, Ninja and Python, then build and run the placeholder runtime tests.
2. Verify your extracted USA Rev 2 game folder and use the guide to generate and compile the native executable locally.
3. Launch with `--game` pointing at the extracted folder. Use `--save` to keep your test saves separate.

Keep game files, keys, generated code, linked game executables, saves and optional media local. See the [setup packaging guide](docs/windows-setup-release.md) for the game-free build process.

## Support development

This project is free and always will be: no paid features, no exclusive builds, no early access. If you enjoy it and would like to support the development work, you can do so on [Ko-fi](https://ko-fi.com/buasfe). This is entirely voluntary and changes nothing about what you get. Bug reports and testing help just as much.

## Issues and credits

Bug reports and community contributions are welcome. Include the setup version, Windows version, GPU and driver, controller mode, resolution and steps to reproduce. For rendering issues, include the presentation rate and whether the issue also occurs at 30 FPS. Redact local paths and credentials from logs. [GitHub Issues](https://github.com/buasfe/twilight-princess-hd-recomp-windows/issues)

Windows development has used extensive AI-assisted coding alongside hands-on testing and debugging by the maintainer. The project is unofficial. Project source is under the [Mozilla Public License 2.0](LICENSE). Vendored dependencies retain their own licence notices. See the [upstream and contributor credits](CREDITS.md).
