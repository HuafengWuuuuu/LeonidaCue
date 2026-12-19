"""Offline radio selection and radio receiver association on synthetic game objects."""
import lc_paths as lc
import unittest
from audio_machine import AudioMachine, Game


class StationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.image=Game()

    def setUp(self):
        self.m=AudioMachine(self.image,(
            0x2433e78,0x262c64,0x51030a2,0x51cca70,0x4ddb170,0x4da4590,
            0x4da4540,0x5384240,0x245ca00,0x245c9d0,0x2603d0,0x4870,
            0x4da31b0,0x4de1410,0x224c3b,0x221194,0x24323a8,0x24324ba,0x4c08f49))
        for page in (0xab73000,0xa924000,0xab5c000):
            self.m.cpu.mem_map(self.m.base+page,4096)
        self.manager=0x20000
        self.station=0x40000
        self.receiver=0x50000
        self.m.put(self.m.base+0xab5cdf8,'Q',self.manager)
        self.m.put(self.m.base+0xa924088,'Q',0x70000)

    def test_receiver_return_and_transform_dispatch(self):
        import struct
        from pathlib import Path
        from unicorn.x86_const import UC_X86_REG_XMM0
        g=self.image
        start=0x4ea6040
        self.assertEqual(g.u(g.offset(0x61d96f0+0x40),'Q'),g.base+start)
        sig=(lc.PROJECT / 'src/receiver0814.hpp').read_text().split('expected[]={',1)[1].split('}',1)[0]
        guard=bytes(int(x,0) for x in sig.split(','))
        off=g.offset(start)
        self.assertEqual(guard,g.m[off:off+len(guard)])
        m=AudioMachine(g,(start,))
        r,d,t,p=0x20000,0x30000,0x40000,0x50000
        m.put(r+0x3f0,'4f',1,2,3,4)
        self.assertEqual(m.call(start,r,d),d)
        self.assertEqual([m.get(d+i,'f') for i in (0,4,8)],[1,2,3])
        m.put(r+0x410,'Q',t)
        m.put(t+0xf0,'Q',p)
        m.put(p+0x28,'B',1)
        m.put(p+8,'fff',35,8,2)
        m.call(start,r,d,0x4ea631c)
        self.assertEqual(m.reg('RDX'),d)
        self.assertEqual(m.reg('RDI'),p)
        # Unicorn aliases a VEX operand here. Verify dispatch and the final
        # store/return independently, supplying a fixture at the store.
        ops=[(i,a) for x,l,i,a in g.instructions(0x4ea631c,0x14)]
        self.assertEqual(ops,[('vmovlhps','xmm2, xmm1, xmm0'),('vshufps','xmm0, xmm2, xmm0, 0xd8'),
                              ('vinsertps','xmm0, xmm0, xmm1, 0x30'),('jmp','0x4ea6175')])
        m.cpu.reg_write(UC_X86_REG_XMM0,int.from_bytes(struct.pack('<4f',35,8,2,35),'little'))
        m.put(0x10f008,'Q',0x10100)  # restore return sentinel after partial call
        m.cpu.emu_start(g.base+0x4ea6175,0x10100,count=30)
        self.assertEqual(m.reg('RIP'),0x10100)
        self.assertEqual(m.reg('RAX'),d)
        self.assertEqual([m.get(d+i,'f') for i in (0,4,8)],[35,8,2])
        self.assertEqual(m.get(r+0x3f0,'f'),1)

    def test_handle_identity_and_release(self):
        m=self.m
        handle=0x18000
        pools=0x30000
        pool=pools+2*0x8ad0
        raw,params=0x60000,0x80000
        m.put(m.base+0xab73aa0,'Q',pools)
        m.put(m.base+0xab73a88,'II',0x200,0x700)
        m.put(pool+0x8ab8,'QQ',raw,params)
        def resolve(stamp=0x12345678,slot=3,flags=2):
            m.put(handle,'IHBB',stamp,slot,flags,0)
            return m.call(0x4da31b0,handle)
        self.assertEqual(resolve(),0)
        m.put(pool+0x6208+12,'I',0x12345678)
        instance=raw+3*0x200
        self.assertEqual(resolve(),instance)
        self.assertEqual(resolve(stamp=0),0)
        self.assertEqual(resolve(slot=0x7ff),0)
        self.assertEqual(resolve(flags=15),0)
        self.assertEqual(resolve(flags=18),0)
        m.put(pool+0x7608+12,'I',0x12345678)
        self.assertEqual(resolve(flags=18),instance)
        m.put(instance+0x7e,'B',2)
        m.put(instance+0xd4,'H',5)
        m.put(params+5*0x700+0x630,'H',27)
        m.put(m.base+0xa9246e8,'Q',0xa0000)
        m.call(0x4de1410,instance,end=0x4de149c)
        self.assertEqual(m.reg('RDX'),0xa0000+0x868*27)
        m.call(0x4de1600,instance,3)
        self.assertEqual(m.get(instance+0xfe,'B')&3,3)
        self.assertEqual(resolve(flags=18),0)
        self.assertEqual(resolve(),instance)
        m.put(pool+0x6208+12,'I',0x76543210)
        self.assertEqual(resolve(),0)
        self.assertEqual(resolve(stamp=0x76543210),instance)

    def test_vehicle_branch(self):
        m,r=self.m,self.receiver
        for vt in [0x61d9010,0x61d94a0,0x61d96f0,0x61d9940,0x61d9b80,0x61d9dc0]:
            p=self.image.u(self.image.offset(vt+0x68),'Q')-m.base
            if vt==0x61d94a0:
                self.assertEqual(p,0x245c9d0)
                self.assertEqual(m.call(p,r)&255,0)
            else:
                self.assertEqual(p,0x4870)
                self.assertEqual(m.call(p,r)&255,1)
        m.put(self.manager+0xf90,'Q',0x61000)
        for entity in (0,0x61000,0x62000):
            m.put(r+0x3e8,'Q',entity)
            self.assertEqual(m.call(0x5384240,r)&255,int(entity==0x61000))
            self.assertEqual(m.call(0x245ca00,r)&255,int(bool(entity)))
        for prop,flag in [(0,0),(0,1),(1,0),(1,1),(2,0)]:
            m.call(0x2603ed,end=0x2603f5,RDI=prop,RAX=flag)
            self.assertEqual(m.reg('RAX')&255,int(prop==1 or flag))

    def test_receiver_binding_and_swap_remove(self):
        m,s,r=self.m,self.station,self.receiver
        m.put(s+0x358,'Q',0x48000)
        for i in range(3):
            m.put(0x10f008+0x28,'Q',r+i*0x1000)
            m.call(0x2433e78,end=0x2433e96,RBX=s,RAX=i)
            self.assertEqual(m.get(s+0x354),i+1)
            self.assertEqual(m.get(0x48000+i*8,'Q'),r+i*0x1000)
        # Only the success path of the switch copies the pending pointer.
        m.put(r+0x1d0,'Q',s)
        m.call(0x24324ba,end=0x24324cb,RSI=r)
        self.assertEqual(m.get(r+0x1c0,'Q'),s)
        for obj,count in [(r+4096,2),(r+4096,2),(r,1),(r+8192,0)]:
            m.call(0x262c64,end=0x262cb8,RDI=s,RBX=obj,RAX=m.get(s+0x354))
            self.assertEqual(m.get(s+0x354),count)
            if count==2:self.assertEqual(m.get(0x48008,'Q'),r+8192)

    def test_kind_six_back_reference(self):
        m,r=self.m,self.receiver
        m.call(0x224c3b,r,0x60000,0x224c49,R8=0x61000)
        m.call(0x221194,end=0x221198,RBX=0x61000,R12=r)
        self.assertEqual(m.get(m.get(r+0x3f0,'Q')+0x60,'Q'),r)

    def test_program_filter(self):
        m,s=self.m,self.station
        m.put(s+0x14,'IQ',2,0x43000)
        m.put(0x43000,'QQ',0x44000,0x45000)
        m.put(0x46000,'I',2) # mask supplied by 5103056
        m.put(0x44000+0x54,'I',5)
        m.put(0x44000+0x90,'I',1)
        m.put(0x45000+0x50,'H',0xffff)
        def select(state,flag,kind=1):
            m.put(0x45000+0x90,'I',kind)
            m.put(0x45000+0x54,'I',state)
            m.put(0x45000+0x62,'B',flag)
            m.call(0x51030a2,end=0x5103119,RBX=s,R14=0x46000)
            return m.reg('RDI')
        for state in range(7):
            for flag in (0,1):
                ok=state==5 or (2<=state<=4 and flag==1)
                self.assertEqual(select(state,flag),0x45000 if ok else 0x44000)
        self.assertEqual(select(5,1,0),0x44000)
        m.put(0x45000+0x50,'H',11)
        m.put(0x70000+0x1660+0x608+11*8,'IHH',10,33,0)
        m.put(0x70000+0x1548,'I',9)
        self.assertEqual(select(4,0),0x44000)
        m.put(0x70000+0x1548,'I',10)
        self.assertEqual(select(4,0),0x45000)
        m.put(0x44000+0x90,'I',0)
        self.assertEqual(select(5,1,0),0)
        m.put(0x45000+0x2f8,'Q',0x47000)
        m.put(0x47008,'I',0x1234abcd)
        m.call(0x4c08f49,end=0x4c08f58,RAX=0x45000)
        self.assertEqual(m.reg('RDI'),0x1234abcd)


if __name__=='__main__':
    unittest.main()
