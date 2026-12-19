local last = nil
vise.events.on("leonida.bridge.status", function(e)
    if e.version == "0.8.23" then last = e end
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
        if recording then vise.ui.window("Leonida Cue | Audio", function() vise.ui.text(message) end) end
        return
    end
    vise.ui.window("Leonida Cue Native 0.8.23 | F11", function()
        vise.ui.text(message)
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
        vise.ui.text("  NPC / Radio / Music: gradual rise, steeper at 12-20 m")
        vise.ui.text("  Slow rise past 20 m | Radio + Music = receiver only")
        if s.edit == 1 then
            vise.ui.text("Stick R   Up/Down Select   Left/Right Adjust")
            vise.ui.text("Hold View + R-click to close   |   F11 Close")
        else
            vise.ui.text(", / . Select   PgUp / PgDn Adjust   F11 Close")
            if s.pad == 1 then vise.ui.text("Pad mode   Hold View + R-click") end
        end
        vise.ui.text("Home Filter   End Reset row   Ctrl+R Data only")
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
