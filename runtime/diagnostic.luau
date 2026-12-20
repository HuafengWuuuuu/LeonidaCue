-- Text-only fallback if VISE cannot supply a working HUD canvas.
local last = nil

-- Native notification presentation. The VISE game-ui notice API exposes the
-- game's notice type, title, body and duration. It has no independent text
-- colour parameter, so notification text deliberately uses the game's default
-- notice colour. Speaker colours remain available in native-subtitle and
-- custom-HUD presentation modes.
local native_notices = {}
local native_notice_warned = false

local function plain_notification(text)
    return tostring(text or "")
        :gsub("~HC_0x[%da-fA-F]+~", "")
        :gsub("~s~", "")
end

local function cancel_notice(id)
    if not id or not vise.gameui then return end
    local g = vise.gameui
    local ok = false
    if type(g.cancel) == "function" then
        ok = pcall(g.cancel, id)
    elseif type(g.notice_cancel) == "function" then
        ok = pcall(g.notice_cancel, id)
    elseif type(g.notice) == "table" and type(g.notice.cancel) == "function" then
        ok = pcall(g.notice.cancel, id)
    elseif type(g.hud) == "table" and type(g.hud.clear) == "function" then
        ok = pcall(g.hud.clear, id)
    end
    return ok
end

local function show_notice(text, seconds)
    if not vise.gameui then return nil end
    local g = vise.gameui
    local body = plain_notification(text)
    local duration = math.max(1, tonumber(seconds) or 1)
    local id
    if type(g.notice) == "function" then
        local ok, value = pcall(g.notice, "toast", "", body, nil, duration)
        if ok and type(value) == "number" and value > 0 then id = value end
        if not id then
            ok, value = pcall(g.notice, "toast", "", body, {seconds = duration})
            if ok and type(value) == "number" and value > 0 then id = value end
        end
    elseif type(g.notice) == "table" and type(g.notice.show) == "function" then
        local ok, value = pcall(g.notice.show, "toast", "", body, {seconds = duration})
        if ok and type(value) == "number" and value > 0 then id = value end
    elseif type(g.hud) == "function" then
        local ok, value = pcall(g.hud, 11, "", body, nil, duration)
        if ok and type(value) == "number" and value > 0 then id = value end
    elseif type(g.hud) == "table" and type(g.hud.show) == "function" then
        local ok, value = pcall(g.hud.show, "toast", "", body, {seconds = duration})
        if ok and type(value) == "number" and value > 0 then id = value end
    end
    if not id and not native_notice_warned then
        native_notice_warned = true
        if vise.log then vise.log("Leonida Cue: native notification API unavailable") end
    end
    return id
end

local function update_native_notifications(packet)
    if type(packet) ~= "table" then return end
    local active = {}
    if type(packet.items) == "table" then
        for _, item in packet.items do
            if type(item) == "table" and item.token ~= nil then
                local key = tostring(item.token)
                active[key] = true
                local text = tostring(item.text or "")
                local old = native_notices[key]
                if not old or old.text ~= text then
                    if old then cancel_notice(old.id) end
                    native_notices[key] = {
                        id = show_notice(text, item.seconds),
                        text = text,
                    }
                end
            end
        end
    end
    for key, entry in native_notices do
        if not active[key] then
            cancel_notice(entry.id)
            native_notices[key] = nil
        end
    end
end

vise.events.on("leonida.caption.notification", update_native_notifications)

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
