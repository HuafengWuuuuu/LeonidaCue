"""Original radio voice selection fragments and independent static identity checks."""
import unittest
from track_fixtures import require_track_tables

from native_radio_voice import collect,lookup,station_voices,initial_stations
from native_station_graph import table,raw
from audio_machine import AudioMachine,Game


class RadioVoiceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        require_track_tables()
        cls.image=Game()
        cls.summary,cls.records=collect()

    def test_station_initialization(self):
        m=AudioMachine(self.image,(0x1984660,0x242ed02,0xf2130))
        station=0x50000
        m.put(station,'Q',0x12345678)
        m.call(0x1984660,station,end=0x1984672)
        self.assertEqual(m.get(station,'Q'),0)
        m.call(0x242ed02,RSI=station,rdx=station,end=0x242ed11)
        self.assertEqual(m.get(station,'Q'),station)
        index,_=table()
        described={k for k,(p,q) in index.items() if raw.b[p]==16}
        self.assertEqual(described-initial_stations(),{0x913d61f1,0x23f2399c})
        self.assertEqual(self.summary['initial_station_count'],141)

    def test_station_references(self):
        voices=station_voices()
        self.assertEqual(voices[0xe1a20dbe],(0x89290e4e,0xee8b0571,0xee8b0571))
        self.assertEqual(self.summary['multiple_voices'],['Leonida Jazz Radio','Honey FM'])
        self.assertEqual((self.summary['total'],self.summary['linked'],self.summary['cues']),(3417,3343,9548))

    def test_ambiguous_stream(self):
        self.assertEqual(self.summary['ambiguous_station_stream'],51)
        self.assertEqual(sum(r['stream']=='0026cee0' for r in self.records),20)
        def query(**kw):
            return lookup(self.records,stream='0026cee0',**kw)
        self.assertIsNone(query(station='bd4f1e73'))
        a=query(voice='82572933')
        b=query(voice='b895d22d')
        self.assertNotEqual(a['audio_id'],b['audio_id'])
        self.assertEqual(a['station_label'],b['station_label'])
        self.assertIsNone(query(voice='82572933',bank=b['bank']))
        self.assertIsNone(query(voice='82572933',station='89290e4e'))
        self.assertEqual(query(bank='0x170be3000')['station_label'],'Flash FM')

    def test_missing_voice_and_name_collision(self):
        self.assertEqual(self.summary['name_checks'],dict(exact=3330,missing=12,conflict=1,name_low29_only=74))
        self.assertEqual(self.summary['conflict_ids'],['audio_1acfdd000_0d89d370'])
        r=lookup(self.records,bank='0x17edbe000',stream='02e49b4a')
        self.assertEqual((r['station_label'],r['voice'],r['computed_key']),('Flash FM','',''))
        self.assertIsNone(lookup(self.records,voice='e1a20dbe',stream='02e49b4a'))

    def test_original_selector_rows(self):
        m=AudioMachine(self.image,(0x1cbb70,0x1cbc20,0x4dd3460))
        index,resolve=table()
        for key,expected in [(0x2b1f7fa5,[0x3aaa1f65,0xeb77b48c]*2),
                             (0xcf5dff53,[0xa690bf59,0xa970b3c5])]:
            p,q=index[key]
            m.cpu.mem_write(0x30000,raw.b[p:q])
            self.assertEqual(m.call(0x4dd3460,0x30000,0x20000),0x1f)
            m.put(0x40200,'I',0)
            m.call(0x1cbb70,0x30000,0x40000)
            self.assertEqual(m.get(0x40210,'Q'),q-p)
            self.assertEqual(m.get(0x40200),len(expected))
            selected=[resolve(p+m.get(0x40000+8*i,'Q')-0x30000) for i in range(len(expected))]
            self.assertEqual(selected,expected)

    def test_request_override_or_parent_station(self):
        m=AudioMachine(self.image,(0x2459cc0,0x11b1900,0x149dbd0))
        entry,req=0x30010,0x40000
        m.put(req+0x128,'I',0xa1b2c3d4)
        m.call(0x11b1900,entry,req,end=0x11b195f)
        self.assertEqual(m.get(entry+0x108),0xa1b2c3d4)
        m.put(entry+0x78,'Q',0x50000)
        m.put(0x50000,'Q',0x50000)
        m.put(0x50000+0x360,'Q',0x60000)
        m.put(0x60000+0x1c,'I',0x2866)
        m.call(0x2459cc0,entry-16,0,end=0x149dbfc)
        self.assertEqual(m.reg('RCX'),0x2866)

    def test_entry_into_speech_parameters(self):
        m=AudioMachine(self.image,(0x1149f08,))
        entry=0x30000
        m.put(entry+0x108,'II',0xe1a20dbe,0x12345678)
        m.put(entry+0x114,'I',9)
        m.call(0x1149f08,RSI=entry,end=0x1149f36)
        base=m.reg('RSP')+0x20
        self.assertEqual([m.get(base+i) for i in [0x118,0x130,0x154]],[0xe1a20dbe,0x12345678,9])


if __name__=='__main__':
    unittest.main()
