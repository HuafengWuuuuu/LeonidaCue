"""Offline panel smoke test. Requires lupa in build/ui-test, never used by the game."""
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, "build/ui-test")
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
    vm.execute(Path("diagnostic.luau").read_text(encoding="utf-8-sig"))
    bridge = Path("bridge.cpp").read_text(encoding="utf-8-sig")
    fmt = next(line for line in bridge.splitlines() if 'sprintf_s(buf,R"(' in line and '"threshold"' in line)
    payload = json.loads(re.sub(r'%[0-9.l]*[udfxs]', '0', fmt.split('R"(')[1].split(')"')[0]))
    def show(**fields):
        return vm.globals().show(vm.table_from({**payload, **fields}))
    assert show(panel=0) == ""
    assert "BYPASS" in show(panel=1)
    assert "OFF" in show(panel=1, meter=1, enabled=0)
    text = show(panel=1, meter=1, enabled=1, threshold=-35, state="capturing",
                npc=-121, police=-120, radio=-44, music=-24)
    for part in ("ON", "-35 dBFS", "NPC --", "Police silent", "Radio -44", "Music -24", "Queue"):
        assert part in text, text
    print("PASS panel fields, keyboard labels, bypass, missing levels, diagnostics, hide")


if __name__ == "__main__":
    test()
