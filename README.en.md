# Leonida Cue Native

[简体中文](README.md) · **English**

Leonida Cue Native adds Simplified Chinese subtitles to *Grand Theft Auto VI*. Follow street conversations, police radio traffic, radio shows and song lyrics as you explore Leonida.

The mod uses native game interfaces and internal playback data to match audio with its dialogue. Press the panel hotkey (default `=`) to choose **native subtitles, native notifications or a custom layout** separately for pedestrians, police, radio shows and lyrics.

[**Download the installer**](https://github.com/HuafengWuuuuu/LeonidaCue/releases) · [Report an issue](https://github.com/HuafengWuuuuu/LeonidaCue/issues) · [Subtitle project](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations)

![A radio track with its title and Chinese lyrics on the right](docs/screenshots/radio-lyrics-latest.webp)

## Features

- **Native subtitles** use the game's subtitle system, font and styling.
- **Native notifications** move selected categories into the notification area, leaving room for dialogue at the bottom.
- **Pedestrian dialogue** supports simultaneous speakers and prioritizes nearby conversations based on distance, volume and conversation groups.
- **Police radio** covers communications, dispatch instructions and related officer dialogue.
- **Radio shows** include hosts, news, ads, podcasts and other programming.
- **Live lyrics** follow the song line by line, even when you tune in halfway through.
- **Speaker labels** distinguish speakers by name, color and temporary number. Hide them with one click to see just the dialogue.
- **Loudness filtering** lets you set a threshold per category to reduce subtitles for faint or distant sounds.
- **Custom layouts** let you adjust position, size, alignment and background with the mouse in game.

## How the mod selects subtitles

The mod evaluates all four categories independently and can display them together.

| Category | Simultaneous entries | Selection rules |
|---|---|---|
| Pedestrian dialogue | Up to 6 | Up to 3 from the current group, plus unfinished lines from the previous group |
| Police speech | Multiple | Each qualifying transmission or line is evaluated separately, with no fixed category limit |
| Radio shows | Up to 1 | When shows overlap, closer and clearer sources take priority |
| Song lyrics | Up to 1 | The highest-priority song is selected independently and follows its original timing |

### Pedestrian dialogue

When the game identifies conversation groups, the mod favors a nearby group and shows up to three entries from it at once. Otherwise, it can show up to three independent nearby speakers.

During short pauses, the mod gives the next speaker in the group time to respond. It can switch conversations if another group is closer or the current group falls below the display threshold.

As you walk from one group to another, the mod tries to keep existing lines visible until they finish while showing the new group's dialogue. This allows up to six pedestrian entries at once.

### Radio shows and songs

The mod selects sources for shows and songs separately. Both can appear at once, even from different stations.

Pauses and instrumental breaks are blank by default. With rolling lyrics enabled, the last sung line stays visible until the next line begins or the song ends. It stays with the same content if another radio briefly gets louder. It only reselects when the content ends, stays below the display threshold or another source remains significantly closer.

For example, if one nearby radio plays the news and another plays a song, you can see both the news and the lyrics when both qualify.

![Radio dialogue and lyrics while driving, with the station in blue and musical notes marking lyrics](docs/screenshots/radio-and-lyrics.webp)

> Each subtitle counts once, even if it wraps. The number visible also depends on available subtitle or notification space, audio source state, text length and duplicate filtering.

## Installation

### Step 1. Install VISE

> Requires **VISE 0.7.1 or later**. If you already have a compatible VISE installation and the Luau plugin, skip to step 2.

1. Download `VISE-Runner-Bundle-*-windows-x64.zip` from [VISE Releases](https://github.com/letilav0/VISE/releases/latest).
2. Extract the entire archive and double-click `Install-VISE.cmd`.
3. Enter `1` to select **Install / Update VISE**.
4. Follow the prompts to select your launcher directory and finish installation.

Common launcher locations are listed below.

| Launcher | Installation directory |
|---|---|
| VODKA | Directory containing `vodka.exe` |
| LARP | The `bin` directory containing `larp.exe` |

After installation, the launcher directory should contain `vise_core.dll`, `plugins` and `profiles`, among other files and folders.

> The full VISE bundle includes the required Luau plugin.

If the hotkey does not open the panel, search `vise.log` for `Leonida Cue: overlay_draw unavailable`. This means VISE has not exposed the HUD interface needed to draw the panel, so the plugin leaves input with the game. Some modes, including `frame_gen_compat = safe` in VISE 0.9.5, disable this interface. Check the VISE overlay settings and startup log first. You can open the panel without pressing Insert first.

### Step 2. Install Leonida Cue Native

1. Close the game and launcher.
2. Download `LeonidaInstaller.exe` from [Releases](https://github.com/HuafengWuuuuu/LeonidaCue/releases/latest).
3. Double-click the installer and confirm the detected location.
4. The default hotkey is `=` on the main keyboard. To change it, click the key to the right of **Panel hotkey** (面板快捷键) and press a key or combination such as `F11`, `Ctrl+F11` or `Alt+M`. Press Esc to cancel or click **Restore default** (恢复默认) to reset it to `=`.
5. Click **Install** (安装) or **Update or repair** (更新或修复) to save. Check the hotkey in the completion message.

The installer locates VISE using `vise_core.dll`. You can also click **Select EXE** (选择 EXE) to select this file or drag it into the installer.

The installer uses `vise_core.dll` to find the directory and does not check the VISE version. You can continue if it warns about a missing or mismatched Luau plugin or game configuration. Check these components before launching the game or subtitles and the settings panel may be unavailable. If you have multiple VISE installations, select the one used to launch the game.

Click **Check for updates** (检查更新) in the upper right to check stable releases on GitHub. Once you confirm the download, the installer verifies the file size and SHA-256, updates itself in place and restarts automatically. Confirm the VISE directory again and click **Update or repair** to finish updating the mod. Local installation and rollback work offline.

### Manual installation

If the installer won't run, download the manual package from Releases. After extraction, read [manual-install.en.txt](docs/manual-install.en.txt) in the archive root for subtitle catalog locations, hotkeys and custom font instructions.

1. Close the game and launcher.
2. Extract `LeonidaCue-*-manual.zip`.
3. Copy `plugins/LeonidaAudioBridge.asi`, `plugins/LeonidaCue` and `scripts/diagnostic.luau` into the corresponding `plugins` and `scripts` folders under VISE.
4. Verify that `plugins/LeonidaCue` contains `catalog.bin`, `catalog.version`, `song-titles.tsv` and `fonts/NotoSansSC-Regular.otf`.
5. Restart the game and press `=` or your configured hotkey to check the subtitle panel.

Back up the existing mod files before a manual upgrade. Keep your existing `LeonidaCue.ini`, `Display.ini`, `Levels.ini` and `fonts/Custom1.ttf` through `Custom8.ttf` when copying the new files to preserve your settings. Place both catalog files, `catalog.bin` and its matching `catalog.version`, in `plugins/LeonidaCue/` under the directory containing `vise_core.dll`.

### Step 3. Start the game

In game, press `=` to open subtitle settings. Version 0.8.55 changes the previous default from F11 to `=`. If you set a custom hotkey, use that instead.

The release package includes prepared subtitle text, timings and song titles. They're ready to use after installation.

## In-game settings

Press the hotkey once to open or close the panel. Use the mouse to adjust settings. For combinations, hold the modifiers before pressing the main key. Updates preserve custom bindings.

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
| Custom | Adjustable position, maximum width, font size, alignment and background intensity, with colored speaker labels and white text | Keep lyrics in one place or give each category its own area |

For example, put both shows and lyrics in the native notification area on the right to leave room for dialogue at the bottom.

![Layout editor with alignment, size, font and color previews](docs/screenshots/layout-editor-latest.webp)

In custom mode, drag subtitles to move them and drag the selection corners to resize the text. You can undo and redo edits. During playback, the mod tries to separate overlapping custom subtitles vertically without changing saved positions.

In Custom mode, drag either side of the preview to change how long lines wrap. Drag inside to move, or drag a corner to scale the text. Horizontal center keeps the current vertical position. Dragging an edge disables Auto width. Turn it back on to size to the content. Each category saves its own relative width, from a 48 px handle area up to the visible view.

### Song titles

In the **Music** (音乐) row, toggle **Song title** (歌名) separately. It is on by default. The title follows the current lyrics. Line changes and instrumental breaks within a song do not reinsert the previous song's title. Disabling music subtitles also hides titles.

Native notifications and custom subtitles put the title on its own first line with lyrics below. Native subtitles use the title as the speaker label before the lyrics. If no reliable title is available, only lyrics appear. Both packages include the same title table generated from the [upstream track list](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/d671aac3bab43d956263611add5200e161d666d8/catalog/music/resource.json). Lyrics still work if the table is missing.

### Fonts

In **Settings → Edit subtitle layout**, choose a category and switch to **Custom** to preview font, weight, text color and outline. Each category has its own settings. **Apply style to all** (样式应用到全部) copies only these four properties, keeping each category's position, size and mode. Available weights are 400, 500, 600 (default), 700 and 800. The mod adjusts stroke thickness for single-weight fonts and migrates existing settings automatically. Outline thickness is continuously adjustable. Click **Save layout** or exit the editor to save, or click **Cancel** (取消) to discard changes. Both native modes use the game font.

Custom subtitles default to the bundled Noto Sans SC.

You can import up to eight TTF or TTC fonts. Click **Import fonts** (导入字体) in the installer, select local files and install or update. Fonts stay in `plugins/LeonidaCue/fonts` under the current VISE directory without being installed system-wide. Only imported fonts appear as additional choices in the editor. Importing the same file repeatedly keeps one copy. Uninstalling preserves imported fonts.

### Speaker labels

Click **Speaker** (说话人) next to pedestrians, police or radio to toggle labels for that category. **Global speaker labels** (全局说话人) at the bottom toggles them together. Settings save automatically and apply across all three modes.

Turning labels off hides pedestrian numbers, police designations and station names added by the mod while keeping the dialogue. Lyrics and the game's own subtitles are unaffected.

Custom layouts have separate text and background opacity. Toggle Chinese and original text in each category. Missing, duplicate or incompatible original text falls back to Chinese. Rolling lyrics keep the current and next lines and the optional title visible during instrumental gaps. At each change, the upcoming line moves up and the old one fades out. The title stays separate and both languages move together. The last line stays until the song ends. Stopping, tuning away or changing songs clears the old lyrics. The next line uses its own relative size and opacity for both languages. Custom lyrics omit musical notes and keep the title toggle independent.

### Filtering quiet sounds

- **Drag left for more subtitles.** Try moving the pedestrian slider left if you keep missing quiet dialogue.
- **Drag right for fewer subtitles.** Move a slider right if distant sounds clutter the screen.

Release to save. Select a row and click **Reset category** (重置本类) to restore its default position. The middle label shows whether a sound falls below your setting (声音太小) or reaches it (音量达标). A subtitle still needs a matching line. **No reading** (未测到音量) means there is no volume data yet. **Silent** (当前静音) means the game reported silence.

**Filter quiet sounds** (轻声过滤) controls all four filters. Click **Partially enabled** (部分开启) to enable all four. Rows marked **Unfiltered** (过滤已关) remember their slider position until filtering resumes. Each row's **Subtitles** (字幕) switch controls its visibility separately.

When source distance is available, the mod also adjusts display criteria dynamically based on that distance.

Filtering uses internal game volume data. Changing Windows volume has no effect on it.

## Updates, removal and rollback

Close the game and launcher, run the latest `LeonidaInstaller.exe` and select the installation location. Existing users can click **Update or repair** directly to keep personal settings.

| Action | Effect |
|---|---|
| Update or repair | Updates the mod and checks for and repairs missing or damaged resources |
| Uninstall (卸载) | Removes the mod, subtitle resources and mapping tables while keeping personal settings and diagnostic data |
| Roll back (回滚) | Restores the state before the last installation, update or removal |

The installer keeps rollback backups in `.leonida-install` under the launcher directory.

## How it works

Leonida Cue Native combines VISE interfaces with internal game audio data to identify what is playing and track playback progress.

The installer writes a prebuilt mapping table for the supported game version to the VISE directory. The mod uses it directly when the game starts.

During gameplay, the mod selects lines based on playback position, volume and spatial information. It displays them using native subtitles, native notifications or a custom interface according to each category's settings.

Matching and display run locally. Releases include the prebuilt mapping table, song titles and default font. Other fonts are imported through the installer and stored in the mod's private directory.

## Frequently asked questions

### Why do some sounds have no subtitles?

The catalog may lack the audio, the mod may be unable to match it accurately, the volume may be below the threshold or the game's own subtitles may take priority.

### Why do I only see some of the people speaking nearby?

The mod favors nearby conversation groups to keep unrelated conversations from filling the screen. Try dragging the pedestrian slider slightly to the left.

### Why do I sometimes see subtitles for sounds I can barely hear?

Internal source volume can differ from what you hear. Vehicles, explosions or other ambient sounds can mask dialogue. Adjust the loudness threshold to taste.

### What if the installer cannot find my launcher?

Select the VISE directory containing `vise_core.dll` or drag `vise_core.dll` into the installer. It will use the VISE files to locate the installation.

If detection still fails, check that VISE and the Luau plugin are fully installed.

### What if no subtitles appear in game?

1. Press `=` or your custom hotkey to check that the panel opens.
2. Check the status of subtitle resources and the mapping table.
3. Verify that the game version and required plugins meet the requirements.
4. Close the game, rerun the installer and choose **Update or repair**.

### Do I need to download the subtitle catalog separately?

No. The upstream subtitle project supplies the text and timings. Both the installer and the manual package include `catalog.bin` with subtitle text, timings and audio mappings, plus its matching `catalog.version`.

## Privacy and data

Subtitle matching and display run locally.

Test mode is off by default. During normal use the mod runs subtitle features. Test mode separately controls diagnostic collection.

## Acknowledgments

Special thanks to the following projects and everyone who contributed to the Chinese localization and development.

- [GTAVI LocalizationPlus Translations](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations) provides Simplified Chinese translations and subtitle timings.
- [VISE](https://github.com/letilav0/VISE) provides the plugin runtime, native game interfaces and UI drawing support.
- [MinHook](https://github.com/TsudaKageyu/minhook) provides low-level support for observing internal game audio processing.
- [Google Noto Sans SC](https://fonts.google.com/specimen/Noto+Sans+SC) supplies the default subtitle font.

The upstream project maintains the subtitle catalog. This project excludes game assets. Both the installer and manual package ship with prebuilt audio mappings tied to the supported version.

## Development and contributions

Issue reports, feature suggestions and code contributions are welcome.

- [Build and test guide](docs/BUILD.en.md)
- [Contributing guide](CONTRIBUTING.en.md)
- [Code of conduct](CODE_OF_CONDUCT.en.md)
- [Reporting security issues](SECURITY.en.md)

## License

The project's source code and documentation are released under the [MIT License](LICENSE).

Third-party dependencies, translations, game files and launchers retain their respective licenses. See the [third-party notices](THIRD_PARTY_NOTICES.en.md) and [subtitle license](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/main/LICENSE-TRANSLATIONS.md).
