"""Local speech parameters -> dispatch -> decoder -> read cursor, using synthetic data only."""
import unittest
import struct
from test_control_logic import AudioMachine, Game
import test_stream_native
from unicorn import x86_const as regs


class BindingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.g=Game()

    def setUp(self):
        test_stream_native.StreamTests.setup_directory(self,(
            0x4eed290,0x4eedab0,0x4eef280,0x4eef9a0,0x4da9610,0x4ddb0d0,
            0x65f4e20,0x4eedb62+0x1879626,0x4eef3ba+0x126a806,0x4eef3c2+0x126c0d2,
            0x7ab50,0x4deca10,0x4f12bf0,0x4f12c55+0x124729f,0x4f12c8a+0x10b424e,
            0x7fc70,0x4ee95f0,0x13f3a0,0x4ed8b00,0x4fb9ae0,0x4de1390,0x4dcbb90,
            0x4e52f40,0x4f13600,0x4eee430,0x4e37e50,0x4e38000,0x4dcc370,
            0x5026b60,0x4fb9a80,0x7aa00,0x43a9e60,0x55cbe20,0x4e59e00))
        m=self.m
        for page in (0x9af2000,0x9aeb000,0x9aec000,0x9aed000):
            m.cpu.mem_map(m.base+page,4096)
        self.pool=m.base+0x9aeb630
        self.index=37
        self.node=0x90000+512*self.index
        m.put(m.base+0x9af29f8,'QII',0x90000,64,512)
        self.cmd=0xb0000

    def make_node(self):
        m,e=self.m,self.index
        m.put(self.sound+0x126,'H',e)
        m.call(0x13f3bb,end=0x4e52f40,RBX=e,RDI=self.sound+0x126,RSI=0)
        command=m.cpu.mem_read(m.reg('RCX'),8)
        self.assertEqual(struct.unpack('<II',command),(0x2000002|(e<<11),0))
        m.cpu.mem_write(self.cmd,bytes(command))
        m.call(0x4eed290,0,self.cmd)
        self.assertEqual(m.get(self.node,'Q'),m.base+0x65f4e20)
        self.assertEqual(m.get(self.pool+4),1<<5)
        self.assertEqual(m.get(self.node+0x68),0xffffffff)
        self.assertEqual(m.get(self.node+8,'H'),0xffff)

    def test_free_list_and_reuse(self):
        m,p,e=self.m,self.pool,self.index
        m.put(p+0xa0,'I',e)
        m.put(p+0xa8+e*2,'H',0x500)
        m.call(0x4ed8b0a,end=0x4ed8b47)
        self.assertEqual(m.reg('ESI'),e)
        self.assertEqual(m.get(p+0xa0),0x500)
        self.assertEqual(m.get(p+0xfa8+4*e),1)
        m.call(0x4ed8b0a,end=0x4ed8b47)
        self.assertEqual(m.reg('ESI'),0xffffffff)
        self.make_node()
        m.put(self.node+0x68,'I',0x30005)
        m.put(self.node+0xac,'I',200)
        self.make_node()
        self.assertEqual(m.get(self.node+0xac),0)

    def test_release_and_reissue(self):
        m,e,p=self.m,self.index,self.pool
        self.make_node()
        m.put(p+0xfa8+4*e,'I',1)
        m.put(p+0xa0,'II',0x500,1)
        m.put(self.cmd,'I',0x1000042|(e<<11))
        m.call(0x4eed290,0,self.cmd)
        self.assertEqual(m.get(p+0xfa8+4*e),0)
        self.assertEqual(m.get(self.node+0x118,'B')&2,2)
        self.assertEqual(m.get(p+4),32)
        m.call(0x5026b6c,end=0x5026bba,RSI=e)
        self.assertEqual(m.get(p+4),0)
        self.assertEqual(m.get(p+0xaa8+e,'B'),255)
        self.assertEqual(m.get(p+0xa4),0)
        m.call(0x4ed8b0a,end=0x4ed8b47)
        self.assertEqual(m.reg('ESI'),e)
        self.assertEqual(m.get(p+0xa4),1)

    def test_input_gate(self):
        m,e,n=self.m,self.index,self.node
        self.make_node()
        record=self.pool+0x23a8+e*16
        inp=0xd0000
        m.put(inp+0x5f4,'IHH',15,e,0)
        m.put(n+0xac,'I',54321)
        m.put(n+0xaa,'H',67)
        for accepted,mode in ((1,0),(0,1),(1,1),(0,0)):
            m.put(n+0xc0,'I',mode)
            m.call(0x4e37e8b,end=0x4e37f14,RAX=accepted,RDI=e,RSI=n)
            m.call(0x4e37f70,n,record)
            self.assertEqual(m.get(record+4),54321)
            self.assertEqual(m.get(record+8,'H'),67)
            self.assertEqual(m.get(record+12)>>19&3,mode+2*accepted)
            m.call(0x4dcc370,inp,end=0x4dcc3c4 if accepted else 0x4dcc464)
        m.put(inp+0x5f8,'H',0xffff)
        m.call(0x4dcc370,inp,end=0x4dcc3c4)
        m.put(inp+0x5f4,'I',0xffff)
        m.call(0x4dcc370,inp,end=0x4dcc464)

    def test_input_channel_mapping(self):
        m,e,n=self.m,self.index,self.node
        self.make_node()
        inp,q=0xd0000,0xe0000
        m.cpu.mem_map(m.base+0xa923000,4096)
        m.put(m.base+0xa923120,'Q',q)
        m.put(q,'IIIIQQ',4,0,2,0,q+100,q+200)
        m.put(q+100,'II',1,2)
        m.put(q+200,'II',14,31)
        m.put(n+0x68,'I',0x10005)
        m.put(n+0x78,'H',2)
        m.put(n+0xdc,'I',9000)
        m.put(n+0x114,'I',11<<17)
        for ch,buff in ((1,31),(0,14)):
            m.put(inp+0x5f8,'HH',0xffff,0xffff)
            m.call(0x4eefd4f,end=0x4eefd96,RDI=inp,RSI=ch,RBX=e,RBP=0)
            self.assertEqual(m.get(inp+0x5f8),e|(ch<<16))
            m.call(0x7aa00,inp,end=0x7aa64)
            self.assertEqual(m.get(n+8+2*ch,'H'),buff)
            self.assertEqual(m.get(inp+0x5f4),buff)
            self.assertEqual(m.get(q+4),2)
        m.put(inp+0x5fa,'H',0xffff)
        m.call(0x7aa00,inp,end=0x7ab38)
        self.assertEqual(m.get(inp+0x5b0),3)

    def test_bind_and_decode_parameters(self):
        m,n=self.m,self.node
        self.make_node()
        m.put(self.sound+0x11c,'I',5)
        m.call(0x43d29d0,self.sound,end=0x43d2a2a)
        m.call(0x43d2b3e,end=0x4e52f40,RSI=self.sound)
        command=bytes(m.cpu.mem_read(m.reg('RCX'),12))
        self.assertEqual(struct.unpack('<III',command),(0x300001a|(37<<11),0xb14f6259,0x10005))
        m.cpu.mem_write(self.cmd,command)
        m.put(0x80088,'H',48000)
        m.put(0x8009c,'BB',11,2)
        m.put(self.pool+4,'I',0)
        m.call(0x4eed290,0,self.cmd)
        self.assertEqual(m.get(n+0x68),0xffffffff)
        m.put(self.pool+4,'I',1<<5)
        m.call(0x4eed290,0,self.cmd,end=0x4f12c81,limit=1000)
        # Reproduce just the unsupported VEX broadcast of a fixed constant.
        self.assertEqual(next(self.g.instructions(0x4f12c81,9))[2:],
                         ('vbroadcastss','xmm0, dword ptr [rip + 0x10b424e]'))
        value=m.get(m.base+0x4f12c8a+0x10b424e)
        m.call(0x4f12c8a,rcx=m.reg('RCX'),end=0x4f12ccc,XMM0=value*0x1000000010000000100000001)
        self.assertEqual(m.get(n+0x68),0x10005)
        self.assertEqual(m.get(n+0x70,'Q'),0x80080)
        self.assertEqual(m.get(n+0x78,'H'),2)
        self.assertEqual(m.get(n+0xbc,'H'),48000)
        self.assertEqual(m.get(n+0x114)>>17 & 15,11)
        self.assertEqual(m.get(n+0x60,'Q'),0)
        self.assertEqual(m.get(n+0xac),0)
        m.call(0x7fc70,n,end=0x4ee95f0)
        self.assertEqual((m.reg('ECX'),m.reg('EDX'),m.reg('R8D')),(11,2,48000))
        m.call(0x7fcad,end=0x7fcb1,RAX=0xb8000,RSI=n)
        self.assertEqual(m.get(n+0x60,'Q'),0xb8000)

    def test_queue_capacity_and_zero_pair(self):
        m=self.m
        self.make_node()
        m.call(0x4fffa60,self.index,0xb14f6259,end=0x4e52f40,R8=0)
        m.cpu.mem_write(self.cmd,bytes(m.cpu.mem_read(m.reg('RCX'),12)))
        m.call(0x4eed290,0,self.cmd,end=0x4f12bf0)
        self.assertEqual(m.get(self.node+0x68),0)
        q=0xb1000
        m.put(q+8,'QIII',0xb2000,100,0,89)
        m.call(0x4dcbbd0,q,self.cmd,end=0x4dcbc9d)
        self.assertEqual(m.get(m.base+0x4dcbc9d,'B'),0xcc)
        self.assertEqual(m.get(q+0x18),89)
        m.put(q+0x18,'I',88)
        m.call(0x4dcbbd0,q,self.cmd,end=0x5f40560)
        self.assertEqual((m.reg('RCX'),m.reg('RDX'),m.reg('R8')),(0xb2000+88,self.cmd,12))


class DecoderReadTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.g=Game()

    def setup_ring(self,codec,read,avail,base=0,state=1,pages=()):
        self.m=m=AudioMachine(self.g,(0x65f4730,0x65f5018,0x55945f0,0x4d9fae0,0x4dad0c0,
           0x4e627f0,0x43aa230,0x55cbdc0,0x3521c,0x4e38600,0x4f131b0,*pages))
        self.dec=dec=0x40000
        vtable,offset={11:(0x65f4730,0x100),5:(0x65f4fc0,0x10),3:(0x65f4f30,0x10)}[codec]
        m.put(dec,'Q',m.base+vtable)
        m.put(dec+0xd0,'I',state)
        ring=dec+offset
        self.cursor=cursor=0x55000
        m.put(ring,'QII',0x56000,0,1024)
        m.put(ring+0x34,'IQ',1,cursor)
        m.put(cursor,'IIII',read,100,avail,base)
        self.node=n=0x60000
        m.put(n+0x60,'Q',dec)
        m.put(n+0x117,'B',2)
        m.put(n+0x78,'H',2)
        m.put(0x70040,'I',48)
        m.put(0x70048,'I',44)
        return m

    def until(self,stop):
        # Stand in for the external copy routine only. Observe ranges, never access media.
        m=self.m
        parts=[]
        for _ in range(3):
            if m.reg('RIP')==m.base+stop:return parts
            self.assertEqual(m.reg('RIP'),m.base+0x5f40560)
            parts.append((m.reg('RDX')-0x56000,m.reg('RCX')-0x80000,m.reg('R8')))
            sp=m.reg('RSP')
            ret=m.get(sp,'Q')
            m.cpu.reg_write(regs.UC_X86_REG_RSP,sp+8)
            m.cpu.reg_write(regs.UC_X86_REG_RAX,m.reg('RCX'))
            target=0x5f40560 if m.get(sp+8+0x48,'Q') and len(parts)==1 else stop
            m.cpu.emu_start(ret,m.base+target,count=300)
        self.fail('unexpected number of copy calls')

    def begin(self,rate=48000,stop=0x5f40560):
        self.m.call(0x3521c,end=stop,RSI=self.node,R14=self.dec,R15=128,R13=0x80000,
                    RDI=rate,RBX=0x70000)

    def test_wrapped_read(self):
        for codec in (11,5,3):
            m=self.setup_ring(codec,900,640)
            self.begin()
            self.assertEqual(m.get(self.cursor),900)
            self.assertEqual(m.get(self.cursor+8),640)
            self.assertEqual(self.until(0x4e38600),[(900,0,124),(0,124,132)])
            self.assertEqual((m.get(self.cursor),m.get(self.cursor+8)),(132,384))
            self.assertEqual((m.reg('EDX'),m.reg('R8D')),(128,88))
            self.assertEqual(m.get(self.node+0xac),0)
            if codec==5:self.assertEqual(m.get(self.dec+0x200c),128)

    def test_read_ahead_differs_from_commit(self):
        m=self.setup_ring(11,20,640)
        self.begin(32000)
        self.assertEqual(self.until(0x4e38600),[(20,0,256)])
        self.assertEqual(m.get(self.cursor),20+2*48*2)
        self.assertEqual(m.get(self.cursor+8),640-2*48*2)
        self.assertEqual((m.reg('EDX'),m.reg('R8D')),(96,88))

    def test_short_supply(self):
        for state in (1,3):
            m=self.setup_ring(11,20,60,state=state)
            self.begin(stop=0x354e7)
            self.assertEqual(m.get(self.cursor),20)
            self.assertEqual(m.get(self.cursor+8),60)
        m=self.setup_ring(11,20,60,state=2)
        self.begin()
        self.assertEqual(self.until(0x4e38600),[(20,0,60)])
        self.assertEqual(m.get(self.cursor+8),0)
        self.assertEqual(m.reg('EDX'),30)

if __name__=='__main__':
    unittest.main()
