"""Original layered source branches with synthetic timers and decoder cursors."""
import unittest
import struct
from math import floor
from test_control_logic import x86_const
from test_control_logic import Game
import test_node_native


def fp(value):
    return struct.unpack('<I',struct.pack('<f',value))[0]


class LayerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.g=Game()

    def setup_voice(self,available=256):
        pages=(0x78fe0,0x79000,0x4f5f2f0,0x4f4f9c0,0x524a00,0x525000,0x4ee89c0,
               0x4f2a520,0x55cbed0,0x4f4fa2e+0x120bf5e,0x65f4ad0)
        m=test_node_native.DecoderReadTests.setup_ring(self,5,100,available,pages=pages)
        self.voice=v=0x72000
        m.put(v+0xc2,'BBB',3,1,0)
        m.put(v+0xc8,'BBB',1,0,0)
        m.put(v+0x113,'B',1)
        m.put(v+0x30,'Q',self.dec)
        m.put(v+0x30+0x26,'H',1000)
        return m

    def test_parent_clock_can_advance_without_voices(self):
        m=self.setup_voice()
        n=0xa0000
        self.assertEqual(m.get(m.base+0x65f4ad0,'Q'),m.base+0x4f2a520)
        self.assertEqual(m.get(m.base+0x65f4ad0+0x88,'Q'),m.base+0x55cbed0)
        m.put(n+8,'4H',*([0xffff]*4))
        m.put(n+0x1e8,'II',1,2560)
        m.put(n+0x10c,'I',0)
        self.assertEqual(m.call(0x4f2a520,n)&255,1)
        self.assertEqual(m.call(0x55cbed0,n),2816)
        self.assertEqual(m.get(n+0x1e8),2)
        self.assertEqual(m.call(0x4f2a520,n)&255,0)
        self.assertEqual(m.call(0x55cbed0,n),2816)
        self.assertEqual(m.get(self.cursor),100)

    def test_rotation_preserves_identity(self):
        m=self.setup_voice()
        v=self.voice
        for size in (1,2,3):
            m.put(v+0xc2,'B',size)
            m.call(0x4ee8c64,end=0x4ee8a26,RDI=v,RBX=size-1)
            self.assertEqual((m.get(v+0xc3,'B'),m.get(v+0xc4,'B')),(0,size-1))
            for slot in range(size):
                loc=v+slot*0x30
                m.put(loc+0x28,'B',0x11)
                m.call(0x78fe0,v)
                self.assertEqual((m.get(v+0xc3,'B'),m.get(v+0xc4,'B')),((slot+1)%size,slot))
                self.assertEqual(m.get(loc+0x28,'B')&7,6)
                self.assertEqual(m.get(v+0x30,'Q'),self.dec)
                self.assertEqual(m.get(self.cursor),100)

    def test_local_gate(self):
        m=self.setup_voice()
        v=self.voice
        self.assertEqual(m.call(0x4f5f2f0,v)&255,1)
        m.put(v+0x56,'H',0)
        self.assertEqual(m.call(0x4f5f2f0,v)&255,0)
        m.put(v+0x56,'H',1)
        m.put(v+0xc9,'B',1)
        self.assertEqual(m.call(0x4f5f2f0,v)&255,0)
        m.put(v+0x58,'B',1)
        m.call(0x4f5f2f0,v,end=m.get(m.base+0x65f4fc0+0x28,'Q')-m.base)
        self.assertEqual(m.reg('RCX'),self.dec)
        m.put(v+0xc8,'B',0)
        self.assertEqual(m.call(0x4f5f2f0,v)&255,0)

    def scalar_segment(self,begin,end,expected,**outputs):
        # Unicorn does not support FMA and sometimes aliases VEX source 1 to the destination.
        # Check disassembly, supply exact scalar results for this fixture, retain all other state.
        m=self.m
        self.assertEqual(m.reg('RIP'),m.base+begin)
        self.assertEqual([op+' '+args for _,_,op,args in self.g.instructions(begin,end-begin)],expected)
        for name,value in outputs.items():
            m.cpu.reg_write(getattr(x86_const,'UC_X86_REG_'+name),value)

    def test_local_time_without_decoder(self):
        m=self.setup_voice()
        v=self.voice
        m.put(v+0xc8,'B',0)
        m.put(0x10f008+0x28,'f4xf',0.5,1/1024)
        self.assertEqual(m.get(m.base+0x4f4fa2e+0x120bf5e,'f'),256.)
        m.call(0x4f4f9c0,v,R9=4,end=0x4f4fa21)
        pos=m.reg('RAX')+m.get(m.reg('RSP')+0x90,'f')+256*m.get(m.reg('RSP')+0x98,'f')
        self.scalar_segment(0x4f4fa21,0x4f4fa3d,[
            'vaddss xmm1, xmm2, xmm1','vfmadd231ss xmm1, xmm0, dword ptr [rip + 0x120bf5e]',
            'vroundss xmm0, xmm1, xmm1, 9','vcvttss2si rax, xmm0','vsubss xmm0, xmm1, xmm0'],
            RAX=floor(pos),XMM0=fp(pos-floor(pos)))
        m.cpu.emu_start(m.base+0x4f4fa3d,m.base+0x4f4fa21,count=20)
        self.assertEqual(m.reg('RIP'),m.base+0x4f4fa21)
        self.assertEqual((m.get(v+0xb0),m.get(v+0xac,'f')),(4,0.75))
        self.assertEqual(m.get(self.cursor),100)

    def test_current_request_can_exceed_commit(self):
        for have in (0,10,128):
            m=self.setup_voice(2*have)
            v=self.voice
            m.put(0x80000+0x68,'Q',self.dec)
            m.put(v+0x30+0x1c,'I',50)
            # floor(0.125 * 1000) - 50 = 75. Supply the available count at this branch.
            m.call(0x524ec5,end=0x524f2e,R13=v,RBX=0x80000,RSI=1,
                   XMM8=fp(0.125),XMM0=fp(1000),RAX=have)
            self.assertEqual(m.get(v+0x30+0x1c),125)
            self.assertEqual(m.get(self.cursor),100+2*min(75,have))
            self.assertEqual(m.get(self.cursor+8),2*max(0,have-75))

    def test_previous_slot_separate(self):
        m=self.setup_voice(20)
        v=self.voice
        m.put(v+0x26,'H',1000)
        m.put(v+0x1c,'I',50)
        m.put(v+0xac,'f',0.0625)
        m.put(v+0xf4,'f',0.0625)
        m.put(v,'Q',self.dec)
        m.put(v+0x30,'Q',0)
        m.put(0x80000+0x88,'Q',self.dec)
        m.call(0x5251c2,end=0x5251fb,R12=v,RBX=0x80000)
        self.assertEqual(m.reg('XMM1'),fp(0.125))
        self.assertEqual(m.reg('XMM0'),fp(1000))
        self.scalar_segment(0x5251fb,0x5251ff,['vmulss xmm8, xmm1, xmm0'],XMM8=fp(0.125*1000))
        m.cpu.emu_start(m.base+0x5251ff,m.base+0x525284,count=400)
        self.assertEqual(m.reg('RIP'),m.base+0x525284)
        self.assertEqual(m.get(v+0x1c),125)
        self.assertEqual(m.get(v+0x30+0x1c),0)
        self.assertEqual(m.get(self.cursor),120)

    def test_zero_levels_route_to_cursor_helper(self):
        m=self.setup_voice()
        v=self.voice
        m.put(0x80068,'Q',self.dec)
        m.put(0x80088,'Q',0x90000)
        for current,previous,dual,expected in ((1,0,0,None),(0,1,0,None),
                                               (0,0,0,self.dec),(0,0,1,0x90000)):
            m.put(v+0xa8,'f',previous)
            m.call(0x524f2e,end=0x4e626e0 if expected else 0x52509c,R13=v,R14=dual,
                   RBX=0x80000,XMM6=fp(current),XMM15=0)
            if expected:
                self.assertEqual((m.reg('RDX'),m.reg('R8D')),(expected,1-dual))

    def test_silent_consumption_branch(self):
        for available in (0,10,128):
            m=self.setup_voice(2*available)
            v=self.voice
            m.put(0x10f008+0x28,'f4xI',1/1024,64)
            # floor(1000*(1/8+64/1024)) - floor(1000/8) = 62.
            m.call(0x4e626e0,v,self.dec,R8=1,XMM3=fp(0.125),end=0x4e62723)
            scale=m.get(v+0x56,'H')
            step=m.get(m.reg('RSP')+0x70,'f')*m.get(m.reg('RSP')+0x78)
            self.scalar_segment(0x4e62723,0x4e62748,[
                'vfmadd132ss xmm2, xmm3, dword ptr [rsp + 0x70]',
                'vmulss xmm1, xmm0, xmm3','vroundss xmm1, xmm1, xmm1, 9',
                'vcvttss2si r15, xmm1','vmulss xmm0, xmm2, xmm0',
                'vroundss xmm0, xmm0, xmm0, 9','vcvttss2si rbx, xmm0'],
                R15=floor(scale*0.125),RBX=floor(scale*(0.125+step)))
            m.cpu.emu_start(m.base+0x4e62748,m.base+0x4e62723,count=400)
            self.assertEqual(m.reg('RIP'),m.base+0x4e62723)
            self.assertEqual(m.get(self.cursor),100+2*min(62,available))
            self.assertEqual(m.get(v+0x30+0x1c),min(62,available))


if __name__=='__main__':
    unittest.main()
