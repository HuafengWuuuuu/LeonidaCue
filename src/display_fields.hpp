#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <type_traits>

namespace caption {

enum Language { Chinese, Original, Dual };
enum class PrimaryTrack : int { OriginalFirst, ChineseFirst };
enum class Lyrics2DStyle : int { Classic2D = 0, Rolling2D = 1, Monet2D = 2, Panorama2D = 3 };
enum class Lyrics3DStyleId : int { Classic3D = 0, Luminous3D = 1, Partita3D = 2 };
enum class Lyrics3DWordPresentation : int { InLine, Spatial };
enum class MusicAudioScope : int { All = 0, Personal = 1, VehicleOnly = 2, HeadphonesOnly = 3 };

inline constexpr bool needsHeadphoneState(MusicAudioScope scope) {
    return scope == MusicAudioScope::Personal || scope == MusicAudioScope::HeadphonesOnly;
}
inline constexpr bool allowsMusic(MusicAudioScope scope, bool inVehicle, bool localPlayerRadioOn) {
    switch (scope) {
    case MusicAudioScope::Personal: return inVehicle || localPlayerRadioOn;
    case MusicAudioScope::VehicleOnly: return inVehicle;
    case MusicAudioScope::HeadphonesOnly: return !inVehicle && localPlayerRadioOn;
    default: return true;
    }
}

inline constexpr int weightStep(int value) {
    return (std::clamp(value,400,800)+50)/100*100;
}
inline constexpr int normalizeSupersample(int value) {
    return value==1||value==2||value==4?value:1;
}

namespace display_fields {

struct Number {
    const wchar_t* key;
    int min = 0, max = 1;
    int units = 1;
    enum Normalize { Clamp, Weight, Supersample } normalize = Clamp;

    int normalized(long long value) const {
        const auto clipped = int(std::clamp(value, static_cast<long long>(min), static_cast<long long>(max)));
        if (normalize == Weight) return weightStep(clipped);
        if (normalize == Supersample) return value == clipped ? normalizeSupersample(clipped) : 1;
        return clipped;
    }

    template<class T> T decode(long long value) const {
        if constexpr (std::is_floating_point_v<T>) return normalized(value) / T(units);
        else return static_cast<T>(normalized(value));
    }

    template<class T> int encode(T value) const {
        if constexpr (std::is_floating_point_v<T>)
            return int(std::lround(std::clamp(double(value) * units, double(min), double(max))));
        else return normalized(static_cast<long long>(value));
    }

    template<class T> T bounded(T value, T fallback) const {
        if constexpr (std::is_floating_point_v<T>)
            return std::isnan(value) ? fallback : std::clamp(value, T(min)/T(units), T(max)/T(units));
        else return decode<T>(static_cast<long long>(value));
    }

