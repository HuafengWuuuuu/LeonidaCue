local open=false
local last=nil
vise.events.on("leonida.bridge.status",function(e) last=e end)
vise.on_tick(function()
 if vise.input.just_pressed(0x7A) then open=not open end
end)
vise.ui.on_hud(function()
 if not open then return end
 vise.ui.window("Leonida Cue Native | F11",function()
  vise.ui.text("音频接口诊断 / Diagnostics")
  if last then
   vise.ui.text("电台 Station  "..last.station.."  曲目 Track  "..last.track)
   vise.ui.text("原生字幕 Native  "..last.visible.."   Wanted  "..last.wanted)
   vise.ui.text("Errors  "..last.errors.."   Time  "..last.ms)
  else vise.ui.text("等待游戏 / Waiting for game") end
 end)
end)
