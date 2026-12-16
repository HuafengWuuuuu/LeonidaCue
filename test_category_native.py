"""Category tree calculation in original game code on synthetic parameter blocks."""
import unittest
from test_control_logic import AudioMachine,Game


class CategoryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.image=Game()

    def setUp(self):
        m=self.m=AudioMachine(self.image,(0x43c040,0x5fc6ed8,0x520aef0,0x1c0bec0,
                                          0x13c1af0,0x13c1d40,0x52710c0))
        for page in (0x9f14000,0xaa28000,0x764b000):
            m.cpu.mem_map(m.base+page,4096)
        self.cat=0x30000
        self.row=0x50000
        pool=0x20000
        m.put(m.base+0x9f148e0,'QQ',pool,self.row)
        m.put(pool+0x10,'QI',self.cat,3)
        m.put(pool+0x28,'Q',0x148)
        m.put(pool+0x40,'Q',0x60000)
        m.put(0x60000,'I',7)
        for i in range(3):
            p=self.cat+i*0x148
            m.put(p+0x108,'hh24h',i-1,i,*([-1]*24))
            m.put(p,'4f',-3,.5,.25,.5)
            m.put(p+0x70,'4f',-1,.5,1.,1.)
            m.put(p+0x68,'HHH',10,18000,120)
            m.put(p+0xd8,'HHH',1,19000,60)
            if i<2:
                m.put(p+0x10c,'h',i+1)

    def value(self,index,offset=0,fmt='f'):
        return self.m.get(self.row+index*0x70+offset,fmt)

    def run_tree(self,include=1):
        self.m.call(0x43c040,self.cat,include,limit=6000)

    def test_recursion_and_switches(self):
        self.run_tree()
        self.assertEqual([self.value(i) for i in range(3)],[-4,-8,-12])
        self.assertEqual([self.value(i,4) for i in range(3)],[.25,.0625,.015625])
        self.assertEqual(self.value(2,0x68,'H'),33)
        self.m.put(self.cat+0x148+0x13c,'B',0x11)
        self.run_tree()
        self.assertEqual((self.value(2),self.value(2,4)),(-8,.0625))
        self.assertEqual(self.value(2,0x68,'H'),33)

    def test_disabled_child_left_untouched(self):
        self.m.put(0x60000,'I',5)
        self.m.put(self.row+0xe0,'f',99.)
        self.run_tree()
        self.assertEqual(self.value(2),99.)

    def test_auxiliary_tree(self):
        self.run_tree(0)
        self.assertEqual((self.value(2),self.value(2,4)),(-3,.125))
        self.assertEqual(self.value(2,0x68,'H'),3)

    def test_limits_and_zero(self):
        m=self.m
        m.put(self.cat+4,'f',0.)
        m.put(self.cat+0x6a,'HH',4000,350)
        self.run_tree()
        self.assertEqual(self.value(2,4),0.)
        self.assertEqual(self.value(2,0x6a,'H'),4000)
        self.assertEqual(self.value(2,0x6c,'H'),350)
        m.put(self.cat+0x148+0x13c,'B',0x1c)
        self.run_tree()
        self.assertEqual(self.value(2,4),.0625)
        self.assertEqual(self.value(2,0x6a,'H'),18000)
        self.assertEqual(self.value(2,0x6c,'H'),120)

    def test_hash_directory_indices_not_pool_indices(self):
        m=self.m
        m.put(m.base+0xaa282ec,'I',3)
        m.put(m.base+0xaa282f8,'Q',0x80000)
        for n,key in enumerate([0xf0000000,0x200,0x100]):
            m.put(0x80000+16*n,'QI',self.cat+0x148*n,key)
        m.call(0x1c0bec0)
        self.assertEqual(m.get(0x80000,'Q'),self.cat+2*0x148)
        self.assertEqual(m.call(0x520aef0,0xf0000000),self.cat)
        self.assertEqual(m.call(0x520aef0,0x101),0)
        self.assertEqual(m.call(0x520aef0,0),0)


if __name__=='__main__':
    unittest.main()
