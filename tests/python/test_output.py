"""1.0.2.1 original code, synthetic manager and mixer values only."""
from audio_machine import AudioMachine, Game
import lc_paths as lc
import struct
import sys
import unittest


class OutputTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.game = Game()

    def test_bus_phase_is_not_mute(self):
        m = AudioMachine(self.game, [0x4e59680, 0x4e4c8a0])
        bus = 0x42000
        # Normal completion and idle both close a bus for writes this pass.
        for start, idle in [(0x4e59719,0),(0x4e596cf,1)]:
            m.call(start, end=0x4e596df, RSI=bus)
            self.assertEqual((m.get(bus+0x802,'B'),m.get(bus+0x80a,'B')), (1,idle))
            m.call(0x4e4c8a0,bus)
            self.assertEqual(m.get(bus+0x802,'B'),0)

    def test_return_reads_closed_bus_only(self):
        m = AudioMachine(self.game, [0x4dcee00,0x4dccaf0,0x4dcf200])
        mix, bus, row = 0x22000,0x30000,0x52000
        m.cpu.mem_map(m.base+0xa924000,4096)
        m.put(m.base+0xa924088,'Q',mix)
        m.put(mix+0x14,'IQ',2,bus)
        m.put(row,'QHH',1,0x3c00,1)
        dest=bus+0x820
        m.put(dest+0x7d0,'I',1)
        m.put(dest+0x670,'Q',0x70000)
        for closed in [0,1]:
            m.put(dest+0x802,'B',closed)
            m.call(0x4dcee68,end=0x4dceed3 if closed else 0x4dcf200,RSI=row)
            if closed:
                self.assertEqual(m.reg('RDX'),0x70000)
                self.assertEqual(m.reg('R8D'),0x3c00)

    def test_channel_skip_and_sum(self):
        g=self.game
        scalar=g.u(g.offset(0x4dce037+0x11f8edd),'f')
        self.assertAlmostEqual(scalar,1e-5,places=10)
        self.assertEqual(g.u(g.offset(0x4e5e6ae+0x12fb84a),'f'),1/256)
        self.assertIn(('vfmadd213ps','ymm1, ymm0, ymm2'),[(k,v) for _,_,k,v in g.instructions(0x4dce0f7,5)])
        m=AudioMachine(g,[0x4dce080])
        for cur,prev,write in [(0,0,False),(scalar,scalar,False),(.1,0,True),(0,.1,True)]:
            m.put(0x20000,'ff',cur,prev)
            m.call(0x4dce080,end=0x4dce0a9 if write else 0x4dce766,
                   R8=0x20000,R9=0x20004,R14=0,EDI=1,XMM6=struct.unpack('<I',struct.pack('<f',scalar))[0])

    def test_return_link_generation_and_time(self):
        from mix import returns
        class Fake:
            state={'extra':{(119,0x100):(20,(0x240,42,1,16,0)),
                            (119,0x200):(20,(0x40,42,122,1,0,0x3800))}}
            def at(self,k,i):
                return (122,0x1234) if k=='bus' and i==122 else ()
        cap=Fake()
        self.assertEqual(returns(cap,119,42,16),(20,[('00001234',1,.5)]))
        self.assertIsNone(returns(cap,119,43,16))
        self.assertIsNone(returns(cap,119,42,17))
        cap.state['extra'][119,0x200]=(19,(0x40,42,122,1,0,0x3800))
        self.assertIsNone(returns(cap,119,42,16))

    def test_expire_and_remove(self):
        g=self.game
        m=AudioMachine(g,[0x35f180,0x116f130,0x35f310])
        clock=0x35f191+0xa85fdaf
        self.assertEqual(clock,0x141962b+0x97a5915)
        m.cpu.mem_map(m.base+(clock&~4095),4096)
        obj,manager=0x50000,0x22000
        for duration,kind,now,expired in [(65,7,1065,0),(65,7,1066,1),(-1,7,2000,0),(65,0,1001,1)]:
            m.put(obj+0x40,'I',kind)
            m.put(obj+0x48,'i',duration)
            m.put(obj+0x54,'I',1000)
            m.put(m.base+clock,'I',now)
            self.assertEqual(m.call(0x35f180,obj)&255,expired)
        m.put(manager+0x68,'II',20,0)
        m.call(0x116f130,manager,123,R8=0)
        self.assertEqual(m.get(manager+0x70,'Q'),123)
        m.put(manager+0x114,'I',1)
        m.put(manager+0x120,'I',123)
        m.call(0x35f310,manager,end=0x35f46b)
        self.assertEqual(m.get(manager+0x6c),0)
        self.assertEqual(m.get(manager+0x5c),0)


class NotificationTest(unittest.TestCase):
    def test_bilingual_body_is_one_notice_until_replaced_or_retired(self):
        sys.path.insert(0, str(lc.BUILD / "ui-test"))
        self.addCleanup(sys.path.remove, str(lc.BUILD / "ui-test"))
        from lupa import LuaRuntime

        vm = LuaRuntime()
        vm.execute(r'''
            local next_id = 0
            calls = {}
            vise = {
                events = {on = function(name, callback)
                    if name == "leonida.caption.notification" then update = callback end
                end},
                ui = {on_hud = function() end},
                gameui = {
                    hud = function(_, _, body)
                        assert(not body:find("[%z\1-\31\127]"))
                        table.insert(calls, body)
                        next_id = next_id + 1
                        return next_id
                    end,
                    cancel = function(id) table.insert(calls, id) end
                }
            }
        ''')
        vm.execute((lc.PROJECT / "runtime/diagnostic.luau").read_text(encoding="utf-8-sig"))
        vm.execute(r'''
            local police = { token = 1, remainingMs = 1000, text = "警频\nDispatch" }
            local radio = { token = 2, remainingMs = 1000, text = "~HC_0xff~天气~s~~n~Weather\r\nReport\t\0\127" }
            update({items = {police, radio}})
            police.remainingMs = 900
            update({items = {police, radio}})
            radio.text = "天气\nWeather report"
            update({items = {police, radio}})
            update({items = {radio}})
            update({items = {}})
        ''')
        self.assertEqual(list(vm.globals().calls.values()), [
            "警频~n~Dispatch", "天气~n~Weather~n~Report   ", 2, "天气~n~Weather report", 1, 3,
        ])


if __name__=='__main__':
    unittest.main()
