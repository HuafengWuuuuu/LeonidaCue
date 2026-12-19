local last = nil
vise.events.on("leonida.bridge.status", function(e)
    if e.version == "0.8.30" then last = e end
end)
local function db(n)
    if not n or n < -120 then return "--" end
    if n <= -120 then return "silent" end
    return tostring(n)
end
vise.ui.on_hud(function()
    local s = last
    if not s then return end
    local recording = s.audio == 1 or s.audio == 2 or s.audio == 3
    local message = "AUDIO OFF    Ctrl+T Record game audio"
    if s.audio == 1 then message = "Audio starting..."
    elseif s.audio == 2 then
        message = "REC " .. s.audioTime .. "s   Ctrl+T Stop"
        if s.signal ~= 1 then message = message .. "   Waiting for sound" end
    elseif s.audio == 3 then message = "Audio saving..."
    elseif s.audio == 4 then message = "Audio saved   " .. message
    elseif s.audioError ~= 0 then message = "Audio error " .. s.audioError .. "   Ctrl+T Retry" end
    if s.audio == 2 or s.audio == 4 then
        message = message .. string.format("   %.1f MiB", (s.audioFrames or 0) / 262144)
    end
    if s.panel ~= 1 then
        if s.testMode == 1 and recording then vise.ui.window("Leonida Cue | Audio", function() vise.ui.text(message) end) end
        return
    end
    vise.ui.window("Leonida Cue Native 0.8.30 | F11", function()
        if s.catalog == 1 then vise.ui.text("Preparing local subtitles...")
        elseif s.catalog == 2 then vise.ui.text("Using local cache (pack missing)")
        elseif s.catalog == 3 then vise.ui.text("Missing plugins/LeonidaCue/pack.zh-Hans.zip")
        elseif s.catalog == 4 then vise.ui.text("Pack rejected. Using local cache")
        elseif s.catalog == 5 then vise.ui.text("Requires original v1.2.0 pack.zh-Hans.zip")
        elseif s.catalog == 6 then vise.ui.text("Game folder missing. Set GameDir in LeonidaCue.ini")
        elseif s.catalog == 7 then vise.ui.text("Invalid GameDir in LeonidaCue.ini")
        elseif s.catalog == 8 then vise.ui.text("Check game files and version (1.0.2.1)")
        elseif s.catalog == 11 then vise.ui.text("Cannot start LeonidaCatalog.exe")
        elseif s.catalog ~= 0 then vise.ui.text("Check game version, gameDir and permissions") end
        if s.testMode == 1 then vise.ui.text(message) end
        if s.editing == 1 then
            local channels = {"Police", "NPC", "Radio", "Music"}
            local alignments = {"Left", "Center", "Right"}
            local channel = channels[s.selected + 1]
            local style = s.custom == 1 and "Custom HUD" or "Native"
            vise.ui.text("LAYOUT   |   " .. channel .. "   |   " .. style)
            if s.custom == 1 then
                vise.ui.text(string.format("X %d%%    Y %d%%    %s aligned", s.posX, s.posY, alignments[s.align + 1]))
                vise.ui.text(string.format("Size %d%%    Background %d%%", s.fontPct, s.backdrop))
            else
                vise.ui.text("Game placement. Home to customize.")
            end
            vise.ui.text(", / .   Channel       Home   Native / HUD")
            vise.ui.text("Arrows  Move          Shift  Larger steps")
            vise.ui.text("PgUp/Dn Size          Del    Alignment")
            vise.ui.text("- / +   Background    End    Reset style")
            vise.ui.text("Enter   Save all      L      Cancel")
            if s.layoutMsg == 3 then vise.ui.text("Save failed. Check Display.ini and retry.") end
            return
        end
        if s.layoutMsg == 1 then vise.ui.text("Layout saved")
        elseif s.layoutMsg == 2 then vise.ui.text("Layout changes discarded")
        elseif s.layoutMsg == 4 or s.hudReady == 0 then vise.ui.text("VISE HUD unavailable - native fallback") end
        local mode = "ON"
        if s.enabled ~= 1 then mode = "OFF" end
        if s.meter ~= 1 then mode = "BYPASS  " .. s.hook end
        vise.ui.text("Filter " .. mode .. "   |   Hold 1.0s   |   " .. s.state)
        vise.ui.text("  CHANNEL     BASE     LIVE   dBFS")
        local function line(i, label, limit, value)
            local mark = "  "
            if s.selected == i then mark = "> " end
            local meter = db(value)
            local fill = 0
            if value and value > -120 then
                fill = math.max(0, math.min(10, math.floor((value + 60) / 6)))
            end
            local bar = string.rep("=", fill) .. string.rep(".", 10-fill)
            vise.ui.text(mark .. string.format("%-8s %5d %8s   %s", label, limit, meter, bar))
        end
        line(0, "Police", s.policeDb, s.police)
        line(1, "NPC", s.npcDb, s.npc)
        line(2, "Radio", s.radioDb, s.radio)
        line(3, "Music", s.musicDb, s.music)
        vise.ui.text("  NPC / Radio / Music: continuous distance curve x1.35")
        vise.ui.text("  Radio + Music = receiver only")
        vise.ui.text(", / . Select   PgUp / PgDn Adjust   F11 Close")
        vise.ui.text("Home Filter   End Reset row   L Layout")
        if s.testMode ~= 1 then return end
        vise.ui.text("Test mode   Ctrl+R Data only")
        if s.audioDrops > 0 then vise.ui.text("Timing events lost " .. s.audioDrops) end
        if s.faults > 0 then vise.ui.text("Meter faults " .. s.faults) end
        if s.state == "capturing" or s.state == "saving" then
            vise.ui.text("Programs " .. s.programs .. "   Held back " .. s.quiet .. "   No data " .. s.unknown)
            vise.ui.text("Capture " .. s.seconds .. "s   " .. s.mib .. " MiB   Missed " .. s.missed)
            vise.ui.text("Player station " .. s.station .. "  Track " .. s.track .. "   Wanted " .. s.wanted)
            vise.ui.text("Car volume " .. s.volume .. "   Num1-9 Mark   Last " .. s.mark)
            vise.ui.text("Nodes " .. s.nodes .. "  Layers " .. s.voices .. "  Dec " .. s.decoders .. "  Cat " .. s.categories)
            vise.ui.text(s.cost .. " ms   Queue " .. s.queue .. "/32   Level " .. s.level)
            vise.ui.text("Drops " .. s.drops .. "   Read errors " .. s.errors)
        end
        if s.error ~= 0 then vise.ui.text("Diagnostic status " .. s.error) end
    end)
end)
