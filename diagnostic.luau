local last = nil
vise.events.on("leonida.bridge.status", function(e)
    if e.version == "0.8.6" then last = e end
end)
local function db(n)
    if not n or n < -120 then return "--" end
    if n <= -120 then return "silent" end
    return tostring(n)
end
vise.ui.on_hud(function()
    local s = last
    if not s or s.panel ~= 1 then return end
    vise.ui.window("Leonida Cue Native 0.8.6 | F11", function()
        local mode = "ON"
        if s.enabled ~= 1 then mode = "OFF" end
        if s.meter ~= 1 then mode = "BYPASS  " .. s.hook end
        vise.ui.text("Subtitle filter   " .. mode .. "     " .. s.threshold .. " dBFS")
        vise.ui.text("PgUp Stricter   PgDn Softer   2 dB / step   Release 1.0s")
        vise.ui.text("Home Toggle   End Reset   F11 Close")
        vise.ui.text("Send RMS   |   Radio & Music include receiver gate")
        vise.ui.text("Police " .. db(s.police) .. "   NPC " .. db(s.npc) .. "   Radio " .. db(s.radio) .. "   Music " .. db(s.music))
        vise.ui.text("Program sources " .. s.programs .. "   Measured " .. s.measured .. "   Held back " .. s.quiet .. "   No data " .. s.unknown)
        vise.ui.text("Meter faults " .. s.faults .. "   Missed " .. s.missed)
        vise.ui.text("Ctrl+R Diagnostics   " .. s.state .. "   " .. s.seconds .. "s   " .. s.mib .. " MiB")
        if s.state == "capturing" or s.state == "saving" then
            vise.ui.text("Player station " .. s.station .. "  Track " .. s.track .. "   Wanted " .. s.wanted)
            vise.ui.text("Car volume " .. s.volume .. "   Num1-9 Mark   Last " .. s.mark)
            vise.ui.text("Nodes " .. s.nodes .. "  Layers " .. s.voices .. "  Dec " .. s.decoders .. "  Cat " .. s.categories)
            vise.ui.text(s.cost .. " ms   Queue " .. s.queue .. "/32   Level " .. s.level)
            vise.ui.text("Drops " .. s.drops .. "   Read errors " .. s.errors)
        end
        if s.error ~= 0 then vise.ui.text("Diagnostic status " .. s.error) end
    end)
end)
