"""Station dispatcher, typed program links and clocks in the original local image."""
import struct
import unittest
from test_control_logic import AudioMachine, Game


def double_bits(value):
    return int.from_bytes(struct.pack('<d',value),'little')


def scalar(machine,name='XMM0'):
    return struct.unpack('<d',machine.reg(name).to_bytes(16,'little')[:8])[0]


class ProgramTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.g=Game()

    def setUp(self):
        g=self.g
        jump=0x11741c8+0x55d9ed4
        self.m=m=AudioMachine(g,(0x11741b0,jump,0x1174840,0x11b0bc0,0x5103080,
            0x4da31b0,0x4ddb170,0x4da4590,0x51d3b90,0x1275f0,0x24584b0,0x5fc6ed0,
            0x615bcc0,0x546afb0,0x51dc190,0x5216f80,0x1149cf0,0x2a94220,
            0x2a94279+0x3cbdef7,0x80eac0,0x24581b0,0xa7b340,0x80ed1f,0x4e66290,
            0x4ddb100,0x4dd3330,0x4ddb0e0,0x55abf30,0x5335960,0x9c9040,0x11b0aaa,0x245e23a,0x4c07f07))
        for p in [0xab73000,0xa924000,0x764e000]:
            m.cpu.mem_map(g.base+p,4096)
        m.put(g.base+0xa924088,'Q',0x70000)
        self.entry=e=0x20000
        self.slot=0x70000+0x1660+0x3030+0x468
        m.put(e+0x78,'Qdd',0x30000,50,4)
        m.put(0x30008,'H',1)
        m.put(self.slot,'d',70)
        m.put(self.slot+0x460,'B',1)
        m.put(g.base+0xab73aa0,'Q',0x40000)
        m.put(g.base+0xab73a88,'II',0x200,0x700)
        m.put(0x40000+0x8ab8,'QQ',0x50000,0x60000)
        for i,off in enumerate([0x340,0x348,0xc0,0x1f0],1):
            m.put(e+off,'IHB',800+i,i,0)
            m.put(0x40000+0x6208+4*i,'I',800+i)
            m.put(0x50000+0x200*i+0xd4,'H',i+1)

    def test_station_without_receiver(self):
        m,e=self.m,self.entry
        mgr,station,desc,items=0x90000,0x30000,0x31000,0x32000
        m.put(mgr+0x840,'I',3)
        m.put(mgr+0x50,'Q',station)
        m.put(station+0x360,'Q',desc)
        m.put(desc+8,'I',0x48548c26)
        m.put(station+0x18,'Q',items)
        m.put(e+0x78,'Q',0)
        m.put(0x33000,'d',8.25)
        m.call(0x11b0aaa,end=0x11b0ae0,RBX=e,RDI=station,RSI=0x33000)
        self.assertEqual(m.get(e+0x78,'Q'),station)
        m.call(0x245e23a,end=0x245e249,RAX=0,RBX=items,RSI=station,R14=e)
        self.assertEqual(m.get(station+0x14),1)
        self.assertEqual(m.get(items,'Q'),e)
        m.call(0x4c07f07,end=0x4c07f16,RAX=m.get(e+0x78,'Q'))
        station_id=m.reg('ECX')
        self.assertEqual(station_id,0x48548c26)
        self.assertEqual(m.call(0x9c9040,mgr,station_id),station)
        self.assertEqual(m.call(0x9c9040,mgr,station_id+1),0)
        m.put(mgr+0x48,'Q',station)
        self.assertEqual(m.call(0x55abf30,mgr,station_id),1)  # first match, not uniqueness

    def test_dispatch(self):
        m,g=self.m,self.g
        rows=[
            (0x11741d1,0x11743c0,0x61da120,0x80ebb0,0x80eac0,0x51d3b90,0x11b0bd0),
            (0x11742f4,0x1174840,0x61d8940,0x1149d60,0x1149cf0,0x1275f0,0x11b1900),
            (0x1174267,0x11746d0,0x61da2d0,0x1277c0,0x1f742f0,0x59365b0,0x11b13e0),
            (0x117438d,0x2457df0,0x61da040,0x2458070,0x24581b0,0x24584b0,0x2458920)]
        for kind,(branch,constructor,table,*methods) in enumerate(rows,1):
            m.call(0x11741b0,kind,end=branch)
            self.assertIn('0x%x'%constructor,[v for _,_,k,v in g.instructions(branch,160) if k=='call'])
            self.assertIn(table,[i+l+int(v.split(' + ')[1][:-1],16)
                          for i,l,k,v in g.instructions(constructor,100) if k=='lea' and 'rip +' in v])
            for off,method in zip((0x38,0x40,0x88,0xb0),methods):
                self.assertEqual(g.u(g.offset(table+off),'Q'),g.base+method)
        for bad in (0,5,0xffffffff):
            m.call(0x11741b0,bad,end=0x11742ed)
        m.call(0x1174378,end=0x117425d,RDI=0x21000)
        self.assertEqual(m.reg('RSI'),0x21010)

    def test_separate_mappings(self):
        m,e=self.m,self.entry
        for start,i,handle in [(0x80ec54,1,0x340),(0x80ed1f,2,0x348)]:
            desc=0x31000+0x100*i
            m.put(e+(0x2f8 if i==1 else 0x320),'Q',desc)
            m.put(desc+8,'II',0xabc,0x800+i)
            m.call(start,end=0x245ba80,RSI=e)
            self.assertEqual(m.reg('R8'),e+handle)
            self.assertEqual(m.reg('EDX'),0x800+i)
        m.put(e+0x50,'H',72)
        for i,start in [(1,0x80eade),(2,0x80eb3a),(4,0x24581b0)]:
            m.call(start,e,e+0x50,end=0x4ddb0e0,RDI=e,RBX=e+0x50)
            self.assertEqual(m.reg('RCX'),0x60000+0x700*(i+1)+0x62a)
            self.assertEqual(m.reg('EDX'),72)
        m.put(e+0x1b0,'H',91)
        m.call(0xa7b41c,e+0xc0,end=0x4ddb0e0,RBX=e+0x1b0)
        self.assertEqual((m.reg('RCX'),m.reg('EDX')),(0x60000+0x700*4+0x62a,91))
        m.put(e+0x1f0,'I',0)
        self.assertEqual(m.call(0x24581b0,e,e+0x50),2)
        highest=0
        for state in [1,2,5,3,6,1]:
            highest=max(state,highest)
            m.call(0x11b0bc0,e,state)
            self.assertEqual(m.get(e+0x54),highest)
        self.assertEqual(m.get(e+0x54),6)

    def test_speech_link(self):
        m,e=self.m,self.entry
        outer,request=0x31000,0x34000
        m.put(e+0xa8,'Q',outer)
        m.put(outer+0x1c8,'Q',request)
        m.put(request+0x1c8,'IHB',803,3,0)
        m.put(outer+0x198,'H',0xffff)
        m.put(e+0x50,'H',79)
        for state,expected in [(1,2),(2,2),(4,1),(5,1),(6,1)]:
            m.put(outer+0x214,'I',state)
            self.assertEqual(m.call(0x1149cf0,e,e+0x50),expected)
        m.put(outer+0x214,'I',3)
        m.call(0x1149cf0,e,e+0x50,end=0x4ddb0e0)
        self.assertEqual((m.reg('RCX'),m.reg('EDX')),(outer+0x198,79))
        m.put(outer+0x198,'H',80)
        self.assertEqual(m.call(0x2a94220,outer,e+0x50),0)
        self.assertEqual(m.call(0x5216f80,request),0x50600)

    def test_clock(self):
        m,e=self.m,self.entry
        # Unicorn 2.1.4 can use the old destination for VEX three-operand scalar ops.
        # Check exact operands, run to the add, then calculate the specified low lane independently.
        self.assertEqual(next(self.g.instructions(0x51d3bcb,8))[2:],
                         ('vaddsd','xmm1, xmm0, qword ptr [rsi + 0x88]'))
        for now,expected in [(27,0),(47,1),(50,4),(70,24)]:
            m.put(self.slot,'d',now)
            m.call(0x51d3b90,e,end=0x51d3bcb)
            self.assertEqual(scalar(m),now-50)
            plus=scalar(m)+m.get(m.reg('RSI')+0x88,'d')
            m.call(0x51d3bd3,end=0x51d3be1,XMM1=double_bits(plus))
            self.assertEqual(scalar(m),expected)
            m.call(0x1275f0,e,end=0x127632)
            self.assertEqual(scalar(m),now-50+4)
            m.call(0x24584b0,e,end=0x24584da)
            self.assertEqual(scalar(m),now-50)
        m.put(self.slot+0x460,'B',0)
        for state in (0,1,2,3):
            m.put(0x502fe,'B',state)
            m.put(0x50370,'d',12.34567)
            m.call(0x51d3b90,e)
            self.assertAlmostEqual(scalar(m),12.345 if state==2 else 4)
        m.call(0x24584b0,e)
        self.assertEqual(scalar(m),0)

    def test_descriptor_index(self):
        m=self.m
        manager,bank=0x80000,0x90000
        m.put(m.base+0x764e3a0+3*8,'Q',manager)
        m.put(manager+0x58,'QH',bank,2)
        m.put(manager+0xac,'H',999)
        bank+=0xf8
        m.put(bank+0xf1,'B',1)
        m.put(bank+0x94,'IQ',2,0xa0000)
        m.put(bank+0x1c,'I',2)
        m.put(bank+0x28,'Q',0xa1000)
        m.put(0xa000a,'IIH',123,0x90876543,777)
        m.put(0xa1008,'II',456,0xfe987654)
        for key,expected in [(0x01300001,(123,0x90876543,777)),(0x01380001,(456,0x01987654,999))]:
            self.assertEqual(m.call(0x4e66290,key,0x22000)&255,1)
            self.assertEqual(struct.unpack('<IIH',m.cpu.mem_read(0x22000,10)),expected)
            self.assertEqual(m.call(0x4e66270,key),expected[0])
            m.call(0x4dd3330,key,0x22000)
            self.assertEqual(m.get(0x22000),expected[1])
        for key in [0x01300002,0x01380002,0x02300000,0x01a00001,0xffffffff,0xfffffffe]:
            self.assertEqual(m.call(0x4e66290,key,0x22000)&255,0)
        m.put(bank+0xf1,'B',0)
        self.assertEqual(m.call(0x4e66290,0x01300001,0x22000)&255,0)


if __name__=='__main__':
    unittest.main()
