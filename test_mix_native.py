"""Native mixer gates and bus relationships. Only simulated control data, no samples."""
import unittest
from test_control_logic import AudioMachine, Game


class MixTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.g=Game()

    def setUp(self):
        self.m=m=AudioMachine(self.g,(0x4dcc370,0x4dccc10,0x4e59680,0x4e5a000,
                                     0x4e4c8a0,0x4eef1e0,0x6d8da0,0x6d9000))
        for page in (0xa924000,0x9ac8000,0xaa34000,0xaa36000):
            m.cpu.mem_map(m.base+page,4096)
        self.mix=0x20000
        self.inputs=0x30000
        self.bus=0x40000
        self.dest=self.bus+0x820
        self.link=m.base+0x9ac81c0+0x20*3
        self.send=0x60000
        m.put(m.base+0xa924088,'Q',self.mix)
        m.put(self.mix+0x14,'IQ',2,self.bus)
        m.put(self.mix+0x28,'Q',self.inputs)
        m.put(self.inputs+0x234,'I',1)
        m.put(self.inputs+0x240,'Q',self.send)
        m.put(self.send+0x80,'H',0x8003)
        m.put(self.link+0x18,'I',1<<16|1<<24)

    def test_link_encoding_and_gain_slots(self):
        m=self.m
        m.put(0x61000,'Q',21)
        m.put(0x62000,'Q',42)
        for first in (0,1):
            for second in (0,1):
                m.put(0x10f008+0x28,'QQQQQQ',first,second,7,8,0x61000,0x62000)
                m.call(0x4eef1e0,self.link,4,R8=9,R9=6)
                self.assertEqual(m.get(self.link,'Q'),21)
                self.assertEqual(m.get(self.link+8,'Q'),42)
                self.assertEqual(m.get(self.link+0x14),7|(8<<16))
                self.assertEqual(m.get(self.link+0x18),
                                 4|(9<<16)|(5<<24)|(first<<31)|(second<<30))
        self.assertEqual(m.call(0x4e4c9d0,7),m.base+0x9ab81c0+7*64)
        self.assertEqual(self.g.u(self.g.offset(0x4e5a140+0x116cd98)),0x3f800000)
        self.assertEqual(self.g.u(self.g.offset(0x4dcca54+0x11fa4bc)),0x80000000)

    def test_bus_pass_order(self):
        m,x=self.m,self.mix
        m.put(x+0x14e8,'I',2)
        m.put(x+0x12d8,'II',1,0)
        m.put(x+0x154c,'i',2)
        m.put(self.dest+0x7e4,'I',1)
        m.put(self.bus+0x7e4,'I',2)
        m.call(0x6d8fab,end=0x4e59680,RSI=x,RBP=8)
        self.assertEqual((m.reg('RCX'),m.reg('R14D')),(self.dest,1))
        m.call(0x6d9072,end=0x4e59680,RSI=x,RBP=8,RBX=self.dest,RDI=0,R14=1)
        self.assertEqual((m.reg('RCX'),m.reg('R14D')),(self.bus,2))
        m.put(x+0x154c,'i',-1)
        m.call(0x6d8fab,end=0x6d90c3,RSI=x,RBP=8)

    def test_dest_and_stages(self):
        m=self.m
        m.put(self.dest+0x7e4,'i',-1)
        m.call(0x4dcc8f0,self.inputs,0x70000,end=0x4dcca24,R8=0)
        self.assertEqual(m.reg('RAX'),self.dest)
        self.assertEqual(m.reg('R15'),self.link)
        m.put(self.dest+0x7e4,'i',2)
        m.call(0x4dcc8f0,self.inputs,0x70000,end=0x4dcc970,R8=0)
        self.assertEqual(m.reg('R14'),self.dest)

    def test_incoming_route(self):
        m=self.m
        m.put(self.dest+0x7c8,'I',1)
        m.put(self.dest+0x428,'H',3)
        m.call(0x4e598d0,self.dest,end=0x4e59ee0)
        self.assertEqual((m.reg('RCX'),m.reg('RDX'),m.reg('R8')),
                         (self.bus,self.dest,self.link))
        for idle,expected in ((0,0),(1,1)):
            m.put(self.bus+0x80a,'B',idle)
            self.assertEqual(m.call(0x4e597a0,self.dest)&255,expected)
        m.put(self.dest+0x7dc,'I',1)
        self.assertEqual(m.call(0x4e597a0,self.dest)&255,0)

    def test_upstream_eligibility(self):
        m,b=self.m,self.bus
        for conditional,direct,count,links,ok in (
                (0,0,0,0,True),(1,0,0,0,False),(1,1,0,0,False),
                (1,1,1,0,True),(1,0,1,0,False),(1,0,0,1,True)):
            m.put(b+0x809,'B',conditional)
            m.put(b+0x803,'B',direct)
            m.put(b+0x7dc,'I',count)
            m.put(b+0x7c8,'I',links)
            m.call(0x4e59ee0,b,self.dest,R8=self.link,end=0x4e59f21 if ok else 0x4e5a126)

    def test_idle_grace_and_reset(self):
        m,b=self.m,self.bus
        m.put(b+0x80c,'B',1)
        m.put(b+0x7c4,'I',2)
        for i in (1,2):
            m.call(0x4e59680,b,end=0x4e598d0)
            self.assertEqual(m.get(b+0x7f0),i)
        m.call(0x4e59680,b,limit=1600)
        self.assertEqual(m.get(b+0x7f0),3)
        self.assertEqual(m.get(b+0x80a,'B'),1)
        self.assertEqual(m.get(b+0x802,'B'),1)
        m.put(b+0x7dc,'I',1)
        m.call(0x4e4c8a0,b)
        self.assertEqual(m.get(b+0x7dc),0)
        self.assertEqual(m.get(b+0x802,'B'),0)
        m.put(b+0x7dc,'I',1)
        m.call(0x4e59680,b,end=0x4e598d0)
        self.assertEqual(m.get(b+0x7f0),0)

    def test_count_precedes_final_check(self):
        m,b=self.m,self.dest
        for has_pointer,processed,pass_gate in ((0,0,False),(1,1,False),(1,0,True)):
            m.put(b+0x802,'B',processed)
            m.put(b+0x7dc,'I',0)
            m.put(0x10f008+0x38,'Q',0x70000*has_pointer)
            m.call(0x4dcc9b1,end=0x4dcca0d,R14=b,R15=self.link,RDI=self.inputs)
            self.assertEqual(m.get(b+0x7dc),1)
            self.assertEqual((m.reg('R9'),m.reg('R8'),m.reg('EDX')),(b,0x70000*has_pointer,2))
            m.call(0x4dccc10,self.inputs,2,R8=0x70000*has_pointer,R9=b,
                   end=0x4dccc3f if pass_gate else 0x4dccd29)

if __name__=='__main__':
    unittest.main()
