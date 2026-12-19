"""Static radio membership and original station lookup branches."""
import unittest
from track_fixtures import require_track_tables

from native_station_graph import build,station_label
from audio_machine import Game, AudioMachine


class MembershipTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        require_track_tables()
        cls.graph=build()
        cls.g=Game()

    def test_graph_closure(self):
        report,stations,groups,desc,*_=self.graph
        self.assertEqual((len(stations),len(groups),len(desc)),(143,493,2704))
        self.assertEqual(report['indirect_groups'],272)
        self.assertEqual(report['unattached_groups'],119)
        refs={t for _,ts in groups.values() for t in ts}
        self.assertEqual(desc.keys()-refs,set())
        self.assertEqual(refs-desc.keys(),{0xe0528a25})
        self.assertEqual(report['missing_sound_records'],['66095e0e'])
        self.assertEqual((report['attached_tracks'],report['attached_music'],
                          report['attached_radio']),(2527,795,1080))

    def test_held_out_adverts(self):
        report,*_=self.graph
        self.assertEqual(report['shared_categories'],['advert'])
        self.assertEqual((report['shared'],report['exact_source_sets']),(208,208))
        self.assertEqual(report['names_with_multiple_anchors'],20)
        self.assertEqual(report['named_candidates'],24)
        _,_,_,_,_,_,sources,anchors,_,tracks,shared=self.graph
        self.assertEqual(anchors[0x89290e4e],{'Flash FM':33})
        self.assertEqual(station_label(0x89290e4e,0x15614c12,self.graph),'Flash FM')
        self.assertEqual(station_label(0x6c585bec,0x15614c12,self.graph),'Emotion 98.3')
        self.assertIsNone(station_label(None,0x15614c12,self.graph))
        self.assertIsNone(station_label(0x89290e4e,0x97ad8b4c,self.graph))
        for t in shared:
            self.assertEqual({station_label(s,t,self.graph) for s in tracks if t in tracks[s]},sources[t])

    def test_unattached_and_single_anchor(self):
        _,stations,groups,_,radio,_,_,_,names,tracks,_=self.graph
        self.assertIn(0x97ad8b4c,radio)
        self.assertFalse(stations[0x48548c26])
        self.assertIn(0x97ad8b4c,groups[0x4ab68b88][1])
        self.assertNotIn(0x97ad8b4c,set().union(*tracks.values()))
        self.assertNotIn(0xacbc6409,names)
        self.assertIsNone(station_label(0xacbc6409,next(iter(tracks[0xacbc6409])),self.graph))

    def test_original_group_walk(self):
        m=AudioMachine(self.g,(0x12df1a0,0x4dd3330,0x5086440))
        st,desc,group,child,obj=0x20000,0x30000,0x40000,0x50000,0x60000
        m.put(st+0x360,'Q',desc)
        m.put(desc+0x3c,'I',2)
        m.put(desc+0x40+12,'II',0x12345,0x23456)
        m.call(0x12df1e9,end=0x4dd3330,RAX=desc,R12=1)
        self.assertEqual((m.reg('ECX'),m.reg('RSI')),(0x12345,3))
        m.put(group+0x44,'IHHI',0xabcd,1,0x1234,0x5678)
        m.call(0x12df25e,end=0x4dd3330,R13=group)
        self.assertEqual(m.reg('ECX'),0xabcd)
        m.put(child+8,'II',1,0x6789)
        for indirect in (False,True):
            m.call(0x12df2c4 if indirect else 0x12df30d,end=0x5086440,RBP=child,R13=group)
            self.assertEqual(m.reg('ECX'),0x6789 if indirect else 0x5678)
            self.assertEqual(m.reg('R8D'),15)
            # Substitute only the resolved descriptor, test pointer comparison and group stride.
            addr=0x12df2e0 if indirect else 0x12df32a
            m.call(addr,end=0x12df34a,RDI=obj,RAX=obj,RBX=st,RSI=3)
            self.assertEqual(m.reg('R14D'),0x23456)
            m.call(addr,end=0x12df2f0,RDI=obj,RAX=obj+1,RBX=st,RSI=3,
                   RBP=child if indirect else 0,R13=0 if indirect else group)

if __name__=='__main__':
    unittest.main()
