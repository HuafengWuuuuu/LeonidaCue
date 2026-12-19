"""Offline panel smoke test. Requires lupa in build/ui-test, never used by the game."""
import lc_paths as lc
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, str(lc.BUILD / 'ui-test'))
from lupa import LuaRuntime


def test():
    vm = LuaRuntime()
    vm.execute('''
    vise = {
        events = {on = function(event, callback) receive = callback end},
        ui = {
            on_hud = function(callback) draw = callback end,
            window = function(title, callback) callback() end,
            text = function(text) table.insert(lines, text) end
        }
    }
    function show(message)
        lines = {}
        receive(message)
        draw()
        return table.concat(lines, "|")
    end
    ''')
    vm.execute((lc.PROJECT / 'runtime/diagnostic.luau').read_text(encoding="utf-8-sig"))
    bridge = (lc.PROJECT / 'src/bridge.cpp').read_text(encoding="utf-8-sig")
    fmt = next(line for line in bridge.splitlines() if 'sprintf_s(buf,R"(' in line and '"threshold"' in line)
    payload = json.loads(re.sub(r'%[0-9.l]*[udfxs]', '0', fmt.split('R"(')[1].split(')"')[0]))
    def show(**fields):
        return vm.globals().show(vm.table_from({**payload, "testMode":1, **fields}))
    assert show(panel=0) == ""
    assert "REC 42s" in show(panel=0,audio=2,audioTime=42)
    assert "Audio saved" in show(panel=1,audio=4)
    assert "1.0 MiB" in show(panel=0,audio=2,audioFrames=262144)
    assert "AUDIO OFF" in show(panel=1,audio=0)
    assert "Audio error" in show(panel=1,audioError=12)
    assert "Ctrl+T Record game audio" in show(panel=1)
    assert "BYPASS" in show(panel=1)
    assert "OFF" in show(panel=1, meter=1, enabled=0)
    text = show(panel=1, meter=1, enabled=1, threshold=-35, state="capturing",
                npc=-121, police=-120, radio=-44, music=-24, selected=3,
                policeDb=-35, npcDb=-35, radioDb=-35, musicDb=-40)
    text=" ".join(text.split())
    for part in ("ON","NPC -35 --","Police -35 silent","Radio -35 -44","> Music -40 -24","continuous distance curve x1.35","receiver only","Queue"):
        assert part in text, text
    normal=show(panel=1,testMode=0)
    assert "PgUp" in normal and "Ctrl+" not in normal and "AUDIO" not in normal
    assert "L Layout" in normal
    editing=show(panel=1,editing=1,selected=3,custom=1,posX=77,posY=48,fontPct=125,align=2,backdrop=25)
    for expected in ("Music","Custom HUD","X 77%","Y 48%","Right aligned","Size 125%","Background 25%","Save all"):
        assert expected in editing, editing
    assert "Filter " not in editing
    assert "Game placement" in show(panel=1,editing=1,custom=0,selected=0)
    assert "Save failed" in show(panel=1,editing=1,layoutMsg=3)
    assert "Layout saved" in show(panel=1,layoutMsg=1)
    assert "discarded" in show(panel=1,layoutMsg=2)
    assert show(panel=0,testMode=0,audio=2)==""
    assert "Preparing" in show(panel=1,catalog=1)
    assert "pack.zh-Hans.zip" in show(panel=1,catalog=3)
    assert "Queue" not in show(panel=1,state="ready")
    print("PASS panel fields, keyboard labels, bypass, missing levels, diagnostics, hide")


if __name__ == "__main__":
    test()
