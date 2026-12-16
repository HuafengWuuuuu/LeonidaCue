"""Static initialization and branch-level tests for the two scanner buses."""
import struct
import unittest

from test_control_logic import Game,AudioMachine


def bits(value):
    return struct.unpack('<I',struct.pack('<f',value))[0]


class ScannerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.g=Game()

    def setUp(self):
        self.m=m=AudioMachine(self.g,(0x840aa0,0x8440c0,0x2a9c2e0,0x5cb2830,0x5cb1ab0,0x180e2b0,0x5271650,0x4dcbb90,
             0x4eed290,0x4eee490,0x6767128,0x7ee40,0x20cdde0,0x4dccae0,0x4eef150,
             0xb99f80,0xb9a000,0x4da28f0,0x4ea5f40,0x4ea6020,0x4daf1a0,0x4ea5f69+0x1120fe7))
        for page in (0xaa36000,0xaa34000,0xa924000,0x7c33000,0x9ac8000):
            m.cpu.mem_map(m.base+page,4096)
        self.mix=0x20000
        self.src=0x40000
        self.dst=self.src+0x820
        m.put(m.base+0xa924088,'Q',self.mix)
        m.put(self.mix+0x14,'IQ',2,self.src)
        m.put(m.base+0xaa36930,'H',22)
        m.put(m.base+0xaa3692e,'H',11)

    def test_names_loop_and_connections(self):
        m=self.m
        for addr,name in ((0x677b993,'ScannerPos'),(0x6787dfd,'ScannerFE'),
                          (0x67850e4,'SpchDsp_%d'),(0x5cb1b63+0xacf1ab,'Speech')):
            off=self.g.offset(addr)
            self.assertEqual(self.g.m[off:off+len(name)+1],name.encode()+b'\0')
        m.call(0x5cb2ce0,end=0xb8000)
        self.assertEqual(m.reg('RDX'),m.base+0x67850e4)
        self.assertEqual(m.reg('R8D'),0)
        m.call(0x5cb2e99,end=0x5cb2ea6,RSI=7)
        m.call(0x5cb2e99,end=0x5cb2d0e,RSI=6)
        m.call(0x5cb2d6a,end=0x180e2b0,R12=m.base+0xaa282e0,RSI=7,
               R15=self.src,RAX=9,RBP=0xffff)
        self.assertEqual(m.get(m.base+0xaa34696+2*7,'H'),9)
        self.assertEqual((m.reg('RCX'),m.reg('EDX'),m.reg('R8B'),m.reg('R9B')),
                         (self.src,11,1,1))
        m.call(0x5cb29cb,end=0x180e2b0,RAX=15,RSI=self.src,R14=0xffff)
        self.assertEqual(m.get(m.base+0xaa3692e,'H'),15)
        self.assertEqual((m.reg('RCX'),m.reg('EDX')),(self.src,22))
        m.call(0x5cb288f,end=0x180e2b0,RAX=1,RSI=self.dst)
        self.assertEqual(m.get(m.base+0xaa36930,'H'),1)
        targets=[]
        for a,size,k,op in self.g.instructions(0x5cb2ce0):
            if k=='movsx' and op.startswith('edx, word ptr [rip + '):
                targets.append(a+size+int(op.split(' + ')[1][:-1],16))
        self.assertEqual(targets,[0xaa3692e,*range(0xaa341b8,0xaa341c8,2)])
        m.call(0x5cb1bae,end=0x180e2b0,RSI=self.src)
        self.assertEqual(m.reg('EDX'),0)

    def test_link_direction_and_limits(self):
        m=self.m
        cmd=0x50000
        m.put(cmd,'I',0x8000040)
        m.put(cmd+0x18,'IBB',1,1,1)
        m.call(0x5271650,0,cmd,end=0x4dcbb90)
        self.assertEqual(m.get(cmd),0x8000041)
        m.call(0x4eed290,self.mix,cmd,end=0x4eeeac6)
        self.assertEqual((m.reg('RDI'),m.reg('RBX')),(self.src,self.dst))
        m.call(0x4eeeae2,end=0x7ee40,RSI=cmd,RDI=self.src,RBX=self.dst)
        self.assertEqual((m.reg('RCX'),m.reg('RDX'),m.reg('R8B'),m.reg('R9B')),
                         (self.src,self.dst,1,1))
        self.assertEqual(m.call(0x4eef150,self.src,self.dst),1)
        m.put(self.src+0x7cc,'I',16)
        m.call(0x7ee40,self.src,self.dst,end=0x7f000)
        m.put(self.dst+0x7c8,'I',95)
        self.assertEqual(m.call(0x20cdde0,self.dst,3,R8=1)&255,1)
        self.assertEqual(m.get(self.dst+0x428+95*2,'H'),3)
        self.assertEqual(m.get(self.mix+0x1558,'B'),1)
        self.assertEqual(m.call(0x20cdde0,self.dst,4,R8=1)&255,0)
        m.put(self.src+0x7cc,'I',0)
        m.call(0x7efb6,end=0x7efc9,RSI=self.src,RBP=3,RBX=1)
        self.assertEqual(m.get(self.src+0x4e8,'H'),3)
        self.assertEqual(self.g.u(self.g.offset(0x7efd2+0x5f47f06),'f'),1.)

    def test_speech_dsp_pool_keys(self):
        m=self.m
        pool=m.base+0xaa368e8
        slots=0x77000
        m.put(pool,'IIIIQQQHH',8,0,0,0,0x73000,0x74000,slots,0,8)
        for i in range(8):
            m.put(0x73000+4*i,'I',i)
            m.call(0x5cb2e8a,end=0x5cb2e99,R14=pool,R15=self.src+i*0x820,RSI=i)
            row=slots+0x28*i
            self.assertEqual(m.get(row,'Q'),self.src+i*0x820)
            self.assertEqual(m.get(row+0x10),0x6b+i)
            self.assertEqual(m.get(row+0x18),i)
        self.assertEqual(m.get(pool+8),8)
        req=0x90000
        m.put(req+0xa30,'I',101)
        for i in (1,2):
            m.put(req+0xa38,'I',i)
            m.call(0x2a9c36e,end=0x2a9c37e,RBX=req,RAX=202)
            self.assertEqual((m.reg('RCX'),m.reg('EDX'),m.reg('R8D')),(pool,101,202))
            self.assertEqual(m.call(0x840aa0,pool,101,R8=202),slots)
            self.assertEqual(m.get(slots+0x1c,'B'),i)
        self.assertEqual(m.get(pool+4),1)
        self.assertEqual(m.call(0x840aa0,pool,101,R8=203),slots+0x28)
        self.assertEqual(m.call(0x840aa0,pool,102,R8=202),slots+0x50)
        for i in range(3,8):
            self.assertEqual(m.call(0x840aa0,pool,0,R8=202),slots+0x28*i)
        self.assertEqual(m.call(0x840aa0,pool,0,R8=202),0)
        self.assertEqual(m.call(0x840aa0,pool,101,R8=202),slots)

    def test_selector_and_request_fields(self):
        m=self.m
        m.put(m.base+0x7c331c8,'Q',0x80000)
        for flag in range(8):
            m.put(0x80003,'B',flag)
            selector=m.call(0x4da28f0,0x40003)&255
            self.assertEqual(selector,int(flag&3==2))
        self.assertEqual(m.call(0x4da28f0,0x1ffff)&255,0)
        m.call(0xb9a28c,end=0xb9a2b5,R14=0x60000)
        self.assertEqual(m.get(0x60382,'H'),22)
        m.call(0xb9a3b6,end=0xb9a3c6,R12=0x60000)
        self.assertEqual(m.get(0x60382,'H'),11)
        for selected,valid,stop in [(0,0,0xb9a02c),(1,0,0xb9a383),(1,1,0xb9a02c)]:
            m.call(0xb9a019,end=stop,RBX=selected,RAX=valid)

    def test_nearest_enabled_reference_point(self):
        m=self.m
        base=m.base+0xab73c40
        for page in range(0xab73000,0xab77000,4096):
            m.cpu.mem_map(m.base+page,4096)
        for group in (base,base+0x10b0):
            m.put(group+0x1080,'f',1)
            m.put(group+0x280,'I',2)
        for group,d1,d2 in ((base,12,7),(base+0x10b0,3,6)):
            m.put(group+0x1a0,'4f',d1,0,0,0)
            m.put(group+0x230,'4f',0,d2,0,0)
        m.put(0x80000,'4f',0,0,0,1)
        for active,expected in ((1,9),(0,49),(1e-6,49)):
            m.put(base+0x10b0+0x1080,'f',active)
            m.call(0x4ea5f5a,end=0x4ea5ff5,RSI=0x80000)
            self.assertEqual(m.reg('XMM6')&0xffffffff,bits(expected))

    def test_listener_and_position_gate(self):
        m=self.m
        for i in range(3):
            self.assertEqual(m.call(0x4ea6020,i),m.base+0xab73c40+i*0x10b0 if i<2 else 0)
        for dist2,sel,live,allow in [(24,0,0,True),(25,0,0,True),(26,0,0,False),
                                     (24,1,0,False),(24,0,1,False)]:
            m.put(0x70020,'Q',0x71000)
            m.put(0x71014,'f',5)
            m.call(0xb99fda,end=0xb99ff6,RSI=0x70000,XMM0=bits(dist2))
            self.assertEqual(m.reg('R13B'),int(dist2>25))
            m.call(0xb99ffb,end=0xb9a266 if allow else 0xb9a00d,RAX=live,RBX=sel,
                   R13=m.reg('R13B'))
        m.put(0x71000,'4f',3,4,0,999)
        m.put(0x72000,'4f',0,0,0,0)
        m.call(0x4daf250,0x71000,0x72000)
        self.assertEqual(m.reg('XMM0')&0xffffffff,bits(25))

if __name__=='__main__':
    unittest.main()
