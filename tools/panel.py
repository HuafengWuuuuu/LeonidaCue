"""Offline panel smoke test. Uses test_lifecycle.exe and lupa from the offline build."""
import lc_paths as lc
import json
import subprocess
import sys

sys.path.insert(0, str(lc.BUILD / 'ui-test'))
from lupa import LuaRuntime


def test():
    vm = LuaRuntime()
    vm.execute('''
    vise = {
        events = {on = function(event, callback)
            if event == "leonida.caption.notification" then notices = callback
            elseif event == "leonida.bridge.status" then receive = callback end
        end},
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
    vm.execute('''
    local times, removed = {}, {}
    vise.gameui = {
        hud = function(kind, title, body, picture, seconds)
            assert(kind == 11 and picture == nil)
            table.insert(times, seconds)
            return #times
        end,
        cancel = function(id) table.insert(removed, id) end
    }
    local song = { token = 1, text = "歌词", remainingMs = 3137 }
    local radio = { token = 2, text = "广播", remainingMs = 375 }
    notices({items={song}})
    song.remainingMs = 3037
    notices({items={radio,song}})
    assert(#times == 2 and times[1] == 3.137 and times[2] == 0.375)
    notices({items={song}})
    assert(#removed == 1 and removed[1] == 2 and #times == 2)
    notices({items={}})
    assert(#removed == 2 and removed[2] == 1)
    local receipts = {}
    vise.events.emit = function(name, value)
        assert(name == "leonida.caption.receipt")
        table.insert(receipts, value)
    end
    song.kind = 3
    notices({items={song}})
    notices({items={}})
    assert(#receipts == 0)
    notices({receipt=true,items={song}})
    notices({receipt=true,items={song}})
    assert(#receipts == 1 and receipts[1] == "1:3:4")
    vise.gameui.hud = function() return false, "busy" end
    radio.kind = 2
    notices({receipt=true,items={radio}})
    assert(#receipts == 2 and receipts[2] == "2:2:0")
    ''')
    print("PASS notification fractional duration, independent cancellation and no restart")
    result = subprocess.run(
        [lc.BUILD / 'test_lifecycle.exe', '--status-json'],
        check=True, capture_output=True, text=True,
    )
    payload, diagnostic = map(json.loads, result.stdout.splitlines())
    core = {"version", "chinese", "panel", "panelUnavailable", "testMode",
            "audio", "audioTime", "target", "catalog"}
    assert set(payload) == core and payload["testMode"] == 0
    assert set(diagnostic) == core | {"state", "threshold", "npcDb", "musicDb", "meter"}
    assert vm.globals().show(vm.table_from(diagnostic)) == "Recording 42s"
    def show(**fields):
        return vm.globals().show(vm.table_from({**payload, "testMode":1, **fields}))
    assert show(panel=0) == ""
    assert show(panel=1,chinese=1) == ""
    assert show(panel=0,chinese=1,audio=2) == ""
    assert "Recording 42s" in show(panel=0,audio=2,audioTime=42)
    assert show(panel=0,testMode=0,audio=2)==""
    for mode in (0, 1):
        # Opening or changing pages clears chinese until the next HUD draw.
        assert show(panel=1,testMode=mode,chinese=0,panelUnavailable=0)==""
        warning=show(panel=1,testMode=mode,panelUnavailable=1,catalog=3)
        assert "HUD unavailable" in warning and "Subtitle status 3" in warning
        assert "font" not in warning.lower()
        assert show(panel=0,testMode=mode,panelUnavailable=1)==""
        assert show(panel=1,testMode=mode,panelUnavailable=1,chinese=1)==""
    for audio in (1,2,3):
        assert show(panel=1,audio=audio,audioTime=42)=="Recording 42s"
        assert show(panel=0,audio=audio,audioTime=42)=="Recording 42s"
        assert "Recording 42s" in show(panel=1,audio=audio,audioTime=42,panelUnavailable=1)
    assert show(panel=0,audio=4)==""
    assert "Requires 1.0.2.1" in show(panel=1, panelUnavailable=1, target="unsupported", catalog=0)
    assert "Waiting for VISE" in show(panel=1, panelUnavailable=1, target="waiting", catalog=0)
    assert "Requires" not in show(panel=1, panelUnavailable=1, target="ready", catalog=0)
    assert show(panel=1, panelUnavailable=0, target="unsupported")==""
    print("PASS graphical HUD event handoff and unavailable canvas fallback")


if __name__ == "__main__":
    test()
