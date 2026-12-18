# Third-party notices

## Smithbox / Andre.Formats / Andre.SoulsFormats

This tool directly builds against Smithbox 2.2.4 commit `1b46d2c9f82d1c3635ff7c12c526e05a8ba4208f` from `https://github.com/vawser/Smithbox`.

Smithbox is licensed under the MIT License. Copyright (c) 2025 Vawser; Copyright (c) 2018 Katalash, Meowmaritus. The complete upstream MIT text is distributed as `licenses/Smithbox-MIT.txt` in published output and remains at `upstream/Smithbox/LICENSE` in source.

Smithbox credits SoulsFormats to TKGP/JKAnderson and the Andre fast PARAM implementation states that it is based on the SoulsFormats PARAM implementation. The exact source and project dependency graph are retained in the upstream checkout.

The Smithbox `Andre.SoulsFormats` project declares these NuGet dependencies at tag 2.2.4: BouncyCastle.Cryptography 2.6.2, CommunityToolkit.HighPerformance 8.4.2, DotNext.IO 6.3.0, DotNext.Unsafe 6.3.0, DrSwizzler 1.1.1, Microsoft.Extensions.Logging 10.0.9, Microsoft.Extensions.Logging.Console 10.0.9, and ZstdNet 1.5.7. Their transitive runtime files are included by .NET publish as required, except for the explicit compatibility override below.

## ZstdNet 1.4.5 compatibility pin

This project overrides only Smithbox's ZstdNet package version to 1.4.5 (`https://github.com/skbkontur/ZstdNet`). The NuGet package identifies SKB Kontur as author/owner and ships a BSD license covering its bundled Zstandard software; that exact text is distributed as `licenses/ZstdNet-1.4.5-BSD.txt`.

The pin is evidence-driven: Smithbox's unchanged `contentSizeFlag=0`, `windowLog=16`, level-15 path with ZstdNet 1.5.7 generated the failed v1 no-op stream; the same path with ZstdNet 1.4.5 reproduces the immutable accepted encrypted regulation and compressed DCX payload byte-for-byte. `Directory.Build.targets` applies the override without changing the upstream checkout, and `Build.ps1` refuses any resolved version other than 1.4.5.0.
