"""Original game speech bank and ADAT lookup, using only synthetic directory metadata."""
import unittest
from test_control_logic import AudioMachine, Game


class StreamTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.g=Game()

    def setUp(self):
        self.setup_directory()

    def setup_directory(self,pages=()):
        m=self.m=AudioMachine(self.g,(*pages,0x43d2860,0x4de1542,0x65f93a0,0x51ab740,0x2eabb0,
              0x4ed29a0,0x7c640,0x4fffa90,0x50267e0,0x4ee8620,0x4f13090,0x259f7c0,0x1107c0,0x1f8b8d0))
        for page in (0x9ab8000,0xa924000,0xab73000):
            m.cpu.mem_map(m.base+page,4096)
        self.sound=s=0x20000
        self.pack=p=0x40000+5*0x868
        self.view=v=0x50000
        self.header=h=0x51000
        self.rows=r=0x52000
        m.put(m.base+0xa9246e8,'Q',0x40000)
        m.put(m.base+0x9ab8070,'Q',0x35000)
        m.put(m.base+0xab73aa0,'Q',0x60000)
        m.put(m.base+0xab73a8c,'I',0x700)
        m.put(0x68ab8,'QQ',0x20000,0x70000)
        m.put(s,'Q',m.base+0x65f93a0)
        m.put(s+0x108,'HH',0xffff,0xffff)
        m.put(s+0x128,'H',2)
        m.put(0x70e00,'III',0x81234567,0,0x4356)
        m.put(p,'QQ',0x30000,v)
        m.put(0x30010,'QQ',m.base+0x503f490,m.base+0x4f131d0)
        m.put(p+0xb4,'H',5)
        m.put(p+0xa8,'I',0x4356)
        m.put(p+0x1c,'I',0x81234567)
        m.put(v+0x10,'Q',0x80000)
        m.put(v+0x30,'QQQ',h,0x53000,r)
        m.put(h,'4sII',b'ADAT',2<<16,3)
        m.put(r,'III',0x20000009,0x41234567,0x3fffffff)
        m.put(0x53000,'HHH',0,1,3)
        # one chunk, two chunks, one chunk. Offsets point at synthetic metadata only.
        for i,(kind,offset,size) in enumerate([(0x76,40,32),(0x55,80,10),(0x76,128,32),(1,180,3)]):
            m.put(r+12+8*i,'Q',(kind<<56)|(size<<28)|offset)

    def test_pair_status(self):
        m,p=self.m,self.pack
        m.put(p+0xa4,'I',42)
        m.put(p+0x18,'I',43)
        m.put(p+0xac,'I',44)
        m.put(p+0x20,'I',45)
        for flags,bank,key,status in [(0,0x4356,0x81234567,0),(2,0x4356,0x81234567,3),
                (0,0x4356,0x01234567,3),(0,42,43,1),(0,44,45,2),(0,42,45,3)]:
            m.put(p+0xbc,'B',flags)
            m.call(0x2eabcc,end=0x2eabfb,RBX=p,RDI=bank,RSI=key)
            self.assertEqual(m.reg('EBP'),status)
        self.assertEqual(m.call(0x4ed29a0,p,42),1)

    def test_request_to_stream(self):
        m,p,s=self.m,self.pack,self.sound
        self.assertEqual(m.get(m.base+0x65f93a0+0x80,'Q'),m.base+0x43d2860)
        # Pass through virtual +80, stop before entering the game's lock.
        m.call(0x4de1542,end=0x2eabb0,RSI=s,RDI=p,RAX=5)
        self.assertEqual((m.reg('RCX'),m.reg('EDX'),m.reg('R8D')),(p,0x4356,0x81234567))
        # Continue the status-zero branch at its first instruction after the lookup.
        m.call(0x43d290a,end=0x43d29d0,RAX=0,RBP=0,R15=s,RBX=5)
        self.assertEqual(m.get(s+0x11c),5)
        m.call(0x43d29d0,s,end=0x43d2a2a)
        self.assertEqual(m.get(s+0x108),0x00010005)
        self.assertEqual(m.get(0x35000+5*4),1)
        m.put(0x90050,'I',m.get(s+0x108))
        self.assertEqual(m.call(0x4ee8580,0x90000),0x01234567)
        self.assertEqual(m.call(0x4f13090,s+0x108,0x32000),0x80080)
        self.assertEqual(m.get(0x32000),32)
        m.put(s+0x108,'HH',0xffff,0xffff)
        m.put(0x70e00,'I',0x123)
        self.assertEqual(m.call(0x43d29d0,s),15)
        self.assertEqual(m.get(s+0x108),0xffff0005)

    def test_narrowing_and_layout(self):
        m,h,r=self.m,self.header,self.rows
        for flags in (0x02,0x21,0x25,0x61):
            m.put(h+4,'I',(flags<<16)|1)
            for high in range(8):
                self.assertEqual(m.call(0x4fffb00,h,r,R8=(high<<29)|0x1234567),1)
            self.assertEqual(m.call(0x4fffb00,h,r,R8=11),0xffffffff)
            self.assertEqual(m.call(0x4f13310,self.view+0x30,1,R8=0xa4609776),1)
            self.assertEqual(m.call(0x4f13310,self.view+0x30,1,R8=0x55),0)
            self.assertEqual(m.call(0x4f13310,self.view+0x30,2,R8=0x76),0xffffffff)
            # Noncanonical offsets distinguish the explicit and cumulative directory paths.
            m.put(0x53002,'H',2)
            self.assertEqual(m.call(0x4f133f0,self.view+0x30,1),r+12+8*(2 if flags&1 else 1))
            m.put(0x53002,'H',1)
        m.put(h,'4s',b'BAD!')
        self.assertEqual(m.call(0x4fffb00,h,r,R8=0x1234567),0xffffffff)

    def test_native_directory_init(self):
        import io
        import struct
        from audit_native_catalog import directory
        m,h=self.m,self.header
        for flags in (0x02,0x21,0x25,0x61,0x40,0):
            data=struct.pack('<4sHHII',b'ADAT',1,0xff00|flags,2,128)
            if flags&64:data+=struct.pack('<I',123)
            if flags&1:data+=struct.pack('<HH',0,1)
            if flags&32:data+=struct.pack('<III',99,66,33)
            addr=h+len(data)
            data+=struct.pack('<IIQQ',0x2000000a,0x2000000b,(0x76<<56)|90,(0x55<<56)|120)
            m.cpu.mem_write(h,data)
            m.put(0x33000,'QQQQII',h,0,0,0,0,0)
            m.call(0x1107c0,0x33000)
            self.assertEqual(m.get(0x33010,'Q'),addr)
            self.assertEqual(m.get(0x33020),123 if flags&64 else 0)
            self.assertEqual(m.get(0x33024),99 if flags&32 else 0)
            self.assertEqual(directory(io.BytesIO(data),0),(flags,[10,11],[[(0x76,90,0)],[(0x55,120,0)]]))
        m.put(h+4,'H',2)
        m.call(0x1107c0,0x33000)
        self.assertEqual(m.get(0x33000,'Q'),0)

    def test_adjusted_base(self):
        m,v=self.m,self.view
        m.put(v+0x28,'I',11)
        m.put(v+0x58,'IIII',12,7,6,9)
        for bit,kind,expected in [(0,0x55,16),(0,0x76,16),(1,0x55,17),(1,0x76,25)]:
            m.put(self.pack+0xbd,'B',bit)
            self.assertEqual(m.call(0x4f131d0,self.pack,100,R9=kind),0x80000+100+expected)


if __name__=='__main__':
    unittest.main()
