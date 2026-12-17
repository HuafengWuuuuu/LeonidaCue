"""0.8.4 stop checks. The original text copier and external calls are boundaries."""
import sqlite3
import struct
import unittest
from test_control_logic import AudioMachine,Game
from speech084 import assess,index_catalog

class ControllerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.image=Game()

    def setUp(self):
        self.m=AudioMachine(self.image,(0x8dd81f,0x2a90ce0,0x2a91629,0x1fbf794,
                                        0x2a9b5a2,0x2a921f1,0x116f0a0))
        self.ctrl=0x30000
        self.line=0x40000
        self.m.put(self.ctrl,'QHH',self.line,0,2)
        self.m.cpu.mem_map(self.m.base+0x7bd0000,4096)

    def test_direct_input_still_needs_both_fields(self):
        m,c=self.m,self.ctrl
        for level,key in [(0,0),(0,42),(1,0),(1,42)]:
            m.put(0x20000+0x24,'II',7,key)
            m.put(0x20000+0xb0,'I',level)
            m.call(0x2a9b5a2,end=0x2a9b5cc,RDI=0x20000,RSI=c)
            m.call(0x2a9b5d1,end=0x2a9b5da,RDI=0x20000,RSI=c)
            m.put(c+0x68,'Q',0x60000)
            m.call(0x8dd81f,end=0x8dd84b if key and level else 0x8dda60, RSI=c)
            if key and level:self.assertEqual(m.reg('RCX'),c)

    def test_direct_input_bypasses_timed_parser(self):
        m,c,line=self.m,self.ctrl,self.line
        m.cpu.mem_write(0x60000,b'~sl:0.8:1.1~one~sl:0:2~two\0')
        m.put(c+0x68,'Q',0x60000)
        m.call(0x2a90ce0,c,end=0x2a90d3a)
        self.assertEqual((m.reg('RCX'),m.reg('RDX'),m.get(c+8,'H')),(line,0x60000,1))
        # Resume after the string copy. No text parser in this branch.
        m.call(0x2a90d3f,end=0x2a90d48,RSI=c,RBX=line,RDI=0)
        self.assertEqual((m.get(line+0x1e,'B'),m.get(c+0x64,'B')),(1,16))
        self.assertEqual(m.get(line+0x14,'Q'),0)
        m.call(0x8dd850,end=0x8dd86c,RSI=c)
        # Existing timed rows counteract direct rows in BOTH submission orders.
        self.active(line+32,0)
        m.call(0x2a91629,end=0x2a91716,RSI=line)
        self.active(line,1)
        m.call(0x2a91629,end=0x2a9167a,RSI=line+32)
        self.assertEqual(m.reg('RCX'),line)
        m.put(line+16,'I',123)
        m.call(0x116f0a0,line,end=0x116f0b8)
        self.assertEqual(m.reg('RSI'),line)

    def active(self,ptr,flag):
        m=self.m
        m.put(m.base+0x7bd0b78,'QHH',0x50000,1,8)
        m.put(0x50000,'Q',ptr)
        m.put(ptr+0x1e,'B',flag)

    def test_normal_rows_do_not_trigger_direct_priority(self):
        m=self.m
        self.active(self.line,0)
        m.call(0x2a91629,end=0x2a91698,RSI=self.line+32)

    def test_timed_boundaries_and_one_shot(self):
        m,c,l=self.m,self.ctrl,self.line
        m.put(c+8,'H',2)
        for addr,start,end in [(l,80,1130),(l+32,1200,1699)]:
            # Milliseconds at the store instructions after native decimal conversion.
            m.call(0x2a921f1,end=0x2a921f5,R15=addr+0x1c,RDI=start)
            m.call(0x2a92226,end=0x2a9222c,R15=addr+0x1c,RDI=start,RAX=end-start)
            self.assertEqual((m.get(addr+20),m.get(addr+24)),(start,end))
        for t,handle,chosen in [(79,0,0),(80,0,l),(630,0,l),(631,0,0),(1130,5,l),
                                (1131,5,0),(1200,0,0),(1200,5,l+32),(1700,5,0)]:
            for addr in [l,l+32]:m.put(addr+16,'I',handle)
            m.call(0x1fbf794,end=0x1fbf7f0,RSI=c,RAX=t,RBX=0)
            self.assertEqual(m.reg('RCX'),chosen)
        for flag,sent,handle in [(0,0,0),(1,1,0),(1,0,77),(1,0,0)]:
            m.put(l+0x1f,'B',sent)
            m.put(l+0x10,'I',handle)
            m.call(0x8dda32,end=0x8dda52 if flag and not sent and not handle else 0x8dda60,
                   RBX=l,R14=flag,RSI=c,RDI=0x70000)

def entry(asset,kind=1,group=0):
    return (asset,kind,group)

def fake(entries):
    keys,lines,strings=bytearray(),bytearray(),bytearray()
    for asset,kind,group in entries:
        keys.extend(struct.pack('<I56xIIIII',group,2,len(lines)//16,2,kind,0))
        s=asset.encode()+b'\0role\0text'
        for a,b in [(100,450),(600,1100)]:
            lines.extend(struct.pack('<IIII',a,b,len(strings),len(s)))
            strings.extend(s)
    return struct.pack('<8sII',b'LC080v1',len(entries),len(lines)//16)+keys+lines+strings

class SideIndexTests(unittest.TestCase):
    def setUp(self):
        self.db=sqlite3.connect(':memory:')
        self.addCleanup(self.db.close)
        self.triple=(0x1464f868,0xedf87aed,2)
        self.metadata={(1,'a'):self.triple,(1,'b'):(2,3,4)}

    def test_reject_collision(self):
        self.metadata[(1,'b')]=self.triple
        with self.assertRaises(sqlite3.IntegrityError):
            index_catalog(fake([entry('a'),entry('b',group=1)]),self.metadata,self.db)

    def test_missing_and_reused_resource(self):
        st=index_catalog(fake([entry('z',0),entry('a'),entry('c',2,1)]),self.metadata,self.db)
        self.assertEqual(st['radio_short']['missing'],1)
        self.assertEqual(assess(self.db,self.triple,1,'a',100,consumed=True,native=False,ordinary=True),('shared',None))

    def test_no_authority_and_no_extrapolation(self):
        index_catalog(fake([entry('a')]),self.metadata,self.db)
        def run(t,asset='a',consumed=True,native=False,ordinary=True):
            return assess(self.db,self.triple,1,asset,t,consumed=consumed,native=native,ordinary=ordinary)
        for kwargs,reason in [({'consumed':False},'unverified'),({'ordinary':False},'unverified'),
                              ({'native':True},'native'),({'native':None},'unknown'),({'asset':'z'},'conflict')]:
            self.assertEqual(run(120,**kwargs),(reason,None))
        for t in (0,99,450,599,1100):
            self.assertEqual(run(t),('gap',None))
        self.assertEqual(run(100),('candidate',0))
        self.assertEqual(run(1099),('candidate',1))

if __name__=='__main__':
    unittest.main()
