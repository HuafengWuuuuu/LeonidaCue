"""Validate speech request identity before consulting any capture or subtitle library."""
import unittest
from test_control_logic import AudioMachine, Game


def finalize(seed):
    v=(seed*9)&0xffffffff
    v ^= v>>11
    return (v*32769)&0xffffffff


def variant_key(context,number):
    # The ordinary request path supplies an unfinalized context and a decimal suffix.
    for b in ('_%02d'%number).encode('ascii'):
        context=((context+b)*1025)&0xffffffff
        context ^= context>>6
    return finalize(context)


class SpeechTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.image=Game()

    def setUp(self):
        g=self.image
        self.m=AudioMachine(g,(0x4c07e40,0x5e8ff40,0x2a9c669,0x25ac840,0x25ac8b0,
               0x4fc21d0,0x65b23b0,0x43d2b80,0x2a9bd50,0x4da31b0,0x5216f80,
               0x51dc740,0x4e65ca0))
        for page in [0xab73000,0x9ce1000]:
            self.m.cpu.mem_map(self.m.base+page,4096)

    def test_context_is_not_the_selected_key(self):
        m=self.m
        addr=self.image.offset(0x43d2caf+0x23b22ac)
        self.assertEqual(self.image.m[addr:addr+6],b'_%02d\0')
        for seed in [0,0xcabb1e,0xffffffff]:
            m.put(0x20000+0x1c8,'Q',0x22000)
            m.put(0x22000+0xa3c,'I',seed)
            m.put(0x20000+0x94,'I',seed)
            m.call(0x4c07e6b,end=0x4c07e94,RAX=0x20000)
            self.assertEqual(m.reg('EAX'),finalize(seed))
            m.call(0x5e8ff5c,end=0x5e8ff75,RAX=0x20000)
            self.assertEqual(m.reg('EAX'),finalize(seed))
            for number in [1,2,12,101]:
                data=('_%02d'%number).encode()+b'\0'
                m.cpu.mem_write(0x30000,data)
                actual=m.call(0x4fc21d0,0x30000,seed)
                self.assertEqual(actual,variant_key(seed,number))
                self.assertNotEqual(actual,finalize(seed))
        self.assertNotEqual(variant_key(123,1),variant_key(123,2))

    def test_variant_translation(self):
        m=self.m
        # One-based variant table, each packed entry is twelve bytes.
        for n in (0,1,2,3):
            m.put(0x20008,'BIIIIII',2,123,11,1,456,22,4)
            m.put(0x21000,'III',99,88,n)
            m.call(0x25ac857,end=0x25ac8a3,RAX=0x20000,RBX=0x21000,
                   RDI=0x21004,RSI=0x21008)
            triple=tuple(m.get(0x21000+4*i) for i in range(3))
            self.assertEqual(triple,{1:(finalize(123),11,1),2:(finalize(456),22,4)}.get(n,(99,88,n)))
            m.put(0x21008,'I',n)
            m.put(0x10f008+0x30,'I',2)
            m.call(0x25ac8e7,end=0x25ac8f1 if n in (1,2) else 0x25ac91b,RSI=0x21008)

    def test_override_and_copyback(self):
        m=self.m
        table=m.base+0x9ce1060
        m.put(table,'QI',0x20000,1)
        m.put(table+0x18,'II',0x90,1)
        m.put(0x20000,'Q',0x21000)
        m.put(0x21000,'IIQ',23,999,0)
        for key,bank,expected in [(23,0x90,999),(23,0x91,23),(24,0x90,24)]:
            m.put(0x22008,'I',bank)
            m.call(0x43d2cc5,end=0x43d2d55,RAX=key,R12=0x22008,R15=0x22000,
                   R14=0x24000,RDI=124,RBP=455)
            self.assertEqual(m.get(0x22000),expected)
            self.assertEqual(m.get(0x24110),124)
            self.assertEqual(m.get(0x2410c),455)

        # rsi is the inner request. Its +1c8 is a handle, not the outer +1c8 pointer.
        request=0x50000
        m.put(request+0x1c8,'IHB',777,4,0)
        m.put(m.base+0xab73aa0,'Q',0x30000)
        m.put(m.base+0xab73a88,'II',0x200,0x800)
        m.put(0x30000+0x6208+16,'I',777)
        m.put(0x30000+0x8ab8,'QQ',0x60000,0x70000)
        m.put(0x60800+0x7e,'B',0)
        m.put(0x60800+0x128,'H',5)
        m.put(0x72800,'III',0x8a912345,0,0x90)
        m.call(0x2a9bdda,end=0x2a9bdf7,RSI=request)
        self.assertEqual(m.get(request+0xa38),0x8a912345)
        m.call(0x43d2d79,end=0x43d2dac,RDI=0x60800,RSI=0x25000)
        self.assertEqual(m.get(0x25000),0x90)

    def test_request_filter(self):
        m=self.m
        for live,state,flag,fast in [(1,5,2,True),(1,6,2,False),(1,4,0,False),(0,5,2,False)]:
            m.put(0x202ac,'B',flag)
            m.put(0x20214,'I',state)
            m.call(0x51dc751,rdx=live,end=0x51dc76a if fast else 0x51dc77b,RDI=0x20000)
            if fast:self.assertEqual(m.reg('RSI')&255,1)


if __name__=='__main__':
    unittest.main()
