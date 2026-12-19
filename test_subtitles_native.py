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

    def test_manager_queue_sizes(self):
        m=AudioMachine(self.image,(0x5b35aa4,))
        m.call(0x5b35aa4,end=0x5b35ab6,RAX=self.manager)
        for off in (0x68,0x110):
            self.assertEqual(m.get(self.manager+off),20)

    def test_display_admission(self):
        # Run the real counting loop after the empty category 0, through
        # the direct admission, eviction and higher-priority refusal branches.
        m=AudioMachine(self.image,(0x2aac1a9,))
        s,obj=self.manager,self.obj
        for ids,priority,total,higher,stop in (
            ([11,12],0,2,2,0x2aac5ed),
            ([11,12,13],0,3,3,0x2aac56e),
            ([11,12,13],1,3,2,0x2aac274),
            ([11,12,99],0,2,2,0x2aac5ed)):
            for i in range(1,5):
                addr=0x30000+16*i
                m.put(s+0xc+16*i,'IQ',int(i<=len(ids)),addr)
                if i<=len(ids):m.put(addr,'I',ids[i-1])
            m.put(obj+0x34,'I',99)
            m.put(obj+0x58,'B',priority)
            m.call(0x2aac1a9,end=stop,RBX=s,R14=obj,RAX=0,R15=0)
            self.assertEqual((m.reg('EAX'),m.reg('R15D')),(total,higher))

    def test_six_sentences_one_pending_item(self):
        # Real game admission and copy setup only, no allocator or HUD draw.
        m,s,obj=self.m,self.manager,self.obj
        buf=0x30000
        text='~n~'.join('~HC_0x30a77f66~路人:~s~ 第%d句。'%i for i in range(6)).encode()
        m.cpu.mem_write(buf,text+b'\0')
        m.put(obj+0x10,'QHHI',buf,len(text),len(text)+1,0)
        m.call(0x14194c0,s,obj,end=0x1419580,R8=99)
        self.assertEqual((m.get(s+0x114),m.get(s+0x120)),(1,99))
        dst=m.reg('RCX')
        m.call(0x1419594,dst,obj,end=0x14195a7,RDI=obj,RSI=dst)
        self.assertEqual((m.reg('RCX'),m.reg('RDX'),m.reg('R8')),(dst+16,buf,len(text)))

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

    def test_speech_binding(self):
        # Ordinary path with no translation hit. Parameters from NPC stream 008ad557.
        m=AudioMachine(self.image,(0x2a9d320,0x5c34ff2,0x5c35000,0x4fc2180,0x65b23b0,
                                   0x2a9b5a2,0xc257a5,0x8dd6a0))
        m.cpu.mem_map(m.base+0x99fe000,4096)
        m.put(m.base+0x99fed18,'Q',0x60000)
        m.call(0x5c34ff2,end=0x5c3501d)
        self.assertEqual(m.get(0x60028,'Q'),m.base+0x4fc21c0)
        rec,outer,request=0x22000,0x30000,0x40000
        voice,context,take=0x1464f868,0xedf87aed,2
        for off,value in [(0x118,voice),(0x130,context),(0x154,take),(0xb0,1)]:
            m.put(rec+off,'I',value)
        m.call(0x2a9d320,end=0x2a9d365,RSI=rec)
        self.assertEqual([m.get(m.reg(reg)) for reg in ('RCX','RDX','R8')],[voice,context,take])
        # Resume after variant remapping with the original triple.
        m.call(0x2a9d36a,end=0x2a9d3a7,RBX=m.reg('RBX'),RDI=m.reg('RDI'),RSI=rec)
        fmt=self.image.offset(m.reg('RDX')-m.base)
        self.assertEqual(self.image.m[fmt:fmt+8],b'%X_%02d\0')
        label=('%X_%02d'%(m.reg('R8D'),m.reg('R9D'))).encode()
        self.assertEqual(label,b'44C39DB7_02')
        m.cpu.mem_write(m.reg('RDI'),label+b'\0')
        m.call(0x2a9d3ac,end=0x2a9d3c3,RSI=rec,RDI=m.reg('RDI'),RBX=m.reg('RBX'))
        self.assertEqual(m.get(rec+0x24),voice)
        self.assertEqual(m.get(rec+0x28),0xfb18fadc)
        m.cpu.mem_write(0x28000,b'_02\0')
        self.assertEqual(m.call(0x4fc21d0,0x28000,context),0x608ad557)
        m.call(0xc257a5,end=0xc257d5,RDI=request,RSI=rec)
        self.assertEqual([m.get(request+off) for off in (0xa30,0xa3c,0xa40)],[voice,context,take])
        m.call(0x8dd6a0,outer,end=0x8dd7e0)
        self.assertEqual((m.reg('RCX'),m.reg('RDX')),(outer+0xb0,outer))
        m.call(0x2a9b5a2,end=0x2a9b5ae,RDI=rec,RSI=outer+0xb0)
        self.assertEqual((m.get(outer+0xd8),m.get(outer+0xdc)),(voice,0xfb18fadc))

    def test_supplied_key_and_disabled_generation(self):
        m=AudioMachine(self.image,(0x2a9d320,))
        for key,flag in [(123,1),(0,0)]:
            m.put(self.obj+0x28,'I',key)
            m.put(self.obj+0xb0,'I',flag)
            m.call(0x2a9d320,end=0x2a9d3c3,RSI=self.obj)
            self.assertEqual(m.get(self.obj+0x28),key)

    def test_voice_setup_does_not_require_text_key(self):
        # Synthetic positive voice choice. Stop at call boundaries, not playback.
        m=AudioMachine(self.image,(0x2a9d1c4,0x2a9cd5d,0x142ddd2,0x8dd81f,0x2a90d76))
        rec,outer,request,table=0x24000,0x30000,0x40000,0x50000
        m.put(request,'Q',table)
        for flag,text in ((0,0),(1,0),(0,123),(1,123)):
            m.put(rec+0xb0,'I',flag)
            m.put(rec+0x28,'I',text)
            m.call(0x2a9d1c4,end=0x2a9cd5d,RBP=1,RSI=rec,RDI=1)
            m.call(0x142ddd2,end=0x142ddee,RSI=outer,RDI=rec,RBX=request,RAX=request)
            self.assertEqual(m.get(outer+0x1c8,'Q'),request)
            self.assertEqual((m.reg('RCX'),m.reg('R8')),(request,rec))
            m.call(0x142de10,end=0x142de1a,RSI=outer,RDI=rec)
            ctrl=m.reg('RCX')
            self.assertEqual((ctrl,m.reg('RDX')),(outer+0xb0,rec))
            m.put(ctrl+0x48,'I',flag)
            m.put(ctrl+0x2c,'I',text)
            m.call(0x8dd81f,end=0x8dd833 if flag and text else 0x8dda60,RSI=ctrl)
            self.assertEqual(m.get(outer+0x1c8,'Q'),request)

    def test_language_lookup_miss(self):
        m=AudioMachine(self.image,(0x2a90d76,))
        for found,flags in [(0,0),(1,0),(0,0x20)]:
            m.put(self.obj+0x64,'B',flags)
            m.call(0x2a90d76,end=0x2a90d85 if found or flags else 0x2a90dd9,
                   RSI=self.obj,RAX=found)

    def test_real_asset_and_cross_catalog_collision(self):
        from audit_speech_bindings import key, seed
        self.assertEqual(seed('listening22_part3_setup_bored'),0x0e043d8e)
        self.assertEqual(key(0x1464f868,0x0e043d8e,1),0xbff882fe)
        self.assertEqual(key(0x1464f868,0xedf87aed,2),0xfb18fadc)
        self.assertEqual(key(0x14b436bf,0x4cce4cec,1),0x6d48a543)
        self.assertEqual(key(0x07446606,0x60e19eae,12),0x6d48a543)

    def test_position_selects_line(self):
        m=AudioMachine(self.image,(0x1fbf780,0x6285d0,0x4da31b0,0x5216f80))
        m.cpu.mem_map(m.base+0xab73000,4096)
        ctrl,lines,request=0x21000,0x22000,0x23000
        m.put(request+0x1c8,'IHB',777,4,0)
        m.put(m.base+0xab73aa0,'Q',0x30000)
        m.put(m.base+0xab73a88,'I',0x200)
        m.put(0x30000+0x6208+16,'I',777)
        m.put(0x30000+0x8ab8,'Q',0x60000)
        m.put(ctrl,'QH',lines,2)
        m.put(lines+0x10,'III',0,100,1000)
        m.put(lines+0x30,'III',0,1000,2000)
        for t,handle,expected in [(-1,0,0),(99,0,0),(100,0,lines),(500,0,lines),
                                  (501,0,0),(501,12,lines),(1000,12,lines+32),
                                  (1500,0,lines+32),(1501,0,0),(2001,0,0)]:
            m.put(0x60800+0x114,'i',t)
            m.put(lines+0x10,'I',handle)
            position=m.call(0x6285d0,request)
            self.assertEqual(position,t&0xffffffff)
            m.call(0x1fbf794,end=0x1fbf7f0,RSI=ctrl,RAX=position,RBX=0)
            self.assertEqual(m.reg('RCX'),expected,(t,handle))

    def test_speaker_colour_rotation(self):
        # Execute the native allocator against a synthetic colour list. The
        # production list length and contents come from the loaded settings.
        m=AudioMachine(self.image,(0x375aa60,))
        m.cpu.mem_map(m.base+0x8fdc000,4096)
        cfg,palette,result=0x30000,0x31000,0x32000
        m.put(m.base+0x8fdc720,'Q',cfg)
        m.put(cfg+0x10,'I',77)
        m.put(cfg+0x28,'QH',palette,3)
        m.put(palette,'III',11,22,33)
        for expected in (11,22,33,11):
            m.call(0x375aa60,result)
            self.assertEqual(m.get(result),expected)
        m.put(cfg+0x30,'H',0)
        m.call(0x375aa60,result)
        self.assertEqual(m.get(result),77)

    def test_speaker_colour_reuse(self):
        # Start after the explicit mapping lookup. Reuse the full entity
        # handle; the secondary key applies when either handle is invalid.
        m=AudioMachine(self.image,(0x375a681,))
        m.cpu.mem_map(m.base+0x8fdc000,4096)
        entries,result=0x30000,0x32000
        count=2
        m.put(m.base+0x8fdc5f8,'I',0)
        invalid=0x1ffff
        def lookup(old,query,key,expected):
            m.put(entries,'IIII',old,41,11,10)
            m.put(entries+16,'IIII',0x60002,41,22,10)
            m.put(0x10f008+0x28,'I',query)
            m.put(result,'I',0)
            m.call(0x375a681,count,end=0x375a71c if expected else 0x375a577,
                   RDI=result,RSI=key,RBP=500,RAX=8,R8=entries)
            self.assertEqual(m.get(result),expected)
            if expected:
                self.assertEqual(m.get(entries+(16 if expected==22 else 0)+12),500)
        lookup(0x60001,0x60001,42,11)
        lookup(0x60001,0x60002,41,22)
        lookup(0x60001,0x460001,41,0)
        lookup(0x60001,invalid,41,11)
        lookup(invalid,0x60003,41,11)
        lookup(invalid,invalid,42,0)

    def test_speaker_colour_age(self):
        m=AudioMachine(self.image,(0x375a50e,))
        for page in (0x8fdc000,0xabbe000):
            m.cpu.mem_map(m.base+page,4096)
        entries=0x30000
        m.put(entries,'IIII',0x60001,41,11,500)
        for delta in (119999,120000,120001):
            m.put(m.base+0x8fdc5f0,'IIIIQ',8,1,0,1,entries)
            m.put(m.base+0xabbef40,'I',500+delta)
            m.call(0x375a50e,end=0x375a681 if delta<=120000 else 0x375a575)
            self.assertEqual(m.get(m.base+0x8fdc5f4),int(delta<=120000))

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
