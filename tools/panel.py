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
    assert show(panel=1,chinese=1) == ""
    assert show(panel=0,chinese=1,audio=2) == ""
    assert "Recording 42s" in show(panel=0,audio=2,audioTime=42)
    assert show(panel=0,testMode=0,audio=2)==""
    assert "HUD unavailable" in show(panel=1)
    assert "Subtitle status 3" in show(panel=1,catalog=3)
    print("PASS graphical HUD event handoff and unavailable canvas fallback")


if __name__ == "__main__":
    test()
