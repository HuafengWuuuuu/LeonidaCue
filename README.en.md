# Leonida Cue Native

[简体中文](README.md) · **English**

Leonida Cue Native adds Simplified Chinese subtitles to pedestrian dialogue, police speech, radio shows and song lyrics in *Grand Theft Auto VI*. Choose **native subtitles, native notifications or a custom layout** for each category. Custom layouts support bilingual subtitles and scrolling lyrics.

[**Download the installer**](https://github.com/HuafengWuuuuu/LeonidaCue/releases) · [Report an issue](https://github.com/HuafengWuuuuu/LeonidaCue/issues) · [Subtitle project](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations)

![Police radio subtitles and bilingual scrolling lyrics in a daytime street scene](docs/screenshots/radio-lyrics-latest.webp)

## Subtitle categories

The four categories are filtered independently and can appear together.

| Category | How it displays |
|---|---|
| Pedestrian dialogue | Prioritizes nearby conversation groups. Overhead subtitles are available in all three display modes and share up to six slots with the regular subtitle area. |
| Police speech | Radio transmissions and other police lines are checked individually. Multiple eligible lines can appear together. |
| Radio shows | Shows one program at a time, favoring closer and clearer sources. |
| Song lyrics | Follows playback for one song. The custom layout can scroll the lyrics and preview the next line. |

![Pedestrian dialogue above the speaker with no background, alongside bilingual lyrics](docs/screenshots/overhead-subtitles-latest.webp)

## Installation

### 1. VISE prerequisite

- **Hosted launchers** (VODKA, LMB 0.8.x, and others) require **VISE 0.7.1 or later**. Version 1.0.1 or later is recommended.
  - **Tested on device** — Native subtitles, native notifications, and custom layout all work on VODKA and LMB 0.8.1.
  - **Not exhaustively tested** — Other Hosted launchers, including earlier LMB 0.6.x/0.7.x, Bogdy, and ReVictory, have yet to be individually verified.
- **Native launchers** (LMB 0.9.x, Darner Native, Hustler, CoinTosser, and others) require **VISE 1.0.0 or later**. Version 1.0.1 or later is recommended. Older VISE versions cannot recognize Native images with extended PE sections.
  - **Tested on device**
    - **Darner Native** (`v2026.12.25.01` + VISE 1.0.1) supports native subtitles, native notifications, and custom layout.
    - **LMB 0.9.1** (+ VISE 1.0.1) supports native subtitles and custom layout. An upstream compatibility limitation makes native notification mode temporarily unavailable pending an upstream update.
  - **Not exhaustively tested** — Other Native launchers, including CoinTosser, LarpSandwich Native, and Coroq / Kelvaroq, have yet to be individually verified. Please report any issues.

Both launcher types require the VISE Luau plugin. If the prerequisites are installed, skip to step 2. Otherwise, download the Windows x64 Runner Bundle from [VISE Releases](https://github.com/letilav0/VISE/releases/latest), extract it, run `Install-VISE.cmd`, then choose **Install / Update VISE** and follow the prompts to select your launcher directory.

### 2. Installer

1. Close the game and launcher. Download `LeonidaInstaller.exe` from [Releases](https://github.com/HuafengWuuuuu/LeonidaCue/releases) and run it.
2. Confirm the detected VISE directory or drag the `vise_core.dll` you use into the installer.
3. Use **Add** (新增) to import up to eight custom `.ttf` or `.ttc` fonts. Select a font in the drop-down to preview it. The panel hotkey defaults to `=` on the main keyboard. Click the key to change it.
4. Click **Install now** (立即安装) or **Update / repair** (更新 / 修复).

![Installer with VISE path, font drop-down and preview, and panel hotkey](docs/screenshots/installer-latest.webp)

**Manual installation** is also available. Download and extract `LeonidaCue-*-manual.zip` from the same release page and follow the [manual instructions](docs/manual-install.en.txt) to copy the files into the corresponding `plugins` and `scripts` folders under VISE.

## In-game settings

Press `=` or your custom hotkey to open the panel. Select a category on the left and choose its display mode at the top.

- **Content and filtering** (内容与过滤) lets you toggle subtitles and adjust quiet-sound filtering for each category, along with speaker labels or song titles. Pedestrian dialogue offers overhead subtitles with the regular subtitle area or overhead subtitles only. The custom music layout offers scrolling lyrics.
- **Appearance and layout** (外观与布局) lets you change the position, font and background of custom subtitles and switch between Chinese only and Chinese with the original text. Click **Save** (保存) when finished.
- **General** (通用) includes global controls for quiet-sound filtering, speaker labels and smooth animation for custom subtitles.

![Translucent in-game subtitle settings panel](docs/screenshots/settings-panel-latest.webp)

## Updates, removal and rollback

Close the game and launcher before running the installer. **Update / repair** keeps your settings. **Uninstall** (卸载) removes the mod and subtitle resources while keeping your settings. **Roll back backup** (回滚备份) restores the state before your last install, update or removal. Download a fresh installer from Releases when updating.

## Frequently asked questions

- **Why is native notification mode unavailable on LMB 0.9.x?** An upstream compatibility limitation between LMB 0.9.x and VISE makes native notification mode temporarily unavailable pending an upstream update. In the meantime, use **native subtitles** or **custom layout**. Native notification mode works on **Darner Native** and **Hosted launchers** such as VODKA and LMB 0.8.x.
- **Why do some sounds have no subtitles?** The audio may be missing from the catalog, may not have matched, may be below the volume threshold or may be preempted by the game's own subtitles. Move the category slider left in **Content and filtering** to lower its threshold.
- **What if the panel won't open or no subtitles appear?** Check VISE, Luau and the selected installation directory. If `vise.log` reports `Leonida Cue: overlay_draw unavailable`, check the VISE overlay settings. If the panel opens, check the catalog and mapping status. Run **Update / repair** if needed.
- **Do I need a separate subtitle download?** Both the installer and the manual package include the bilingual subtitle catalog.

Subtitle matching and display happen locally. Diagnostic capture in test mode is off by default.

## Acknowledgments

- [GTAVI LocalizationPlus Translations](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/tag/v1.4.0) supplies the v1.4.0 Simplified Chinese translations, original text and timings.
- [LeonidaSub](https://github.com/Rakanrkk/LeonidaSub) provided inspiration for features including subtitle presentation and overhead subtitles for pedestrians.
- [VISE](https://github.com/letilav0/VISE) provides the plugin runtime and drawing interfaces.
- [MinHook](https://github.com/TsudaKageyu/minhook) provides low-level support for observing game audio processing.
- [Google Noto Sans SC](https://fonts.google.com/specimen/Noto+Sans+SC) is the default subtitle font.

## Development and contributions

[Build and test guide](docs/BUILD.en.md) · [Contributing guide](CONTRIBUTING.en.md) · [Code of conduct](CODE_OF_CONDUCT.en.md) · [Reporting security issues](SECURITY.en.md)

## License

The project's source code and documentation are released under the [MIT License](LICENSE). Third-party dependencies and subtitle translations retain their respective licenses. See the [third-party notices](THIRD_PARTY_NOTICES.en.md) and [subtitle license](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/v1.4.0/LICENSE-TRANSLATIONS.md).