    Number named(const wchar_t* name) const {
        auto copy = *this;
        copy.key = name;
        return copy;
    }
};

inline constexpr int musicModeDefault = 1;
inline constexpr int fontSlots = 9, inkCount = 8;
inline constexpr std::array categories{L"Police", L"NPC", L"Radio", L"Music"};
inline constexpr std::array modes{L"NativeSubtitle", L"NativeNotification", L"Custom"};
inline constexpr wchar_t fontSlotsKey[] = L"FontSlots", currentFontSlots[] = L"custom9";
inline constexpr Number font{L"Font", 0, fontSlots - 1};
inline constexpr Number weight{L"Weight", 400, 800, 1, Number::Weight};
inline constexpr Number ink{L"Ink", 0, inkCount - 1};
inline constexpr Number outline{L"OutlineTenths", 0, 60, 10};
inline constexpr Number align{L"Align", 0, 2};
inline constexpr Number backdrop{L"Backdrop", 0, 100};
inline constexpr Number customInkRgb{L"CustomInkRgb", -1, 0xffffff};
inline constexpr Number outlineRgb{L"OutlineRgb", 0, 0xffffff};
inline constexpr Number speakerRgb{L"SpeakerRgb", -1, 0xffffff};
inline constexpr Number shadowOpacity{L"ShadowOpacity", 0, 100};
inline constexpr Number shadowOffset{L"ShadowOffset", -12, 12};
inline constexpr Number glowStrength{L"GlowStrength", 0, 100};
inline constexpr Number glowRadius{L"GlowRadius", 1, 12};
inline constexpr Number glowRgb{L"GlowRgb", 0, 0xffffff};
inline constexpr Number backdropRgb{L"BackdropRgb", 0, 0xffffff};
inline constexpr Number backdropRadius{L"BackdropRadius", 0, 24};
inline constexpr Number backdropPadding{L"BackdropPadding", 0, 20};
inline constexpr Number lineSpacing{L"LineSpacingPct", 100, 180, 100};
inline constexpr Number paragraphGap{L"ParagraphGapPx", 0, 30};
inline constexpr Number wrapLimit{L"AutoWrapLimitPx", 120, 1920};
inline constexpr Number floatingWrapLimit{wrapLimit.key, wrapLimit.min, 8192};
inline constexpr Number fadeInMs{L"FadeInMs", 0, 500};
inline constexpr Number fadeOutMs{L"FadeOutMs", 0, 500};
inline constexpr Number moveMs{L"MoveMs", 0, 600};
inline constexpr Number initialOpacity{L"InitialOpacity", 0, 100};
inline constexpr Number shortLineMs{L"ShortLineMs", 0, 1200};
inline constexpr Number tailMs{L"TailMs", 0, 1000};
inline constexpr Number nativePreviewMs{L"NativePreviewMs", 500, 8000};
inline constexpr Number overlapGap{L"OverlapGapPx", 0, 24};
inline constexpr Number npcTotalLimit{L"TotalLimit", 1, 12};
inline constexpr Number npcGroupLimit{L"GroupLimit", 1, npcTotalLimit.max};
inline constexpr Number overheadSlots{L"OverheadSlots", 0, npcTotalLimit.max};
inline constexpr Number overheadZ{L"OverheadZTenths", 0, 30, 10};
inline constexpr Number shrinkStart{L"OverheadShrinkStartM", 0, 40};
inline constexpr Number shrinkEnd{L"OverheadShrinkEndM", 0, 40};
inline constexpr Number overheadFadeStart{L"OverheadFadeStartPct", 0, 100};
inline constexpr Number overheadFadeEnd{L"OverheadFadeEndPct", 0, 100};
inline constexpr Number language{L"Language", Chinese, Dual};
inline constexpr Number primaryTrack{L"PrimaryTrack", 0, 1};
inline constexpr Number lyrics3DRevealMode{L"RevealMode", 0, 2};
inline constexpr Number lyrics3DAllowEstimatedFallback{L"AllowEstimatedFallback"};
inline constexpr Number lyrics3DWordPresentation{L"WordPresentation", 0, 1};
inline constexpr Number lyrics3DMaxWordSlots{L"MaxWordSlots", 4, 32};
inline constexpr int defaultLyrics3DWordSlots = 12;
inline constexpr Number lyricStateScale{L"Scale", 70, 150, 100};
inline constexpr Number lyricStateGlow{L"Glow", 0, 100, 100};
inline constexpr Number lyricStateLift{L"LiftTenths", -120, 120, 10};
inline constexpr Number lyricStateBlur{L"BlurTenths", 0, 40, 10};
inline constexpr Number lyricOffsetMs{L"LyricOffsetMs", -2000, 2000};
inline constexpr Number reveal2D{L"Lyrics2DRevealMode", 0, 2};
inline constexpr Number rollingPrevLines{L"RollingPrevLines", 0, 4};
inline constexpr Number rollingNextLines{L"RollingNextLines", 0, 4};
inline constexpr Number rollingEasing{L"RollingEasing", 0, 1};
inline constexpr Number lyricColor{L"ColorRgb", 0, 0xffffff};
inline constexpr Number lyricOpacity{L"Opacity", 0, 100, 100};
inline constexpr Number lyricScale{L"ScaleTenthsPct", 500, 1800, 1000};
inline constexpr Number lyricWeight{L"WeightOffset", -300, 300};
inline constexpr Number lyricLift{L"LiftPx", -20, 20};
inline constexpr Number lyricGlow{L"GlowStrength", 0, 100, 100};
inline constexpr Number lyricBlur{L"BlurPx", 0, 80, 10};
inline constexpr Number lyricFeather{L"SweepFeather", 0, 100, 100};
inline constexpr Number scale{L"Scale", 50, 200};
inline constexpr Number floatingScale{L"Scale", 50, 400};
// Keep the previous serialized range. The current Panorama controls go up to 220%.
inline constexpr Number panoramaScale{L"PanoramaScale", floatingScale.min, floatingScale.max};
inline constexpr Number speaker{L"Speaker"}, visible{L"Visible"}, showSpeaker{L"ShowSpeaker"};
inline constexpr wchar_t displaySection[] = L"Display", lyricsSection[] = L"Lyrics3D";
inline constexpr wchar_t presetLyricsPrefix[] = L"L3D_";
inline constexpr Number showTitle{L"ShowTitle", 0, 3}, showNotes{L"ShowNotes", 0, 3};
inline constexpr Number smoothMotion{L"SmoothMotion"};
inline constexpr Number supersample{L"Supersample", 1, 4, 1, Number::Supersample};
inline constexpr Number vehicleOnly{L"VehicleOnly"};
inline constexpr Number audioScope{L"AudioScope", 0, 3};
inline constexpr Number speedMaxRef{L"SpeedMaxRefTenths", 100, 1000, 10};
inline constexpr Number maxPitch{L"MaxPitchDeg", 0, 60};
inline constexpr Number maxYawFollow{L"MaxYawFollowDeg", 0, 180};
inline constexpr Number rollRandom{L"RollRandomDeg", 0, 30};
inline constexpr Number maxVisibleLines{L"MaxVisibleLines", 1, 6};
inline constexpr Number maxVisibleDistance{L"MaxVisibleDistanceM", 30, 250};
inline constexpr Number farFadeStart{L"FarFadeStartPct", 40, 95};
inline constexpr Number nearReceiverDistance{L"NearReceiverDistanceTenths", 20, 200, 10};
inline constexpr Number groundClearance{L"GroundClearanceTenths", 5, 50, 10};
inline constexpr Number minLineSpacing{L"MinLineSpacingTenths", 4, 35, 10};
inline constexpr Number centerAvoidRatio{L"CenterAvoidRatioPct", 0, 50};
inline constexpr Number speedFilter{L"SpeedFilterMs", 50, 1000};
// The runtime value is in tenths of m/s. Store another decimal place for the 0.14 m/s default.
inline constexpr Number speedDeadzone{L"SpeedDeadzoneHundredths", 0, 100, 10};
inline constexpr int panoramaDragMax = 220;

template<class Config, class Visit>
void motion(const Visit& field) {
    field({L"Enabled"}, &Config::enabled);
    field({L"CarRadioOnly"}, &Config::carRadioOnly);
    field(vehicleOnly, &Config::vehicleOnly);
    field({L"CinematicMode", 0, 2}, &Config::cinematicMode);
    field({L"CinematicCutFade"}, &Config::cinematicCutFade);
    field({L"FallbackOutsideCar"}, &Config::fallbackOutsideCar);
    field({L"InitSpeedPct", 0, 180}, &Config::initSpeedPct);
    field({L"SpeedDecayTenths", 1, 30, 10}, &Config::speedDecay);
    field({L"FadeInMs", 100, 1000, 1000}, &Config::fadeInSec);
    field({L"FadeOutMs", 200, 1500, 1000}, &Config::fadeOutSec);
    field({L"BaseDistanceM", 8, 50}, &Config::baseDistanceM);
    field({L"SpeedExtraDistanceM", 0, 50}, &Config::speedExtraDistanceM);
    field(speedMaxRef, &Config::speedMaxRefMps);
    field({L"SpreadDeg", 0, 65}, &Config::spreadDeg);
    field({L"YawTiltDeg", 0, 60}, &Config::yawTiltDeg);
    field(maxPitch, &Config::maxPitchDeg);
    field(maxYawFollow, &Config::maxYawFollowDeg);
    field(rollRandom, &Config::rollRandomDeg);
    field({L"HeightRandomTenths", 0, 100, 10}, &Config::heightRandomM);
    field({L"BaseHeightOffsetTenths", -40, 100, 10}, &Config::baseHeightOffsetM);
    field({L"DistanceRandomPct", 0, 60}, &Config::distanceRandomPct);
    field({L"AboveGround"}, &Config::aboveGround);
    field({L"FollowPosition"}, &Config::followPosition);
    field({L"FollowView"}, &Config::followView);
    field({L"FacingMode", 0, 2}, &Config::facingMode);
    field({L"BacksideMode", 0, 2}, &Config::backsideMode);
    field({L"AvoidEntityOverlap"}, &Config::avoidEntityOverlap);
    field(maxVisibleLines, &Config::maxVisibleLines);
    field(maxVisibleDistance, &Config::maxVisibleDistanceM);
    field(farFadeStart, &Config::farFadeStartPct);
    field(nearReceiverDistance, &Config::nearReceiverDistanceM);
    field({L"AllowExternalRadioOutsideCar"}, &Config::allowExternalRadioOutsideCar);
    field(groundClearance, &Config::groundClearanceM);
    field(minLineSpacing, &Config::minLineSpacingM);
    field({L"StayOnScreen"}, &Config::stayOnScreen);
    field({L"TransitionStyle", 0, 2}, &Config::transitionStyle);
    field(centerAvoidRatio, &Config::centerAvoidRatioPct);
    field(speedFilter, &Config::speedFilterMs);
    field(speedDeadzone, &Config::speedDeadzoneTenths);
}

inline constexpr Number panoramaPosX{L"PanoramaPosX", 5, 95};
inline constexpr Number panoramaPosY{L"PanoramaPosY", 5, 95};

template<class Config, class Visit>
void panorama(const Visit& field) {
    field({L"PanoramaTheme", 0, 4}, L"YU7Theme", &Config::yu7Theme);
    field({L"PanoramaSparkles"}, L"YU7Sparkles", &Config::yu7Sparkles);
    field({L"PanoramaAmbientBar"}, L"YU7AmbientBar", &Config::yu7AmbientBar);
    field({L"PanoramaKaraoke"}, L"YU7Karaoke", &Config::yu7Karaoke);
    field({L"PanoramaWingDensity", 0, 12}, L"YU7WingDensity", &Config::yu7WingDensity);
    field({L"PanoramaWingSpread", 50, 160}, L"YU7WingSpread", &Config::yu7WingSpread);
    field({L"PanoramaBlurStrength", 0, 160}, L"YU7BlurStrength", &Config::yu7BlurStrength);
    field(panoramaPosX, L"YU7PosX", &Config::yu7PosX);
    field(panoramaPosY, L"YU7PosY", &Config::yu7PosY);
    field({L"PanoramaCenterScale", 60, 180}, L"YU7CenterScale", &Config::yu7CenterScale);
    field({L"PanoramaZhFont", 0, 4}, L"YU7ZhFont", &Config::yu7ZhFont);
    field({L"PanoramaEnFont", 0, 4}, L"YU7EnFont", &Config::yu7EnFont);
    field(panoramaScale, L"YU7Scale", &Config::panoramaScale);
}

inline constexpr Lyrics2DStyle style2D(long long id) {
    switch (id) {
    case int(Lyrics2DStyle::Rolling2D): return Lyrics2DStyle::Rolling2D;
    case int(Lyrics2DStyle::Monet2D): return Lyrics2DStyle::Monet2D;
    case int(Lyrics2DStyle::Panorama2D): return Lyrics2DStyle::Panorama2D;
    default: return Lyrics2DStyle::Classic2D;
    }
}

inline constexpr Lyrics3DStyleId style3D(long long id) {
    switch (id) {
    case int(Lyrics3DStyleId::Luminous3D): return Lyrics3DStyleId::Luminous3D;
    case int(Lyrics3DStyleId::Partita3D): return Lyrics3DStyleId::Partita3D;
    default: return Lyrics3DStyleId::Classic3D;
    }
}

template<class IO, class T>
void languageField(const IO& io, T& value, bool writeLegacy = false) {
    if constexpr (IO::reading) {
        if (const auto bilingual = io.integer(L"Bilingual")) value = *bilingual > 0 ? Dual : Chinese;
    }
    io(language, value);
    if constexpr (!IO::reading) {
        if (writeLegacy) io({L"Bilingual"}, value == Dual);
    }
}

template<class IO, class Type>
void typeface(const IO& io, Type& type, bool oldFontSlots = false, bool writeLegacyOutline = false) {
    // Font families and bindings are resolved by the caller.
    if constexpr (IO::reading) {
        if (oldFontSlots) {
            if (const auto slot = io.integer(font.key))
                type.slot = *slot >= 5 ? font.decode<int>(*slot - 4) : 0;
        } else io(font, type.slot);
        if (const auto legacy = io.integer(L"Outline")) {
            if (*legacy >= 0 && *legacy <= 3) type.outline = float(*legacy);
            else if (*legacy > 3) type.outline = outline.decode<float>(*legacy);
        }
    } else io(font, type.slot);
    io(weight, type.weight);
    io(ink, type.ink);
    io(customInkRgb, type.customInkRgb);
    io(outlineRgb, type.outlineRgb);
    io(shadowOpacity, type.shadowOpacity);
    io(shadowOffset.named(L"ShadowX"), type.shadowX);
    io(shadowOffset.named(L"ShadowY"), type.shadowY);
    io(glowStrength, type.glowStrength);
    io(glowRadius, type.glowRadius);
    io(glowRgb, type.glowRgb);
    io({L"GlowNightOnly"}, type.glowNightOnly);
    io(lineSpacing, type.lineSpacing);
    if constexpr (!IO::reading) {
        if (writeLegacyOutline) io(outline.named(L"Outline"), type.outline);
    }
    io(outline, type.outline);
}

template<class IO, class Style>
void subStyle(const IO& io, Style& style, int minOpacity = 0) {
    io(scale, style.scale);
    io({L"Opacity", minOpacity, 100}, style.opacity);
    io(weight, style.weight);
    io(ink, style.ink);
    io(customInkRgb, style.customInkRgb);
    io(outline, style.outline);
}

template<class IO, class Style>
void surface(const IO& io, Style& style, Number widthLimit = wrapLimit) {
    io(backdropRgb, style.background.rgb);
    io(backdropRadius, style.background.radius);
    io(backdropPadding, style.background.padding);
    io({L"BackdropRadial"}, style.background.radial);
    io(paragraphGap, style.paragraphGap);
    io(widthLimit, style.wrapLimit);
}

template<class IO, class Anchor>
void category(const IO& modeIO, const wchar_t* modeKey, const IO& io, int kind, Anchor& a,
              bool legacyDisplay = false, bool oldFontSlots = false) {
    if constexpr (IO::reading) {
        const auto mode = modeIO.string(modeKey);
        for (int i = 0; i < int(modes.size()); ++i)
            if (IO::equal(mode, modes[i])) a.mode(i);
        if (IO::equal(mode, L"Notification")) a.mode(1);
        // Old values outside the manual interval select automatic width.
        if (const auto oldWidth = io.integer(L"MaxWidthPct"); oldWidth && *oldWidth >= 20 && *oldWidth <= 100)
            a.widthBP = int(*oldWidth) * 100;
    } else modeIO.put(modeKey, modes[a.custom ? 2 : a.notification ? 1 : 0]);

    io({L"X", 1, 99}, a.x);
    io({L"Y", 1, 99}, a.y);
    io(scale, a.scale);
    io(align, a.align);
    io(backdrop, a.backdrop);
    surface(io, a);
    io(speakerRgb, a.speakerRgb);
    io(fadeInMs, a.motion.fadeInMs);
    io(fadeOutMs, a.motion.fadeOutMs);
    io(moveMs, a.motion.moveMs);
    io(initialOpacity, a.motion.initialOpacity);
    io(shortLineMs, a.motion.shortLineMs);
    io(overlapGap, a.overlapGap);
    io(tailMs, a.tailMs);
    io(nativePreviewMs, a.nativePreviewMs);
    io({L"WidthBP", 0, 10000}, a.widthBP);
    io({L"XFine", -100, 100}, a.xFine);
    io({L"TextOpacity", 0, 100}, a.opacity);
    languageField(io, a.language, legacyDisplay);
    typeface(io, a.type, oldFontSlots, legacyDisplay);
    subStyle(io.prefixed(L"Orig"), a.originalStyle);
    if (kind == 1) {
        io({L"Overhead", 0, 2}, a.overhead);
        io({L"OverheadDistance", 5, 40}, a.overheadDistance);
        io({L"OverheadScale", scale.min, scale.max}, a.overheadScale);
        io(npcTotalLimit, a.npcTotalLimit);
        io(npcGroupLimit, a.npcGroupLimit);
        io(overheadSlots, a.overheadSlots);
        io(overheadZ, a.overheadZ);
        io(shrinkStart, a.overheadShrinkStart);
        io(shrinkEnd, a.overheadShrinkEnd);
        io(overheadFadeStart, a.overheadFadeStart);
        io(overheadFadeEnd, a.overheadFadeEnd);
        io(backdrop.named(L"OverheadBackdrop"), a.overheadBackdrop);
        if constexpr (IO::reading) {
            a.overheadSlots=std::min(a.overheadSlots,a.npcTotalLimit);
            if(a.overheadShrinkEnd&&a.overheadShrinkEnd<a.overheadShrinkStart)
                a.overheadShrinkEnd=a.overheadShrinkStart;
            a.overheadFadeEnd=std::max(a.overheadFadeEnd,a.overheadFadeStart);
        }
    }
    if (kind == 3) {
        // Display adds the Music prefix. Presets have a category section.
        io(audioScope.named(legacyDisplay ? L"AudioScope" : L"MusicAudioScope"), a.musicAudioScope);
        io(primaryTrack, a.primaryTrack);
        io(lyricOffsetMs, a.lyricOffsetMs);
        io({L"FilterStaffLines"}, a.filterStaffLines);
        io({L"FallbackNextLine"}, a.fallbackNextWhenNoTranslation);
        io({L"Rolling"}, a.rolling);
        io(reveal2D, a.lyrics2DRevealMode);
        io({L"Lyrics2DAllowEstimatedFallback"}, a.lyrics2DAllowEstimatedFallback);
        io(rollingPrevLines, a.rollingPrevLines);
        io(rollingNextLines, a.rollingNextLines);
        io(rollingEasing, a.rollingEasing);
        const wchar_t* states[]{L"Waiting", L"Active", L"Passed"};
        for (int i = 0; i < 3; ++i) {
            const auto fields = io.prefixed(states[i]);
            auto& band = a.lyrics2DTriState.band(i);
            fields(lyricColor, band.colorRgb);
            fields(lyricOpacity, band.opacity);
            fields(lyricScale, band.scale);
            fields(lyricWeight, band.weightOffset);
            fields(lyricLift, band.liftPx);
            fields(lyricGlow, band.glowStrength);
            fields(lyricBlur, band.blurPx);
            fields(lyricFeather, band.sweepFeather);
        }
        io({L"NextScale", 50, 150}, a.nextScale);
        io({L"NextOpacity", 0, 100}, a.nextOpacity);
        subStyle(io.prefixed(L"Title"), a.titleStyle);
    }
}

template<class IO, class Anchor>
void lyrics(const IO& io, const IO& panoramaIO, Anchor& anchor) {
    auto& cfg = anchor.lyrics3d;
    auto& style = anchor.lyrics3dStyle;
    using Config = std::remove_cvref_t<decltype(cfg)>;
    motion<Config>([&](Number field, auto member) { io(field, cfg.*member); });
    if constexpr (IO::reading) {
        anchor.lyrics3DAudioScope = cfg.vehicleOnly ? MusicAudioScope::VehicleOnly :
            !cfg.carRadioOnly || cfg.allowExternalRadioOutsideCar ? MusicAudioScope::All : MusicAudioScope::Personal;
    }
    io(audioScope, anchor.lyrics3DAudioScope);
    languageField(io, style.language);
    io(primaryTrack, style.primaryTrack);
    io(lyrics3DRevealMode, style.revealMode);
    io(lyrics3DAllowEstimatedFallback, style.allowEstimatedFallback);
    io(lyrics3DWordPresentation, style.wordPresentation);
    io(lyrics3DMaxWordSlots, style.maxWordSlots);
    const auto state = [](const IO& fields, auto& look) {
        fields(lyricColor, look.colorRgb);
        fields(lyricOpacity, look.opacity);
        fields(lyricStateScale, look.scale);
        fields(lyricStateGlow, look.glowStrength);
        fields(lyricWeight, look.weightOffset);
        fields(lyricStateLift, look.liftPx);
        fields(lyricFeather, look.sweepFeather);
        fields(lyricStateBlur, look.blurPx);
    };
    state(io.prefixed(L"Waiting"), style.triState.waiting);
    state(io.prefixed(L"Active"), style.triState.active);
    state(io.prefixed(L"Passed"), style.triState.passed);
    io(align, style.align);
    io({L"ShowTitle"}, style.showTitle);
    io({L"ShowNotes"}, style.showNotes);
    io(floatingScale, style.scale);
    io({L"Opacity", 20, 100}, style.opacity);
    io(backdrop, style.backdrop);
    surface(io, style, floatingWrapLimit);
    typeface(io, style.type);
    subStyle(io.prefixed(L"Orig"), style.originalStyle, 20);

    // VisualStyle was an output-route selector (1 meant Panorama). New style IDs
    // have their own keys and remain independent of the current menu order.
    if constexpr (IO::reading) {
        constexpr int legacyPanorama = 1;
        if (const auto id = io.integer(L"Style2D")) {
            anchor.setLyrics2DStyle(style2D(*id));
        } else if (io.string(L"Style2D").empty() && io.integer(L"VisualStyle") == legacyPanorama) {
            anchor.usePanorama(true);
            cfg.panoramaScale = style.scale;
            // An active legacy panorama was a playback route even in native mode.
            if (cfg.enabled) anchor.mode(2);
        }
        cfg.styleId = style3D(io.integer(L"Style3D").value_or(0));
    } else {
        io({L"VisualStyle"}, anchor.usesPanorama());
        io({L"Style2D", 0, 3}, anchor.lyrics2DStyle());
        io({L"Style3D", 0, 2}, style3D(static_cast<int>(cfg.styleId)));
    }
    panorama<Config>([&](Number field, const wchar_t* legacy, auto member) {
        auto& value = cfg.*member;
        if constexpr (IO::reading) {
            if (const auto current = panoramaIO.integer(field.key))
                value = field.decode<std::remove_reference_t<decltype(value)>>(*current);
            else {
                auto old = io.integer(legacy);
                if (!old) old = panoramaIO.integer(legacy);
                if (old) value = field.decode<std::remove_reference_t<decltype(value)>>(*old);
            }
        } else panoramaIO(field, value);
    });
}

} // namespace display_fields
} // namespace caption
