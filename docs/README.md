# SwapForceRecomp documentation

This folder is the project wiki. Pages, roughly in reading order:

| Page | What it covers |
|---|---|
| [settings.md](settings.md) | Every setting of the game: what it does, how it starts, what fits which PC |
| [roadmap.md](roadmap.md) | Phases 0 to 5: goals, done criteria, risks |
| [STATUS.md](STATUS.md) | What works right now; updated at the end of every session |
| [game/swap-force.md](game/swap-force.md) | The game, the target dump, how it differs from Giants, open questions |
| [architecture.md](architecture.md) | Repository layout, recompile pipeline, app lifecycle, settings |
| [development.md](development.md) | Building from source on Windows |
| [build.md](build.md) | Codegen fixes (`config/default.toml`), kernel stubs, the fix loop, testing |
| [reverse-engineering.md](reverse-engineering.md) | Headless Ghidra: identify and name functions |
| [portal.md](portal.md) | Portal of Power: protocol, figures, swappers, overlay |
| [menus.md](menus.md) | Menus and keys: portal menu, player menu, settings menu |
| [portal-compatibility.md](portal-compatibility.md) | Which real portal works with which game and with this port |
| [releasing.md](releasing.md) | Packaging the installer and publishing a release |
| [high-framerate.md](high-framerate.md) | Research: unlocking 60/120/144 FPS without breaking game speed |
| [performance.md](performance.md) | Where the frame time goes, the x86-64-v3 measurement, what emulators do for smoothness |
| [native-renderer.md](native-renderer.md) | Feasibility of a native renderer instead of the GPU emulation: what was measured, how other ports did it, an estimate |
| [online co-op](https://github.com/tsapZ/SkylandersCoreOfLight/blob/main/docs/online-coop.md) | The first plan for online co-op; how it works now: [Play together](https://github.com/tsapZ/SkylandersCoreOfLight/blob/main/docs/play-together.md) |

Most of the tooling and several of these pages are adapted from
[GiantsRecomp](https://github.com/TheBiemGamer/GiantsRecomp). Anything that was measured on
Skylanders Giants and has not been confirmed on Swap Force yet is marked as such.

## Glossary

- **Static recompilation:** translating the game's PowerPC machine code into C++ once, ahead of
  time, and compiling that into a native Windows program. No emulation of the CPU at runtime.
- **ReXGlue:** the SDK that does the translation (codegen) and provides the runtime: Xbox 360
  kernel/XAM functions, the Xenos GPU on Direct3D 12/Vulkan, audio, input. Lives in
  `thirdparty/rexglue-sdk`.
- **`default.xex`:** the game's main executable on the disc. Everything in `config/default.toml`
  is keyed to addresses inside exactly one version of this file.
- **Codegen:** the build step that turns `rom/default.xex` into C++ under `generated/`. Runs
  locally; its output is never committed.
- **Guest address:** an address in the original Xbox 360 program (e.g. `0x82153BE8`). Functions
  without a known purpose are named `sub_<address>`.
- **Midasm hook:** a call into our own C++ inserted at a guest address, declared in
  `config/default.toml` and implemented in `src/hooks/`.
- **Kernel stub:** a placeholder for a kernel or XAM import the runtime does not implement,
  in `src/game/kernel_stubs.cpp`.
- **XAM ordinal:** Xbox system-library functions are imported by number. The portal goes through
  `xam.xex` ordinals 1185/1186.
- **Cvar:** a runtime setting (`REXCVAR_DEFINE_*`), set in `swapforcerecomp.toml`, by `--flag`
  or by a `REX_*` environment variable.
- **Swapper:** a Swap Force figure whose top and bottom halves come apart; each half is its own
  figure on the portal.
