-- Text-only fallback if VISE cannot supply a working HUD canvas.
local last = nil
vise.events.on("leonida.bridge.status", function(e)
    if e.version == "0.8.30" then last = e end
end)
vise.ui.on_hud(function()
    local s = last
    if not s or s.chinese == 1 or s.testMode ~= 1 then return end
    local recording = s.testMode == 1 and s.audio >= 1 and s.audio <= 3
    if s.panel ~= 1 and not recording then return end
    vise.ui.window("Leonida Cue | F11", function()
        vise.ui.text("HUD unavailable. Check VISE and Chinese fonts.")
        if recording then vise.ui.text("Recording " .. s.audioTime .. "s") end
        if s.catalog ~= 0 then vise.ui.text("Subtitle status " .. s.catalog) end
    end)
end)
