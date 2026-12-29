# Forbidden Witchcraft - Soul Price

A Skyrim SE/AE SKSE plugin by tonycubed2. An add-on for [Marvellite - Forbidden Witchcraft](https://www.nexusmods.com/skyrimspecialedition/mods/204590), published with the permission of its author. The original mod is required.

## What it does

- **Souls:** while you carry The Whispering Grimoire, every monster or person you kill stores a soul in it: 1 for a normal enemy, 5 for a dungeon boss, dragon, giant or anyone more than 25% above your level. Peaceful animals, summoned creatures and raised bodies give nothing. The book holds up to 100.
- **Spells cost souls:** from 1 to 15 each. Without enough souls the cast is refused and a message says why. Held spells take 1 more soul every 5 seconds.
- **No instant kills:** a killing blow takes at most 50% of a normal enemy's full health, or 25% of a boss's. An enemy at or below that still dies. Bosses take 40% less damage from all of these spells.
- Everything has a slider in the F1 menu (SKSE Menu Framework) and a line in `ForbiddenWitchcraftSoulPrice.ini`.

## Requirements

- Marvellite - Forbidden Witchcraft 1.0.5
- SKSE64
- Address Library for SKSE Plugins
- SKSE Menu Framework (optional, for the sliders)

## Limitations

- Spells cast through Soulcore Blades or Soulcore Bows cost no souls.
- Skyrim VR is not supported.

## What is in this repository

Only the source code and settings of this add-on. The Nexus download also holds two edited settings files of Forbidden Witchcraft (its ini and its MCM settings.ini). They belong to Marvellite and are not published here.

## Log

`Documents\My Games\Skyrim Special Edition\SKSE\ForbiddenWitchcraftSoulPrice.log`

## Building

You need Visual Studio 2022, vcpkg (`VCPKG_ROOT` set) and [CommonLibSSE-NG](https://github.com/alandtse/CommonLibSSE-NG) 16.2.0, with the environment variable `CommonLibSSEPath_NG` set to its folder.

```
cmake --preset vs2022-windows
cmake --build build --config Release
```

## License

Copyright (c) 2026 Tony Torres (tonycubed2). GPL-3.0-or-later with the Modding Exception and the GPL-3.0 Linking Exception (with Corresponding Source): see [LICENSE](LICENSE) and [EXCEPTIONS.txt](EXCEPTIONS.txt). The DLL statically links CommonLibSSE-NG, which has the same license. Other libraries: [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt).

Made with the help of AI (Claude).
