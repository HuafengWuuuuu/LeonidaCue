"""Synthetic native subtitle requests. No game text or runtime I/O."""
from test_control_logic import AudioMachine, Game
import unittest


class NativeSubtitleTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.image=Game()

    def setUp(self):
        m=AudioMachine(self.image,(0x1419460,0x116f130,0x35f4a5,0x2a91960))
        self.m=m
        self.obj=0x22000
        self.manager=0x40000
        m.put(self.manager+0x110,'II',20,0)
        m.put(self.manager+0x68,'II',20,0)
        m.put(self.obj+0x10,'B',65)
        m.put(self.obj+0x1f,'B',128)
        m.put(self.obj+0x40,'I',500)

    def test_acceptance(self):
        m,obj,s=self.m,self.obj,self.manager
        m.call(0x2a91960,obj,125)
        m.call(0x2a91970,obj,333)
        self.assertEqual(m.get(obj+0x3c),125)
        self.assertEqual(m.get(obj+0x24),333)
        for i in range(20):
            m.call(0x14194c0,s,obj,end=0x1419580,R8=100+i)
            self.assertEqual(m.get(s+0x114),i+1)
            self.assertEqual(m.get(s+0x120+i*112),100+i)
            self.assertEqual(m.reg('RCX'),s+0x130+i*112)
            self.assertEqual(m.get(obj+0x34),100+i)
        m.call(0x14194c0,s,obj,R8=777)
        self.assertEqual(m.get(s+0x114),20)
        self.assertEqual(m.get(obj+0x34),777)

    def test_rejections(self):
        m,obj,s=self.m,self.obj,self.manager
        for char,number in [(0,99),(65,0)]:
            m.put(obj+0x10,'B',char)
            m.put(obj+0x40,'I',number)
            m.call(0x14194c0,s,obj,R8=543)
            self.assertEqual(m.get(s+0x114),0)

    def test_cancel(self):
        m,s=self.m,self.manager
        for h in [34,35]:
            m.call(0x116f130,s,h,R8=4)
        self.assertEqual(m.get(s+0x6c),2)
        self.assertEqual(m.get(s+0x70,'Q'),(4<<32)+34)
        m.put(s+0x120,'I',34)
        m.call(0x35f4a5,s,2,end=0x35f46b,RBX=s+0x120,RAX=0)
        self.assertEqual(m.get(s+0x6c),1)
        self.assertEqual(m.get(s+0x70,'Q'),(4<<32)+35)

if __name__=='__main__':
    unittest.main()
