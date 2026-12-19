"""GTA 1.0.2.1, synthetic bus objects and original branch instructions only."""
import unittest
from test_control_logic import AudioMachine, Game


class Downstream(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.g = Game()

    def setUp(self):
        self.m = m = AudioMachine(self.g, [
            0x4e59680, 0x4e59f10, 0x4e5a126, 0x4dccae0, 0x526735d,
            0x4eeec80, 0x40870, 0x4e4c9d0, 0x4e5b6d0])
        for page in [0xa924000, 0x9ac8000]:
            m.cpu.mem_map(m.base + page,4096)
        self.mix, self.fe, self.pos = 0x20000, 0x70000, 0x70820
        m.put(m.base+0xa924088,'Q',self.mix)
        m.put(self.mix+0x14,'IQ',2,self.fe)
        self.edge = m.base+0x9ac81c0
        m.put(self.edge+0x18,'H',0)
        m.put(self.pos+0x7c8,'I',1)
        m.put(self.pos+0x428,'H',0)
        m.put(self.pos+0x80c,'B',1)

    def test_incoming_edge_and_idle_counter(self):
        m,fe,pos=self.m,self.fe,self.pos
        # The upstream's idle byte matters even if there are no input sends.
        for idle, sends, skip in [(1,0,1),(0,0,0),(1,1,0)]:
            m.put(fe+0x80a,'B',idle)
            m.put(pos+0x7dc,'I',sends)
            self.assertEqual(m.call(0x4e597a0,pos)&255,skip)
        m.put(pos+0x7dc,'I',0)
        m.put(pos+0x80a,'B',1)
        m.put(pos+0x7c4,'I',1)
        # First idle round remains within the budget. On the next round,
        # the idle shortcut can set +802 too, without mixing an input.
        m.call(0x4e59680,pos,end=0x4e596e6)
        self.assertEqual(m.get(pos+0x7f0),1)
        m.call(0x4e59680,pos)
        self.assertEqual((m.get(pos+0x802,'B'),m.get(pos+0x80a,'B')),(1,1))
        m.put(fe+0x80a,'B',0)
        m.call(0x4e59680,pos,end=0x4e59ee0)
        self.assertEqual(m.get(pos+0x7f0),0)
        self.assertEqual([m.reg(r) for r in ('RCX','RDX','R8')],[fe,pos,self.edge])

    def test_control_and_unity_sum(self):
        m=self.m
        for disabled, stop in [(1,0x40a7f),(0,0x408e1)]:
            m.call(0x4eeec80,0x90000,0x6c,R8=disabled)
            m.call(0x408d4,0x90000,end=stop)
        m.call(0x4e59efb,self.fe,self.pos,R8=self.edge,end=0x4e59f21)
        m.put(self.edge+0x14,'H',585)
        m.call(0x4e5a0b1,R8=self.edge,end=0x4e5a0b9)
        self.assertEqual(m.call(0x4e4c9d0,585),m.base+0x9ab81c0+64*585)
        m.put(self.edge+0x14,'H',65535)
        m.call(0x4e5a0b1,R8=self.edge,end=0x4e5a137)
        self.assertEqual(self.g.u(self.g.offset(0x4e5a140+0x116cd98),'f'),1.)
        for address in (0x4e5ca5c,0x4e5bf91):
            self.assertEqual(next(self.g.instructions(address,12))[2],'vaddps')
        self.assertEqual(next(self.g.instructions(0x4dce0f7,12))[2],'vfmadd213ps')

    def test_post_bus_zero(self):
        m=self.m
        for offset in (0x3ceba,0x3cebb,0x3cdfa):
            m.put(self.mix+offset,'B',1)
            m.call(0x526735d,RSI=self.mix,end=0x52673af)
            m.put(self.mix+offset,'B',0)
        m.call(0x526735d,RSI=self.mix,end=0x5267720)
        self.assertEqual(m.reg('RCX'),self.mix+0x3ced0)
        arg=m.reg('RDX')
        self.assertEqual(m.get(arg+8,'Q'),self.fe)  # bus 0 here
        m.put(self.fe+0x7d0,'I',16)
        m.put(0x10f008+0x48,'Q',arg)
        for buf,stop in [(1,0x5267849),(0xffff,0x5267c9d)]:
            m.put(self.fe+0x628+30,'H',buf)
            m.call(0x5267807,RBX=0,end=stop)
        for addr,op in [(0x5267956,'vmaxps'),(0x526795a,'vminps')]:
            self.assertEqual(next(self.g.instructions(addr,12))[2],op)
        for addr,value in [(0x526793e+0xd5f60a,-1.),(0x5267947+0xd5f591,1.)]:
            self.assertEqual(self.g.u(self.g.offset(addr),'f'),value)

    def test_meter_not_a_gain(self):
        g=self.g
        self.assertEqual(next(g.instructions(0x4e5f20b,8))[3],'0x5f408a0')
        imp=g.offset(g.u(g.offset(0x5f408a6+0x853dea),'Q'))+2
        self.assertEqual(g.m[imp:imp+7],b'log10f\0')
        for addr,value in [(0x4e5a388+0x1301a04,187.5),(0x4e5f218+0x12fa9b8,10.),
                           (0x4e5f221+0x1324abb,-.691),(0x4e5f229+0x12fbcd7,-100.)]:
            self.assertAlmostEqual(g.u(g.offset(addr),'f'),value,places=5)
        self.assertIn('[r12 + 0xa3a4]',next(g.instructions(0x4e5f22d,10))[3])


class ReceiverMath(unittest.TestCase):
    def test_unknown_and_parallel_receivers(self):
        from scanner_downstream import direct_ceiling, POS, SFX
        def row(a,b,rms):
            return dict(dest=SFX,links=[[POS,1,1.0]],gains=([a,b]+[0]*14)*2,rms=rms)
        self.assertIsNone(direct_ceiling([]))
        self.assertIsNone(direct_ceiling([row(1,0,-1)]))
        self.assertIsNone(direct_ceiling([row(1,0,.2), row(0,1,None)]))
        self.assertAlmostEqual(direct_ceiling([row(1,0,.2),row(0,1,.3)]),.3)
        self.assertAlmostEqual(direct_ceiling([row(1,0,.2),row(1,0,.3)]),.5)
        a=row(.05,0,.2)
        a["gains"][16]=.6
        self.assertAlmostEqual(direct_ceiling([a]),.12)
        a["links"].append([POS,1,1.0])
        self.assertIsNone(direct_ceiling([a]))


if __name__=='__main__':
    unittest.main()
