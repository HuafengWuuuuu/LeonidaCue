# Leonida Cue Native

[简体中文](README.md) · **English**

Leonida Cue Native adds Simplified Chinese subtitles to *Grand Theft Auto VI*. Follow street conversations, police radio traffic, radio shows and song lyrics as you explore Leonida.

Press `=` to choose **native subtitles, native notifications or a custom layout** for each category. Custom layouts also support bilingual subtitles and rolling lyrics.

[**Download the installer**](https://github.com/HuafengWuuuuu/LeonidaCue/releases) · [Report an issue](https://github.com/HuafengWuuuuu/LeonidaCue/issues) · [Subtitle project](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations)

![A radio track with its title and Chinese lyrics on the right](docs/screenshots/radio-lyrics-latest.webp)

## How the mod selects subtitles

The mod evaluates all four categories independently and can display them together.

| Category | Simultaneous entries | Selection rules |
|---|---|---|
| Pedestrian dialogue | Up to 6 | Up to 3 from the current group, plus unfinished lines from the previous group |
| Police speech | Multiple | Each qualifying transmission or line is evaluated separately, with no fixed category limit |
| Radio shows | Up to 1 | When shows overlap, closer and clearer sources take priority |
| Lyrics | One song | Follow playback, with an optional preview of the next line |

### Pedestrian dialogue

The mod favors a nearby conversation and waits through brief pauses for a reply. If groups are unknown, it can show up to three speakers at once. When you approach another group, lines already on screen can finish.

### Radio shows and songs

Radio shows and songs use separate sources, so you can see news from one station and lyrics from another. A brief volume change will not switch sources. Selection changes when playback ends, the sound stays too quiet or another source remains much closer.

![Radio dialogue and lyrics while driving, with the station in blue and musical notes marking lyrics](docs/screenshots/radio-and-lyrics.webp)

> Each subtitle counts once, even if it wraps. The number visible also depends on available subtitle or notification space, audio source state, text length and duplicate filtering.

## Installation

### Step 1. Install VISE

> Requires **VISE 0.7.1 or later**. If you already have a compatible VISE installation and the Luau plugin, skip to step 2.

1. Download `VISE-Runner-Bundle-*-windows-x64.zip` from [VISE Releases](https://github.com/letilav0/VISE/releases/latest).
2. Extract the entire archive and double-click `Install-VISE.cmd`.
3. Enter `1` to select **Install / Update VISE**.
4. Follow the prompts to select your launcher directory and finish installation.

The bundle includes Luau. For VODKA select the folder with `vodka.exe`. For LARP select the `bin` folder with `larp.exe`. Check for `vise_core.dll`, `plugins` and `profiles` after installation.

If the hotkey does not open the panel, search `vise.log` for `Leonida Cue: overlay_draw unavailable`. This means VISE has not exposed the HUD interface needed to draw the panel, so the plugin leaves input with the game. Some modes, including `frame_gen_compat = safe` in VISE 0.9.5, disable this interface. Check the VISE overlay settings and startup log first. You can open the panel without pressing Insert first.

### Step 2. Install Leonida Cue Native

1. Close the game and launcher.
2. Download `LeonidaInstaller.exe` from [Releases](https://github.com/HuafengWuuuuu/LeonidaCue/releases/latest).
3. Double-click the installer and confirm the detected location.
4. The default hotkey is `=` on the main keyboard. To change it, click the key to the right of **Panel hotkey** (面板快捷键) and press a key or combination such as `F11`, `Ctrl+F11` or `Alt+M`. Press Esc to cancel or click **Restore default** (恢复默认) to reset it to `=`.
5. Click **Install** (安装) or **Update or repair** (更新或修复) to save. Check the hotkey in the completion message.

The installer locates VISE using `vise_core.dll`. You can also drag that file into the window. Check the selected installation, VISE version, Luau plugin and game profile before starting.

### Manual installation

If the installer won't run, download the manual package from Releases. After extraction, read [manual-install.en.txt](docs/manual-install.en.txt) in the archive root for subtitle catalog locations, hotkeys and custom font instructions.

1. Close the game and launcher.
2. Extract `LeonidaCue-*-manual.zip`.
3. Copy `plugins/LeonidaAudioBridge.asi`, `plugins/LeonidaCue` and `scripts/diagnostic.luau` into the corresponding `plugins` and `scripts` folders under VISE.
4. Verify that `plugins/LeonidaCue` contains `catalog.bin`, `catalog.version`, `song-titles.tsv` and `fonts/NotoSansSC-Regular.otf`.

Back up the mod before upgrading manually. Keep `LeonidaCue.ini`, `Display.ini`, `Levels.ini` and `fonts/Custom1.ttf` through `Custom8.ttf`. Replace `catalog.bin` and `catalog.version` together.

## In-game settings

Press `=` on the main keyboard or your chosen hotkey to toggle the panel. For a shortcut combination, hold the modifiers first.

If the subtitle panel says it has released the mouse in LMB, close the launcher settings and check that camera movement has returned. You can also close the panel with its hotkey. When switching pages, release the mouse button before clicking a control on the new page.

![Settings panel with separate thresholds and visibility switches for all four categories](docs/screenshots/settings-panel-latest.webp)

### Display modes

1. Click **Edit subtitle layout** (编辑字幕布局) and choose a category.
2. Choose **Native subtitles** (原生字幕), **Native notifications** (原生通知) or **Custom** (自定义) independently for each category.
3. Click **Save layout** (保存布局).

| Mode | Appearance | When to use it |
|---|---|---|
| Native subtitles | The game's subtitle style and position | Match pedestrian dialogue to the original subtitles |
| Native notifications | The game's notification area and default notification colors | Separate police or radio traffic from dialogue |
| Custom | Adjust position, width, size, color and background | Separate areas, bilingual subtitles or rolling lyrics |

![Layout editor with alignment, size, font and color previews](docs/screenshots/layout-editor-latest.webp)

### Custom subtitles

- **Bilingual subtitles** work only in **Custom** mode. For pedestrian dialogue, police radio, radio shows or lyrics, switch **Chinese only** (仅中文) to **Chinese and original** (中文与原文) and save. Each category is independent. The original appears below the Chinese line. Both native modes show Chinese only.
- **Original text** is not bundled. If you have a matching `originals.bin`, place it beside `catalog.bin` in `plugins/LeonidaCue/`. Missing, mismatched or identical text leaves only the Chinese line.
- **Position and width** — Drag inside the preview to move it, a corner to resize text or a side to adjust wrapping. Turn **Auto width** back on to fit the text. **Horizontal center** preserves the height.
- **Style** — Adjust text opacity separately from background intensity. Undo and redo are available. During playback, overlapping subtitles can move apart without changing saved positions.

### Song titles and rolling lyrics

- **Song title** (歌名) is on by default under **Music** (音乐). Native subtitles use the title as the speaker label. Notifications and custom subtitles show it above the lyrics. Lyrics still appear if the title is missing.
- **Rolling lyrics** (滚动歌词) are optional in the custom music layout and off by default. The current line, next line and optional title stay visible during gaps. The next line slides up as the previous one fades. Adjust the next line’s size and opacity separately. Both languages scroll together. The final line can stay until the song ends. Stopping playback, changing tracks or tuning away clears it.

### Fonts

The default font is Noto Sans SC. Preview the font, weight, text color and outline for each category. **Apply style to all** (样式应用到全部) copies only these four settings, preserving each category’s position, size and display mode.

Use **Import fonts** (导入字体) in the installer to select up to eight TTF or TTC fonts, then install or update. Fonts stay in `plugins/LeonidaCue/fonts` and survive uninstallation.

### Speaker labels

Click **Speaker** (说话人) next to pedestrians, police or radio to toggle labels for that category. **Global speaker labels** (全局说话人) at the bottom toggles them together. Settings save automatically and apply across all three modes.

Turning labels off hides pedestrian numbers, police designations and station names added by the mod while keeping the dialogue. Lyrics and the game's own subtitles are unaffected.

### Filtering quiet sounds

- **Drag left for more subtitles.** Try moving the pedestrian slider left if you keep missing quiet dialogue.
- **Drag right for fewer subtitles.** Move a slider right if distant sounds clutter the screen.

Release to save. Select a row and click **Reset category** (重置本类) to restore its default position. The middle label shows whether a sound falls below your setting (声音太小) or reaches it (音量达标). A subtitle still needs a matching line. **No reading** (未测到音量) means there is no volume data yet. **Silent** (当前静音) means the game reported silence.

**Filter quiet sounds** (轻声过滤) controls all four filters. Click **Partially enabled** (部分开启) to enable all four. Rows marked **Unfiltered** (过滤已关) remember their slider position until filtering resumes. Each row's **Subtitles** (字幕) switch controls its visibility separately.

When source distance is available, the mod also adjusts display criteria dynamically based on that distance.

Filtering uses internal game volume data. Changing Windows volume has no effect on it.

## Updates, removal and rollback

Close the game and launcher. Click **Check for updates** (检查更新) and confirm the download. The installer verifies the size and SHA-256, then restarts. Select your VISE directory and click **Update or repair** (更新或修复). Local installation and rollback also work offline.

| Action | Effect |
|---|---|
| Update or repair | Update the mod and restore missing or damaged resources while keeping your settings |
| Uninstall (卸载) | Removes the mod, subtitle resources and mapping tables while keeping personal settings and diagnostic data |
| Roll back (回滚) | Restores the state before the last installation, update or removal |

The installer keeps rollback backups in `.leonida-install` under the launcher directory.

## How it works

The mod reads audio and playback progress through VISE, looks up lines in the bundled catalog and uses volume and distance to decide which ones to show.

## Frequently asked questions

### Why do some sounds have no subtitles?

The catalog may lack the audio, the mod may be unable to match it accurately, the volume may be below the threshold or the game's own subtitles may take priority.

### Why do I only see some of the people speaking nearby?

The mod favors nearby conversation groups to keep unrelated conversations from filling the screen. Try dragging the pedestrian slider slightly to the left.

### Why do I sometimes see subtitles for sounds I can barely hear?

Internal source volume can differ from what you hear. Vehicles, explosions or other ambient sounds can mask dialogue. Adjust the loudness threshold to taste.

### What if no subtitles appear in game?

1. Press `=` or your custom hotkey to check that the panel opens.
2. Check the status of subtitle resources and the mapping table.
3. Verify that the game version and required plugins meet the requirements.
4. Close the game, rerun the installer and choose **Update or repair**.

### Do I need a separate download?

Both packages include Simplified Chinese. Bilingual subtitles also require a matching local original-text catalog.

## Privacy and data

Subtitles are matched and displayed locally. Test mode controls diagnostic capture and is off by default.

## Acknowledgments

Special thanks to the following projects and everyone who contributed to the Chinese localization and development.

- [GTAVI LocalizationPlus Translations](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/tag/v1.3.0) provides the v1.3.0 translations, timings and track metadata.
- [VISE](https://github.com/letilav0/VISE) provides the plugin runtime, native game interfaces and UI drawing support.
- [MinHook](https://github.com/TsudaKageyu/minhook) provides low-level support for observing internal game audio processing.
- [Google Noto Sans SC](https://fonts.google.com/specimen/Noto+Sans+SC) supplies the default subtitle font.

## Development and contributions

Issue reports, feature suggestions and code contributions are welcome.

- [Build and test guide](docs/BUILD.en.md)
- [Contributing guide](CONTRIBUTING.en.md)
- [Code of conduct](CODE_OF_CONDUCT.en.md)
- [Reporting security issues](SECURITY.en.md)

## License

The project's source code and documentation are released under the [MIT License](LICENSE).

Third-party dependencies, translations, game files and launchers retain their respective licenses. See the [third-party notices](THIRD_PARTY_NOTICES.en.md) and [subtitle license](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/v1.3.0/LICENSE-TRANSLATIONS.md).
