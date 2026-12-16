local last = nil
vise.events.on("leonida.bridge.status", function(e)
    if e.version == "0.8.1" then last = e end
end)
vise.ui.on_hud(function()
    local s = last
    if not s or s.state == "off" then return end
    vise.ui.window("Leonida Cue Native 0.8.1 | F11", function()
        vise.ui.text(s.state .. "   " .. s.seconds .. "s   " .. s.mib .. " MiB")
        vise.ui.text("Nodes " .. s.nodes .. "  Layers " .. s.voices .. "  Dec " .. s.decoders .. "  Cat " .. s.categories)
        vise.ui.text("Station " .. s.station .. "  Track " .. s.track)
        vise.ui.text("Car volume " .. s.volume .. "   Wanted " .. s.wanted .. "   Mark " .. s.mark)
        vise.ui.text(s.cost .. " ms   Queue " .. s.queue .. "/32   Level " .. s.level)
        vise.ui.text("Drops " .. s.drops .. "   Read errors " .. s.errors .. "   Status " .. s.error)
        if s.state == "capturing" then vise.ui.text("F11 Stop   Num1-9 Optional markers") end
    end)
end)
