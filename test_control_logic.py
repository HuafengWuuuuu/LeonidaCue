"""Selected unmodified audio instructions against synthetic slots, no running game."""
import struct
import unittest
import sys
from audio_index import Game
sys.path.insert(0,'build/emulator')
from unicorn import Uc, UC_ARCH_X86, UC_MODE_64
from unicorn import x86_const

class AudioMachine:
    # Simulated memory is disjoint from the read-only PE mapping.
    def __init__(self, image, pages):
        self.cpu=Uc(UC_ARCH_X86,UC_MODE_64)
        self.base=image.base
        self.cpu.mem_map(0x10000,0x100000)
        for page in {r&~4095 for r in pages}:
            self.cpu.mem_map(self.base+page,4096)
            pos=image.offset(page)
            self.cpu.mem_write(self.base+page,image.m[pos:pos+4096])

    def put(self,address,fmt,*values):
        self.cpu.mem_write(address,struct.pack('<'+fmt,*values))

    def get(self,address,fmt='I'):
        return struct.unpack('<'+fmt,self.cpu.mem_read(address,struct.calcsize('<'+fmt)))[0]

    def reg(self,name):
        return self.cpu.reg_read(getattr(x86_const,'UC_X86_REG_'+name))

    def call(self,start,rcx=0,rdx=0,end=None,*,limit=500,**args):
        stop=self.base+end if end is not None else 0x10100
        self.put(0x10f008,'Q',stop)
        for name,value in dict(RSP=0x10f008,RCX=rcx,RDX=rdx,**args).items():
            self.cpu.reg_write(getattr(x86_const,'UC_X86_REG_'+name),value)
        self.cpu.emu_start(self.base+start,stop,count=limit)
        if self.reg('RIP')!=stop:raise AssertionError((hex(start),hex(self.reg('RIP'))))
        return self.reg('RAX')

class ControlTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.image=Game()

    def setUp(self):
        self.m=AudioMachine(self.image,(
            0x17e1b90,0x7cf80,0x51d3c80,0x7abd0,0x7ba80,0x4da4540,
            0x4e38520,0x4ddb170,0x4e37e50,0x4da9610,0x4e38600,
            0x34fb2,0x35003,0x4eee430,0x4da4590,0x4e38ea0,0x4e38230,
            0x4d9f670,0x4da45a0,0x4da4560))
        for page in (0xa924000,0x9af2000,0x9ae9000,0x65f4000):
            self.m.cpu.mem_map(self.m.base+page,4096)
        self.mix=0x20000
        self.pool=self.mix+0x1660
        self.node=0x90000
        self.m.put(self.m.base+0xa924088,'Q',self.mix)
        self.m.put(self.m.base+0x9af29f8,'QII',self.node,1,512)

    def test_allocate_pause_and_decrement(self):
        m,p=self.m,self.pool
        m.put(p+0x3010,'III',256,0,0)
        self.assertEqual(m.call(0x17e1b90,p)&65535,65535)
        m.put(p+0x3018,'I',1)
        m.put(p+0x3020,'QQ',0x80000,0x81000)
        m.put(0x80000,'I',1)
        m.put(0x81000,'H',204)
        slot=p+0x3030+204*0x468
        self.assertEqual(m.call(0x51d3c80,p,204),0)
        self.assertEqual(m.call(0x17e1b90,p)&65535,204)
        self.assertEqual(m.get(slot+0x45e,'H'),204)
        self.assertEqual(m.get(slot+0x454),1)
        self.assertEqual(m.get(slot+0x460,'B'),1)
        self.assertEqual(m.call(0x51d3c80,p,204),slot)
        self.assertEqual(m.call(0x51d3c80,p,205),0)
        for value in [1,0,9]:
            m.call(0x7abd0,slot,2,R8=value)
            self.assertEqual(m.call(0x4e38ea0,204)&255,int(bool(value)))
        self.assertEqual(m.call(0x4e38ea0,65535)&255,0)
        m.call(0x7abd0,slot,6,R8=203)
        self.assertEqual(m.get(slot+0x454),1)
        m.call(0x7abd0,slot,6,R8=204)
        self.assertEqual(m.get(slot+0x454),0)
        self.assertEqual(m.get(slot+0x460,'B'),1) # reclamation is a separate pass
        m.call(0x7abd0,slot,6,R8=204)
        self.assertEqual(m.get(slot+0x454),0)

    def test_scheduled_tick_and_offset(self):
        m,p=self.m,self.pool
        tick=self.mix+0x1548
        m.put(tick,'I',64)
        for index,due,off,expected in [(767,65,0,0),(767,64,2,1),(4,63,0x8002,1),
                                        (0,1,0x7fff,0),(768,1,0,0)]:
            if index<768:m.put(p+0x608+8*index,'IHH',due,off,0)
            m.call(0x4da4560,index,0x80000)
            t=m.get(0x80000)
            phase=m.get(0x80004,'H')
            self.assertEqual(m.call(0x4da4540,t,phase)&255,expected)
        self.assertAlmostEqual(self.image.u(self.image.offset(0x4da43f7+0x13d8919),'d'),256/48000)
        self.assertAlmostEqual(self.image.u(self.image.offset(0x4da44ff+0x13d8339),'d'),1/48000)

    def test_bound_and_unbound_node_dispatch(self):
        m,n=self.m,self.node
        table=m.base+0x65f4e20
        # Only copy the two entries read by the actual dispatch.
        for i,entry in enumerate((0x34eb0,0x4e38230)):
            original=self.image.u(self.image.offset(0x65f4e20+i*8),'Q')
            self.assertEqual(original,m.base+entry)
            m.put(table+8*i,'Q',original)
        m.put(n,'Q',table)
        for first,target in [(0,0x34eb0),(254,0x34eb0),(65535,0x4e38230)]:
            m.put(n+8,'H',first)
            m.call(0x4e37e50,0,end=target)
            self.assertEqual(m.reg('RCX'),n)
        m.put(n+0xf4,'I',2)
        self.assertEqual([m.call(0x4e38520,n)&255 for _ in range(3)],[0,0,1])

    def test_independent_pause_checks(self):
        m,n=self.m,self.node
        for flags,channel,control,halt in [(3,0,0,True),(0,1,0,True),(1,0,1,True),(2,0,0,False)]:
            m.put(n+0x34,'HBBB',8,0,7,flags)
            m.put(self.mix+0x3ce10+7,'B',channel)
            m.put(self.pool+0x3030+8*0x468+0x460,'BBB',1,0,control)
            m.put(n+0xd0,'I',123)
            m.call(0x34fb2,end=0x351bc if halt else 0x35012,RSI=n)
            self.assertEqual(m.get(n+0xd0),0xffffffff if halt else 123)

    def test_node_commands(self):
        m,n=self.m,self.node
        table=0x4eedb62+0x1879626
        self.assertEqual([table+self.image.u(self.image.offset(table+4*i),'i') for i in (0,7,8)],
                         [0x4eedbc1,0x4eedbfc,0x4eedc1e])
        m.put(n+0x117,'B',1)
        m.call(0x4eee430,n)
        self.assertEqual(m.get(n+0xc0),1)
        self.assertEqual(m.get(n+0x117,'B'),0)
        m.call(0x4eee370,n)
        self.assertEqual(m.get(n+0x118,'B')&2,2)

    def test_repeat_and_finish(self):
        m,n=self.m,self.node
        # Execute the counter-wrap loop only after a valid repeat has been selected.
        for pos,expected in [(960,240),(1000,280),(2401,241)]:
            m.call(0x4e38792,end=0x4e386ad,RDI=n,RBX=pos,RBP=960,R14=-720)
            self.assertEqual(m.get(n+0xac),expected)
        for flag in [0,1]:
            m.put(n+0xac,'I',1000)
            m.call(0x4e38709,end=0x4e386ad,RDI=n,RBX=flag,RSI=256)
            self.assertEqual(m.get(n+0x117,'B')&1,flag)

    def test_stereo_progress_without_output(self):
        # Begin at the 48k shortcut after checking effective rate. Both paths
        # reach the same counter update. No claim of audible output.
        m,n=self.m,self.node
        m.put(n+0x78,'H',2)
        m.put(n+0xac,'I',96000)
        m.put(n+0x114,'I',32)
        m.call(0x4e382fd,end=0x4e383f2,RSI=n,RBX=48000)
        self.assertEqual(m.reg('R8'),224)
        m.call(0x4e38371,end=0x4e38600,RSI=n,R8=224,rcx=2,rdx=224)
        self.assertEqual(m.reg('RDX'),448)
        self.assertEqual(m.reg('R9')&255,1)
        m.put(n+0xd0,'I',0xffffffff)
        m.put(self.mix+0x1548,'I',72)
        m.put(n+0x40,'Q',2**32-2)
        m.call(0x4e38616,n,448,end=0x4e38642)
        self.assertEqual(m.get(n+0xac),96448)
        self.assertEqual(m.get(n+0x40,'Q'),2**32+446)
        self.assertEqual(m.get(n+0xd0),72)

if __name__=='__main__':
    unittest.main()
