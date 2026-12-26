# Third-party notices

[简体中文](THIRD_PARTY_NOTICES.md) · **English**

Contributors release the Leonida Cue Native source code under the [MIT License](LICENSE) in the repository root. Other rights holders maintain the following projects, runtimes and assets under their respective licenses.

## Included in the repository

### MinHook

- Used to observe game audio processing functions.
- Version 1.3.4. Source is in [`third_party/minhook`](third_party/minhook).
- BSD 2-Clause license. See [`third_party/minhook/LICENSE.txt`](third_party/minhook/LICENSE.txt) for the full text.
- Upstream project [TsudaKageyu/MinHook](https://github.com/TsudaKageyu/minhook).

### Google Noto Sans SC

- Default Chinese sans-serif font for custom subtitles.
- From [Google Fonts / Noto Sans SC](https://fonts.google.com/specimen/Noto+Sans+SC). The bundled file comes from [Noto CJK Sans2.004](https://github.com/notofonts/noto-cjk/releases/tag/Sans2.004).
- SIL Open Font License 1.1. See [`third_party/fonts/NotoSansSC-OFL.txt`](third_party/fonts/NotoSansSC-OFL.txt) for the full text.
- Releases include `NotoSansSC-Regular.otf` only in the mod's private directory. It is never installed in the Windows system fonts directory.

## Build or runtime dependencies

### VISE

- Provides plugin callbacks, native queries, the HUD and the Luau runtime for VODKA and LARP.
- MIT license.
- Upstream project [letilav0/VISE](https://github.com/letilav0/VISE).
- Users install the VISE SDK, runtime and license separately. This repository does not redistribute VISE binaries.

### Luau

- Provides scripting support through the VISE runtime.
- MIT license. Copyright belongs to the respective rights holders at Roblox Corporation, Lua.org and PUC-Rio.
- Upstream project [luau-lang/luau](https://github.com/luau-lang/luau).
- The VISE runtime supplies Luau. This repository does not redistribute Luau binaries.

### Windows, MSVC, Windows SDK, .NET Framework and SQLite

The local build or runtime environment provides these system components. They are excluded from the repository and mod releases. Their use is governed by the licenses of Microsoft or the respective rights holders.

## External assets and platforms

### GTAVI LocalizationPlus Translations

The song title table is built from [upstream track metadata](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/eeeb9e0643c6c5707ad23f64087957829308f126/catalog/music/resource.json) and shipped with both the installer and the manual package. The repository excludes the upstream subtitle pack.

- `resource.json` SHA-256 `4f34826290a6fea5bd9cb2d1725a5d04f9ef163d66d12bfd63edff294022ca03`
- `song-titles.tsv` SHA-256 `3cf81e22734336d9a05e814508b427ec49a1a6e7f2d0d4f15d2f1decc59bb961`

[GTAVI LocalizationPlus Translations v1.4.0](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/tag/v1.4.0) provides Simplified Chinese translations and subtitle timings. Neither the repository nor releases include the original upstream subtitle archive. Maintainers use it to generate the runtime subtitle catalog (`catalog.bin` and `catalog.version`). Both the installer and the manual package include this catalog. Players need no separate download. Community translations are shared under CC BY-SA 4.0. The license excludes third-party dialogue, transcripts, lyrics and names, which remain subject to their respective rights holders. See the upstream [`LICENSE-TRANSLATIONS.md`](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/v1.4.0/LICENSE-TRANSLATIONS.md).

### Game, launchers and user fonts

This project excludes GTA VI game files, audio, textures, game fonts and launcher files. VODKA, LARP, GTA VI and the game assets they contain belong to their respective rights holders. Noto Sans SC ships with the mod under the OFL described above. Other fonts imported by users stay in the local mod directory under their original licenses.

## Scope of the license

The MIT license applies only to source code and documentation provided by Leonida Cue contributors in this repository. It leaves the original licenses of third-party projects, game files, subtitle translations and other external assets unchanged and grants no additional rights to use them.
