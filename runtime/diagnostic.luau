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
        :gsub("\r?\n", "~n~")
        :gsub("[%z\1-\31\127]", " ")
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
    -- VISE takes fractional seconds. Zero requests the game's default time.
    if not seconds or seconds <= 0 then return nil end
    local duration = math.min(60, seconds)
    local id
    if type(g.hud) == "function" then
        local ok, value = pcall(g.hud, 11, "", body, nil, duration)
        if ok and type(value) == "number" and value > 0 then id = value end
    end
    if not id and type(g.notice) == "function" then
        local ok, value = pcall(g.notice, "toast", "", body, nil, duration)
        if ok and type(value) == "number" and value > 0 then id = value end
    end
    if not id and type(g.notice) == "table" and type(g.notice.show) == "function" then
        local ok, value = pcall(g.notice.show, "toast", "", body, {seconds = duration})
        if ok and type(value) == "number" and value > 0 then id = value end
    end
    if not id and type(g.hud) == "table" and type(g.hud.show) == "function" then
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
    if type(packet) ~= "table" or type(packet.items) ~= "table" then return end
    local active = {}
    for _, item in ipairs(packet.items) do
        if type(item) == "table" and item.token ~= nil then
            active[tostring(item.token)] = item
        end
    end
    -- Retire outgoing toasts before adding replacements to the game's queue.
    for key, entry in pairs(native_notices) do
        if not active[key] or active[key].text ~= entry.text then
            cancel_notice(entry.id)
            native_notices[key] = nil
        end
    end
    for _, item in ipairs(packet.items) do
        local key = type(item) == "table" and tostring(item.token)
        if key and active[key] and not native_notices[key] then
            local ms = tonumber(item.remainingMs)
            local seconds = ms and ms / 1000 or tonumber(item.seconds)
            local id = show_notice(item.text, seconds)
            if id then native_notices[key] = { id = id, text = item.text } end
            -- A returned game handle proves acceptance only, never screen visibility.
            if packet.receipt == true and type(vise.events.emit) == "function" then
                pcall(vise.events.emit, "leonida.caption.receipt",
                    string.format("%.0f:%d:%.0f", item.token, item.kind or 0, id or 0))
            end
        end
    end
end

vise.events.on("leonida.caption.notification", update_native_notifications)

vise.events.on("leonida.bridge.status", function(e)
    if e.version == "0.8.80" then last = e end
end)
vise.ui.on_hud(function()
    local s = last
    if not s or s.chinese == 1 then return end
    -- Changing pages also clears chinese until the new page has been drawn.
    local unavailable = s.panel == 1 and s.panelUnavailable == 1
    local audio = tonumber(s.audio) or 0
    local recording = s.testMode == 1 and audio >= 1 and audio <= 3
    if not unavailable and not recording then return end
    vise.ui.window("Leonida Cue | Settings", function()
        if unavailable then
            vise.ui.text("HUD unavailable. The settings panel could not draw and will retry automatically.")
            vise.ui.text("If custom subtitles are also missing, set the affected categories to NativeSubtitle in Display.ini.")
        end
        if recording then vise.ui.text("Recording " .. (s.audioTime or 0) .. "s") end
        if unavailable then
            if s.target == "unsupported" then vise.ui.text("Unsupported game version. Requires 1.0.2.1.")
            elseif s.target == "waiting" then vise.ui.text("Waiting for VISE game version.") end
            if s.catalog and s.catalog ~= 0 then vise.ui.text("Subtitle status " .. s.catalog) end
        end
    end)
end)
