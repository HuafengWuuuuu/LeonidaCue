import unittest
from audit_routing import label, radio_paths, estimate

class DynamicAudioTest(unittest.TestCase):
    def setUp(self):
        self.a=dict(src='Radio_M_4',dest='Dyn7',ms='1000',tick='1900',
                    slots='1',scalar='15360',mask='1',mode='1',blocked='0',gain='0.75',rms='0.24')
        self.b=dict(self.a,src='Dyn7',dest='SFX Mix',gain='0.01',rms='0.04')

    def test_names(self):
        self.assertEqual([label(x) for x in (0xfd22fd01,0xcfce2258,0xdae169f2)],['Dyn7','Dyn9','Dyn15'])
        self.assertEqual(label(0x67173297),'DynStereo0')

    def test_unique_and_simultaneous(self):
        self.assertEqual(list(radio_paths([self.a,self.b])),[(self.a,self.b)])
        self.assertFalse(list(radio_paths([self.a,self.b,dict(self.a,src='other')])))
        for change in (dict(ms='999'),dict(tick='1901'),dict(src='Dyn8'),dict(slots='2'),
                       dict(mask='2'),dict(scalar='0'),dict(dest='Radio')):
            self.assertFalse(list(radio_paths([self.a,dict(self.b,**change)])))

    def test_receiver_only(self):
        self.assertAlmostEqual(estimate(self.b),.0004)
        for key,val in (('blocked','1'),('rms','-1'),('mode','2')):
            self.assertIsNone(estimate(dict(self.b,**{key:val})))
        self.assertFalse(list(radio_paths([dict(self.a,gain='0'),self.b])))
