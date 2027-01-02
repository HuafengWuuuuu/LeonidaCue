#include "presets.hpp"

#include <cassert>
#include <cstdlib>
#include <fstream>
#include <iostream>

#pragma comment(lib, "gdi32.lib")

using namespace caption;
using namespace caption::presets;

namespace {

void officialPresets() {
    constexpr std::array counts{2u, 2u, 2u, 4u};
    constexpr std::array coordinates{
        std::array{50, 8, int(VISE_TEXT_ALIGN_CENTER)},
        std::array{6, 50, int(VISE_TEXT_ALIGN_LEFT)},
        std::array{50, 86, int(VISE_TEXT_ALIGN_CENTER)},
        std::array{94, 50, int(VISE_TEXT_ALIGN_RIGHT)}
    };
    const std::array expectedNames{
        std::vector<std::wstring>{L"警频顶栏双语", L"清晰原声通知"},
        std::vector<std::wstring>{L"沉浸头顶字幕", L"经典底部对话"},
        std::vector<std::wstring>{L"电台双语字幕", L"极简原生电台"},
        std::vector<std::wstring>{L"兜风 3D 沉浸", L"右侧滚动歌词", L"极简原生歌词", L"天际全景屏"}
    };
    for (int kind = 0; kind < 4; ++kind) {
        const auto official = builtins(kind);
        assert(official.size() == counts[kind]);
        const auto& primary = official.front().anchor;
        assert((std::array{primary.x, primary.y, primary.align} == coordinates[kind]));
        assert(primary.custom && !primary.notification && primary.language == Dual);
        for (size_t i = 0; i < official.size(); ++i) {
            const auto& p = official[i];
            assert(p.name == expectedNames[kind][i] && p.builtin);
            assert(p.anchor.backdrop == 0 && p.anchor.lyrics3dStyle.backdrop == 0);
            assert(p.speaker);
            if (kind == 3) assert(p.showTitle == 1 && p.showNotes == 3);
        }
    }
    const auto notice = builtins(0)[1].anchor;
    assert(!notice.custom && notice.notification && notice.language == Dual);
    const auto npc = builtins(1);
    assert(npc[0].anchor.overhead == 1 && npc[0].anchor.overheadDistance == 15);
    assert(!npc[1].anchor.custom && !npc[1].anchor.notification);
    assert(npc[1].anchor.overhead == 0 && npc[1].anchor.language == Chinese);
    const auto radio = builtins(2)[1].anchor;
    assert(!radio.custom && !radio.notification && radio.language == Chinese);
    const auto music = builtins(3);
    auto config = lyrics3d::Config{};
    config.enabled = true;
    assert(music[0].anchor.lyrics3d == config);
    assert(music[0].anchor.lyrics3dStyle == Anchor::Lyrics3DStyle{});
    assert(music[0].anchor.rolling);
    auto rolling = music[0].anchor;
    rolling.lyrics3d.enabled = false;
    assert(music[1].anchor == rolling);
    const auto& native = music[2].anchor;
    assert(!native.custom && !native.notification && native.language == Chinese && !native.lyrics3d.enabled);
    const auto& yu7 = music[3].anchor;
    assert(yu7.lyrics3d.enabled && yu7.lyrics3d.visualStyle == lyrics3d::StyleYU7Skyscreen &&
           yu7.lyrics3d.vehicleOnly && !yu7.lyrics3d.carRadioOnly && yu7.lyrics3d.yu7Theme == lyrics3d::Yu7ThemeAuto);
    assert(yu7.lyrics2DStyle() == Lyrics2DStyle::Panorama2D);
    assert(yu7.lyrics3d.panoramaScale == 100 && yu7.lyrics3dStyle.scale == 100);
    assert(builtins(-1).empty() && builtins(4).empty());
}

void summaries() {
    auto npc = builtins(1)[0];
    assert(summarize(1, npc) == L"头顶+原栏 · 自定义 · 双语");
    npc.anchor.overhead = 2;
    npc.anchor.language = Original;
    npc.anchor.backdrop = 73;
    assert(summarize(1, npc) == L"仅头顶 · 自定义 · 仅原文 · 背景 73%");
    npc.anchor.mode(0);
    npc.anchor.overhead = 0;
    npc.anchor.language = Chinese;
    assert(summarize(1, npc) == L"原生字幕 · 仅中文");
    const auto police = builtins(0)[1];
    assert(summarize(0, police) == L"原生通知 · 双语");

    auto music = builtins(3)[0];
    assert(summarize(3, music) == L"3D 悬浮 · 固定世界 · 双语 · 其余回退自定义");
    music.anchor.lyrics3d.facingMode = lyrics3d::FacingEntity;
    music.anchor.lyrics3dStyle.language = Chinese;
    music.anchor.lyrics3d.fallbackOutsideCar = false;
    assert(summarize(3, music) == L"3D 悬浮 · 面向角色 · 仅中文");
    music.anchor.lyrics3d.facingMode = lyrics3d::FacingCamera;
    music.anchor.lyrics3dStyle.language = Original;
    music.anchor.lyrics3d.fallbackOutsideCar = true;
    music.anchor.lyrics3DAudioScope = MusicAudioScope::All;
    assert(summarize(3, music) == L"3D 悬浮 · 面向镜头 · 仅原文");
    music.anchor.lyrics3d.enabled = false;
    assert(summarize(3, music) == L"自定义 · 双语 · 滚动下一句");
    music.anchor.rolling = false;
    assert(summarize(3, music) == L"自定义 · 双语");
    auto yu7 = builtins(3)[3];
    assert(summarize(3, yu7) == L"天际全景屏 · 每曲随机色 · 双语");
    yu7.anchor.lyrics3d.yu7Theme = lyrics3d::Yu7ThemeViolet;
    yu7.anchor.lyrics3d.vehicleOnly = false;
    yu7.anchor.lyrics3d.fallbackOutsideCar = false;
    assert(summarize(3, yu7) == L"天际全景屏 · 电光紫 · 双语");
}

void editing() {
    PresetStore store;
    assert(store.nextAutoName(0) == L"我的警频预设 1");
    assert(store.nextAutoName(1) == L"我的路人预设 1");
    assert(store.nextAutoName(2) == L"我的电台预设 1");
    const auto music = builtins(3)[0];
    assert(store.add(3, music) && store.add(3, music));
    assert(store.user[3][0].name == L"我的音乐预设 1");
    assert(store.user[3][1].name == L"我的音乐预设 2");
    assert(!store.user[3][0].builtin && sameSettings(3, music, store.user[3][0]));
    assert(store.remove(3, 0));
    assert(store.nextAutoName(3) == L"我的音乐预设 1");
    assert(store.add(3, music) && store.user[3][1].name == L"我的音乐预设 1");
    for (size_t i = 2; i < PresetStore::maxUserPresets; ++i) assert(store.add(3, music));
    assert(!store.add(3, music, L"第九个"));
    assert(store.user[3].size() == PresetStore::maxUserPresets);

    auto replacement = builtins(3)[1];
    replacement.showNotes = 2;
    assert(!sameSettings(3, replacement, music));
    assert(store.overwrite(3, 1, replacement));
    const auto& overwritten = store.user[3][1];
    assert(overwritten.name == L"我的音乐预设 1" && !overwritten.builtin);
    assert(sameSettings(3, replacement, overwritten) && replacement != overwritten);
    auto changed = overwritten;
    changed.speaker = !changed.speaker;
    assert(sameSettings(3, changed, overwritten));
    for (int kind = 0; kind < 3; ++kind) assert(!sameSettings(kind, changed, overwritten));
    changed = overwritten;
    changed.showTitle = 2;
    assert(!sameSettings(3, changed, overwritten) && sameSettings(0, changed, overwritten));
    changed = overwritten;
    changed.showNotes = 0;
    assert(!sameSettings(3, changed, overwritten));
    changed = overwritten;
    changed.anchor.originalStyle.scale++;
    assert(!sameSettings(3, changed, overwritten));
    assert(!store.add(-1, music) && !store.overwrite(4, 0, music) && !store.remove(3, 8));
    assert(!store.overwrite(0, 0, music) && store.nextAutoName(4).empty());
}

void tunePlacement(lyrics3d::Config& cfg) {
    cfg.avoidEntityOverlap = false;
    cfg.maxVisibleLines = 6;
    cfg.maxVisibleDistanceM = 173;
    cfg.farFadeStartPct = 91;
    cfg.nearReceiverDistanceM = 8.6f;
    cfg.allowExternalRadioOutsideCar = true;
    cfg.groundClearanceM = 3.4f;
    cfg.minLineSpacingM = 2.9f;
    cfg.stayOnScreen = true;
    cfg.transitionStyle = lyrics3d::TransitionDrift;
    cfg.centerAvoidRatioPct = 0;
    cfg.speedFilterMs = 623;
    cfg.speedDeadzoneTenths = 2.7f;
}

void expectPlacementDefaults(const lyrics3d::Config& cfg) {
    assert(cfg.avoidEntityOverlap && cfg.maxVisibleLines==3 && cfg.maxVisibleDistanceM==120 &&
           cfg.farFadeStartPct==75 && cfg.nearReceiverDistanceM==5 && !cfg.allowExternalRadioOutsideCar);
    assert(cfg.groundClearanceM==2 && cfg.minLineSpacingM==1.2f && !cfg.stayOnScreen &&
           cfg.transitionStyle==lyrics3d::TransitionFade);
    assert(cfg.centerAvoidRatioPct==25 && cfg.speedFilterMs==250 && cfg.speedDeadzoneMps()==0.14f);
}

void roundTrip(const std::filesystem::path& file) {
    PresetStore source;
    auto music = builtins(3)[0];
    auto& anchor = music.anchor;
    anchor.mode(1);
    anchor.x = 58;
    anchor.y = 48;
    anchor.scale = 135;
    anchor.align = VISE_TEXT_ALIGN_LEFT;
    anchor.backdrop = 42;
    anchor.widthBP = 4512;
    anchor.xFine = -29;
    anchor.opacity = 74;
    anchor.language = Original;
    anchor.type.slot = 4;
    anchor.type.weight = 700;
    anchor.type.ink = 3;
    anchor.type.outline = 4.2f;
    anchor.type.customInkRgb=0x123456;
    anchor.type.outlineRgb=0x115599;
    anchor.type.shadowOpacity=48;anchor.type.shadowX=-3;anchor.type.shadowY=7;
    anchor.type.glowStrength=62;anchor.type.glowRadius=9;anchor.type.glowRgb=0xaabbcc;
    anchor.type.glowNightOnly=true;anchor.type.lineSpacing=1.37f;
    anchor.musicAudioScope=MusicAudioScope::HeadphonesOnly;
    anchor.lyrics3DAudioScope=MusicAudioScope::All;
    anchor.background={0x492634,9,5,true};
    anchor.paragraphGap=8;anchor.wrapLimit=712;anchor.overlapGap=12;anchor.speakerRgb=0xfeedaa;
    anchor.motion={137,223,286,41,592};anchor.tailMs=410;anchor.nativePreviewMs=5620;
    anchor.nextScale = 124;
    anchor.nextOpacity = 38;
    anchor.lyrics2DRevealMode=lyrics::LyricRevealMode::Word;
    anchor.lyrics2DAllowEstimatedFallback=false;
    anchor.rollingPrevLines=4;anchor.rollingNextLines=0;
    anchor.rollingEasing=lyrics::RollingEasing::Spring;
    anchor.lyrics2DTriState.waiting={0x425678,.31f,.875f,-80,3.f,.25f,.34f,2.3f};
    anchor.lyrics2DTriState.active={0xabc123,.91f,1.135f,90,6.f,.82f,.13f,.5f};
    anchor.lyrics2DTriState.passed={0x6b88de,.73f,1.01f,20,-4.f,.05f,.25f,1.1f};
    anchor.primaryTrack = PrimaryTrack::ChineseFirst;
    anchor.lyricOffsetMs = -1960;
    anchor.filterStaffLines = anchor.fallbackNextWhenNoTranslation = true;
    anchor.originalStyle = {121, 72, 500, 5, 1.7f};
    anchor.titleStyle = {119, 86, 800, 1, 3.5f};
    anchor.titleStyle.customInkRgb=0x228899;
    anchor.lyrics3d = {.enabled = true, .carRadioOnly = false, .fallbackOutsideCar = false,
        .initSpeedPct = 174, .speedDecay = 1.2f, .fadeInSec = .67f, .fadeOutSec = 1.23f,
        .baseDistanceM = 47.f, .speedExtraDistanceM = 18.f, .speedMaxRefMps = 56.7f, .spreadDeg = 62.f,
        .yawTiltDeg = 57.f, .maxPitchDeg = 38.f, .maxYawFollowDeg = 123.f, .rollRandomDeg = 21.f,
        .heightRandomM = 9.4f, .baseHeightOffsetM = -3.7f, .distanceRandomPct = 52,
        .aboveGround = false, .followPosition = true, .followView = true, .facingMode = lyrics3d::FacingEntity,
        .backsideMode = lyrics3d::BacksideHide, .vehicleOnly = true,
        .cinematicMode = lyrics3d::CinematicFallback2D, .cinematicCutFade = false, .styleId = Lyrics3DStyleId::Luminous3D};
    tunePlacement(anchor.lyrics3d);
    static_cast<lyrics3d::PanoramaConfig&>(anchor.lyrics3d) = {
        lyrics3d::Yu7ThemeAmber, false, false, false, 6, 130, 120, 42, 24, 115, 400};
    anchor.usePanorama(true);
    auto& style = anchor.lyrics3dStyle;
    style = {Typeface{.slot = 8, .weight = 500, .ink = 6, .outline = 2.1f},
             372, 33, 56, VISE_TEXT_ALIGN_RIGHT, Original, true, true};
    style.originalStyle = {136, 61, 400, 4, 3.4f};
    style.background={0x0d081e,12,8,false};
    style.paragraphGap=6;
    style.primaryTrack = PrimaryTrack::ChineseFirst;
    style.revealMode=lyrics::LyricRevealMode::Word;
    style.allowEstimatedFallback=false;
    style.wordPresentation=Lyrics3DWordPresentation::Spatial;
    style.maxWordSlots=28;
    style.triState.active.glowStrength=.84f;
    style.triState.waiting.colorRgb=0x556677;
    style.triState.passed.opacity=.46f;
    music.showTitle = 2;
    music.showNotes = 0;
    assert(source.add(3, music, L"夜间兜风 \"Mix\""));
    auto npc = builtins(1)[0];
    npc.anchor.overhead = 2;
    npc.anchor.overheadDistance = 37;
    npc.anchor.overheadScale = 172;
    npc.anchor.npcTotalLimit=8;npc.anchor.npcGroupLimit=5;npc.anchor.overheadSlots=7;
    npc.anchor.overheadZ=1.7f;npc.anchor.overheadBackdrop=63;
    npc.anchor.overheadShrinkStart=12;npc.anchor.overheadShrinkEnd=31;
    npc.anchor.overheadFadeStart=70;npc.anchor.overheadFadeEnd=94;
    npc.speaker = false;
    assert(source.add(1, npc, L"头顶\r\n步行"));
    assert(source.user[1][0].name == L"头顶  步行");
    const std::wstring withEmoji = std::wstring(31, L'夜') + L"\U0001F319";
    assert(source.add(2, builtins(2)[0], withEmoji + L"尾"));
    assert(source.user[2][0].name == withEmoji);
    assert(source.add(0, builtins(0)[0], L" \t\n"));
    assert(source.user[0][0].name == L"我的警频预设 1");
    assert(source.save(file));
    {
        std::ifstream input(file, std::ios::binary);
        assert(input.get() == 0xff && input.get() == 0xfe);
        assert(input.get() == '[' && input.get() == 0);
    }
    const auto field = [&](const wchar_t* key) {
        return GetPrivateProfileIntW(L"Preset.Music.1", key, 999, file.c_str());
    };
    assert(field(L"PanoramaTheme") == lyrics3d::Yu7ThemeAmber && field(L"L3D_YU7Theme") == 999);
    assert(field(L"PanoramaScale") == 400 && field(L"L3D_Scale") == 372 &&
           field(L"L3D_SpeedMaxRefTenths") == 567 && field(L"L3D_VehicleOnly") == 1);
    assert(field(L"L3D_Style2D") == int(Lyrics2DStyle::Panorama2D) &&
           field(L"L3D_Style3D") == int(Lyrics3DStyleId::Luminous3D));
    assert(field(L"L3D_RevealMode")==2&&field(L"L3D_AllowEstimatedFallback")==0&&
           field(L"L3D_WordPresentation")==1&&field(L"L3D_MaxWordSlots")==28);
    assert(field(L"L3D_ActiveGlow")==84&&field(L"L3D_WaitingColorRgb")==0x556677&&field(L"L3D_PassedOpacity")==46);
    assert(field(L"L3D_MaxPitchDeg") == 38 && field(L"L3D_MaxYawFollowDeg") == 123 &&
           field(L"L3D_RollRandomDeg") == 21);
    assert(field(L"L3D_CinematicMode") == lyrics3d::CinematicFallback2D && field(L"L3D_CinematicCutFade") == 0);
    assert(field(L"MusicAudioScope")==3&&field(L"L3D_AudioScope")==0);
    assert(field(L"L3D_NearReceiverDistanceTenths")==86 && field(L"L3D_SpeedDeadzoneHundredths")==27);
    assert(field(L"PrimaryTrack")==1 && field(L"L3D_PrimaryTrack")==1 &&
           field(L"LyricOffsetMs")==-1960 && field(L"FilterStaffLines")==1 && field(L"FallbackNextLine")==1);
    for(const auto* legacy:{L"PanoramaZhFont",L"PanoramaEnFont",L"YU7ZhFont",L"YU7EnFont",
                            L"L3D_YU7ZhFont",L"L3D_YU7EnFont"}){
        assert(field(legacy)==999);
        assert(WritePrivateProfileStringW(L"Preset.Music.1",legacy,L"4",file.c_str()));
    }
    PresetStore restored;
    restored.load(file);
    assert(restored.user == source.user);
    assert(restored.user[1][0].anchor.lyrics3dStyle==Anchor::Lyrics3DStyle{});

    // Replacing the file removes sections left behind by deleted entries.
    assert(source.remove(1, 0) && source.save(file));
    restored.load(file);
    assert(restored.user == source.user);
    assert(!restored.save({}));
}

void manualEdits(const std::filesystem::path& file) {
    assert(DisplayConfig::writeConfig(file,
        L"[Preset.Police.1]\r\nName=警频手改\r\nMode=invalid\r\nX=-100\r\nY=999999999999999999999\r\n"
        L"Scale=120broken\r\nSpeaker=-1\r\nFont=99\r\nXFine=-1000\r\nOrigWeight=661\r\nBilingual=1\r\nOutline=3\r\n"
        L"[Preset.NPC.4]\r\nOverhead=99\r\nOverheadDistance=-10\r\nOverheadScale=broken\r\n"
        L"[Preset.Radio.4]\r\n"
        L"[Preset.Music.2]\r\nName=\r\nShowTitle=9\r\nShowNotes=-1\r\nL3D_Enabled=2\r\n"
        L"L3D_FadeOutMs=3\r\nL3D_SpeedDecayTenths=999\r\nL3D_SpeedMaxRefTenths=bad\r\n"
        L"L3D_FacingMode=999\r\nL3D_BacksideMode=-99\r\nL3D_OrigOpacity=5\r\n"
        L"L3D_OutlineTenths=65\r\n"
        L"Lyrics2DRevealMode=78\r\nLyrics2DAllowEstimatedFallback=0\r\nRollingPrevLines=88\r\n"
        L"RollingNextLines=-4\r\nRollingEasing=50\r\nPassedColorRgb=99999999\r\nPassedBlurPx=-1\r\n"
        L"L3D_VisualStyle=51\r\nL3D_Style3D=777\r\nL3D_YU7Theme=2\r\nPanoramaTheme=3\r\nL3D_YU7CenterScale=120\r\n"
        L"[Preset.Music.7]\r\nName=旧全景屏\r\nL3D_VisualStyle=1\r\nL3D_Scale=143\r\nL3D_YU7PosX=87\r\n"
        L"YU7PosY=999\r\nL3D_VehicleOnly=2\r\nL3D_SpeedMaxRefTenths=1\r\n"
        L"[Preset.Music.8]\r\nName=我的音乐预设 1\r\n"
        L"[Preset.Music.9]\r\nName=超限\r\n", true));
    PresetStore store;
    store.load(file);
    assert(store.user[0].size() == 1 && store.user[1].size() == 1);
    assert(store.user[2].size() == 1 && store.user[3].size() == 3);
    assert((store.user[2][0] == CategoryPreset{L"我的电台预设 1", false, defaults[2]}));

    auto police = CategoryPreset{L"警频手改", false, defaults[0]};
    police.anchor.x = 1;
    police.anchor.y = 99;
    police.anchor.xFine = -100;
    police.anchor.type.slot = 8;
    police.anchor.type.outline = 3.f;
    police.anchor.language = Dual;
    police.anchor.originalStyle.weight = 700;
    police.speaker = false;
    assert(store.user[0][0] == police);
    auto npc = CategoryPreset{L"我的路人预设 1", false, defaults[1]};
    npc.anchor.overhead = 2;
    npc.anchor.overheadDistance = 5;
    assert(store.user[1][0] == npc);
    auto music = CategoryPreset{L"我的音乐预设 2", false, defaults[3]};
    music.showTitle = 3;
    music.showNotes = 0;
    music.anchor.lyrics3d.enabled = true;
    music.anchor.lyrics3d.fadeOutSec = .2f;
    music.anchor.lyrics3d.speedDecay = 3.f;
    music.anchor.lyrics3d.facingMode = lyrics3d::FacingCamera;
    music.anchor.lyrics3dStyle.originalStyle.opacity = 20;
    music.anchor.lyrics3dStyle.type.outline = 6.f;
    music.anchor.lyrics3d.yu7Theme = lyrics3d::Yu7ThemeViceCyan;
    music.anchor.lyrics3d.yu7CenterScale = 120;
    music.anchor.lyrics2DRevealMode=lyrics::LyricRevealMode::Word;
    music.anchor.lyrics2DAllowEstimatedFallback=false;
    music.anchor.rollingPrevLines=4;music.anchor.rollingNextLines=0;
    music.anchor.rollingEasing=lyrics::RollingEasing::Spring;
    music.anchor.lyrics2DTriState.passed.colorRgb=0xffffff;
    assert(store.user[3][0] == music);
    assert(store.user[3][0].anchor.lyrics3d.visualStyle == lyrics3d::StyleClassic);
    const auto& legacy = store.user[3][1].anchor;
    assert(legacy.primaryTrack==PrimaryTrack::OriginalFirst&&legacy.lyrics3dStyle.primaryTrack==PrimaryTrack::OriginalFirst&&
           legacy.lyricOffsetMs==0&&!legacy.filterStaffLines&&!legacy.fallbackNextWhenNoTranslation);
    assert(legacy.lyrics2DRevealMode==lyrics::LyricRevealMode::Line&&legacy.lyrics2DAllowEstimatedFallback&&
           legacy.rollingPrevLines==2&&legacy.rollingNextLines==2&&legacy.lyrics2DTriState==lyrics::TriStateStyle{});
    expectPlacementDefaults(legacy.lyrics3d);
    assert(legacy.lyrics3d.cinematicMode == lyrics3d::CinematicContinue3D && legacy.lyrics3d.cinematicCutFade);
    assert(legacy.lyrics3d.maxPitchDeg == 22 && legacy.lyrics3d.maxYawFollowDeg == 90 &&
           legacy.lyrics3d.rollRandomDeg == 0);
    assert(legacy.lyrics2DStyle() == Lyrics2DStyle::Panorama2D && legacy.lyrics3d.panoramaScale == 143 &&
           legacy.lyrics3dStyle.scale == 143 && legacy.lyrics3d.yu7PosX == 87 && legacy.lyrics3d.yu7PosY == 95 &&
           legacy.lyrics3d.vehicleOnly && legacy.lyrics3d.speedMaxRefMps == 10.f);
    assert((store.user[3][2] == CategoryPreset{L"我的音乐预设 1", false, defaults[3]}));
    assert(store.save(file));
    const auto field = [&](const wchar_t* key) {
        return GetPrivateProfileIntW(L"Preset.Music.1", key, 999, file.c_str());
    };
    assert(field(L"L3D_VisualStyle") == lyrics3d::StyleClassic && field(L"PanoramaTheme") == 3 &&
           field(L"PanoramaCenterScale") == 120 && field(L"L3D_YU7CenterScale") == 999);
    PresetStore migrated;
    migrated.load(file);
    assert(migrated.user == store.user);
    assert(std::filesystem::remove(file));
    store.load(file);
    assert(store.user == PresetStore{}.user);
}

void displayCinematicRoundTrip(const std::filesystem::path& file) {
    struct ConfigFixture : DisplayConfig {
        explicit ConfigFixture(const std::filesystem::path& file) { path = file; }
        void load() { readConfig(Fonts{}); }
    };
    ConfigFixture config(file);
    auto& music=config.anchors[3];
    music.primaryTrack=PrimaryTrack::ChineseFirst;
    music.lyrics3dStyle.primaryTrack=PrimaryTrack::ChineseFirst;
    music.lyricOffsetMs=2000;
    music.filterStaffLines=music.fallbackNextWhenNoTranslation=true;
    auto& lyrics = config.anchors[3].lyrics3d;
    tunePlacement(lyrics);
    const auto field = [&](const wchar_t* key) {
        return GetPrivateProfileIntW(L"Lyrics3D", key, 999, file.c_str());
    };
    for (const auto mode : {lyrics3d::CinematicContinue3D, lyrics3d::CinematicFallback2D, lyrics3d::CinematicHide}) {
        lyrics.cinematicMode = mode;
        lyrics.cinematicCutFade = false;
        assert(config.save());
        assert(field(L"CinematicMode") == unsigned(mode) && field(L"CinematicCutFade") == 0);
        assert(field(L"GroundClearanceTenths")==34 && field(L"MinLineSpacingTenths")==29);
        ConfigFixture restored(file);
        restored.load();
        assert(restored.anchors[3].lyrics3d == lyrics);
        const auto& actual=restored.anchors[3];
        assert(actual.primaryTrack==music.primaryTrack&&actual.lyrics3dStyle.primaryTrack==music.lyrics3dStyle.primaryTrack&&
               actual.lyricOffsetMs==2000&&actual.filterStaffLines&&actual.fallbackNextWhenNoTranslation);
    }
    assert(DisplayConfig::writeConfig(file,L"[Lyrics3D]\r\nEnabled=1\r\n"));
    config.load();
    assert(music.primaryTrack==PrimaryTrack::OriginalFirst&&music.lyrics3dStyle.primaryTrack==PrimaryTrack::OriginalFirst&&
           music.lyricOffsetMs==0&&!music.filterStaffLines&&!music.fallbackNextWhenNoTranslation);
    assert(lyrics.enabled && lyrics.cinematicMode == lyrics3d::CinematicContinue3D && lyrics.cinematicCutFade);
    expectPlacementDefaults(lyrics);
    assert(music.lyrics2DRevealMode==lyrics::LyricRevealMode::Line&&music.lyrics2DAllowEstimatedFallback&&
           music.rollingEasing==lyrics::RollingEasing::Smooth&&music.rollingPrevLines==2&&music.rollingNextLines==2&&
           music.lyrics2DTriState==lyrics::TriStateStyle{});
    assert(DisplayConfig::writeConfig(file,L"[Display]\r\nMusicLyrics2DRevealMode=99\r\n"
        L"MusicLyrics2DAllowEstimatedFallback=0\r\nMusicRollingPrevLines=-9\r\nMusicRollingNextLines=30\r\n"
        L"MusicRollingEasing=99\r\nMusicWaitingColorRgb=-1\r\nMusicWaitingOpacity=120\r\n"
        L"MusicWaitingScaleTenthsPct=0\r\nMusicWaitingWeightOffset=-800\r\nMusicWaitingLiftPx=123\r\n"
        L"MusicWaitingGlowStrength=999\r\nMusicWaitingBlurPx=100\r\nMusicWaitingSweepFeather=99\r\n"));
    config.load();
    assert(music.lyrics2DRevealMode==lyrics::LyricRevealMode::Word&&!music.lyrics2DAllowEstimatedFallback&&
           music.rollingPrevLines==0&&music.rollingNextLines==4&&music.rollingEasing==lyrics::RollingEasing::Spring);
    assert((music.lyrics2DTriState.waiting==lyrics::WordVisualStyle{0,1.f,.5f,-300,20,1.f,.99f,8.f}));
    music.lyrics2DTriState.active.scale=1.045f;
    const auto expected2D=music.lyrics2DTriState;
    assert(config.save());
    config.load();
    assert(music.lyrics2DTriState==expected2D&&music.lyrics2DRevealMode==lyrics::LyricRevealMode::Word&&
           !music.lyrics2DAllowEstimatedFallback&&music.rollingPrevLines==0&&music.rollingNextLines==4);
    struct LegacyCase {const wchar_t* keys;MusicAudioScope scope;};
    for(const auto& legacy:std::array{
        LegacyCase{L"",MusicAudioScope::Personal},
        LegacyCase{L"CarRadioOnly=0\r\n",MusicAudioScope::All},
        LegacyCase{L"AllowExternalRadioOutsideCar=1\r\n",MusicAudioScope::All},
        LegacyCase{L"CarRadioOnly=0\r\nVehicleOnly=1\r\n",MusicAudioScope::VehicleOnly},
        LegacyCase{L"VehicleOnly=1\r\nAudioScope=3\r\n",MusicAudioScope::HeadphonesOnly}
    }){
        assert(DisplayConfig::writeConfig(file,std::wstring(L"[Display]\r\nMusicAudioScope=2\r\n"
            L"NPCTotalLimit=2\r\nNPCOverheadSlots=12\r\n[Lyrics3D]\r\n")+legacy.keys));
        config.load();
        assert(music.musicAudioScope==MusicAudioScope::VehicleOnly&&music.lyrics3DAudioScope==legacy.scope);
        assert(config.anchors[1].overheadSlots==2);
        assert(config.save());
        config.load();
        assert(music.musicAudioScope==MusicAudioScope::VehicleOnly&&music.lyrics3DAudioScope==legacy.scope);
    }
    assert(std::filesystem::remove(file));
}

void saveAfterFullPage(const std::filesystem::path& file) {
    PresetStore store;
    for(int kind=0;kind<4;++kind){
        const auto snapshot=builtins(kind).front();
        for(size_t i=0;i<PresetStore::maxUserPresets;++i)assert(store.add(kind,snapshot));
        assert(!store.add(kind,snapshot));
        const auto thirdName=store.user[kind][2].name;
        assert(store.remove(kind,2));
        assert(store.add(kind,snapshot));
        assert(store.user[kind].back().name==thirdName);
        auto replacement=snapshot;
        replacement.anchor.backdrop=37;
        assert(store.overwrite(kind,7,replacement));
        assert(store.user[kind].back().name==thirdName);
    }
    assert(store.save(file));
    PresetStore restored;
    restored.load(file);
    assert(restored.user==store.user);
    assert(std::filesystem::remove(file));
}

}

int main() {
    _set_error_mode(_OUT_TO_STDERR);
    const auto folder = std::filesystem::temp_directory_path() /
        (L"lc-presets-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    assert(std::filesystem::create_directory(folder));
    const auto file = folder / L"Presets.ini";
    officialPresets();
    summaries();
    editing();
    roundTrip(file);
    manualEdits(file);
    saveAfterFullPage(file);
    displayCinematicRoundTrip(folder / L"Display.ini");
    assert(std::filesystem::remove(folder));
    std::cout << "Preset catalog, editing, summaries and UTF-16LE persistence passed\n";
}
