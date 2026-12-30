# EldenNRContentMerge

Merges Nightreign content packs into a mod package, and makes such packs. A command-line program of its own; the launcher starts it when a pack is switched on.

Licence: GNU GPL version 3 (LICENSE). This folder is the whole source.

Libraries, unchanged:

| File | From | Licence |
| --- | --- | --- |
| SoulsFormats.dll | WitchyBND 3.0.1.0, https://github.com/ividyon/WitchyBND/tree/3.0.1.0 (SoulsFormatsNEXT, https://github.com/soulsmods/SoulsFormatsNEXT) | GPLv3 |
| ZstdNet.dll, x64/libzstd.dll | NuGet ZstdNet 1.4.5, https://github.com/skbkontur/ZstdNet | BSD 3-Clause |

Build: put the libraries in `lib/` (libzstd.dll in `lib/x64/`), then `dotnet build -c Release` with the .NET 8 SDK.

```
EldenNRContentMerge pack  GAME_DIR AUTHOR_BASE CONTENT NEW_PACK ID VERSION
EldenNRContentMerge merge GAME_DIR BASE CACHE PACK [PACK ...]
EldenNRContentMerge update GAME_DIR PACKAGE PACK NEW_PACK VERSION
```

`update`: the package now changes places the pack changes too, so the pack is off. Writes a copy that keeps the pack's side of each (`changes/keep.json`), as long as the package's side stays what it is now. Exit code 2 and no output when something can't be settled that way, such as an ID that is taken.
