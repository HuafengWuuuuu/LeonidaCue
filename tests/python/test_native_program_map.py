"""Regression checks for the previously unmapped radio stem records."""
import unittest
from track_fixtures import require_track_tables
from native_program_map import resolve, select, Wave


class RadioProgramTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        require_track_tables()
        cls.report,cls.rows=resolve()

    def test_legacy_and_extra(self):
        s=self.report
        self.assertEqual(s['legacy_unchanged'],1899)
        self.assertEqual((s['sound_descriptors'],s['multi_ref'],s['wave_rows']),(2703,6,2715))
        self.assertEqual(s['by_category'],{'news':130,'banter':402,'ident':6})
        self.assertEqual(len({r['audio_id'] for r in self.rows}),538)
        self.assertEqual(len({r['track'] for r in self.rows}),538)
        self.assertEqual((s['cues'],s['station_count'],s['upstream_pair_checks']),(5528,18,50))
        self.assertEqual(len(s['extra_0c11_without_assignment']),7)
        self.assertTrue(all((int(r['wave_hash'],16)&0x1fffffff)==int(r['stream'],16)
                            for r in self.rows))

    def test_shared_stream_stays_distinct(self):
        shared=[r for r in self.rows if r['stream']=='10a360f5']
        self.assertEqual(len(shared),7)
        self.assertEqual(len({r['station'] for r in shared}),7)
        self.assertEqual(len({r['bank_hash'] for r in shared}),7)
        flash,=[r for r in shared if r['label']=='Flash FM']
        self.assertEqual((flash['station'],flash['track'],flash['sound'],flash['wave_key']),
                         ('89290e4e','8672af51','b18b45c3','73ba3a24'))
        self.assertEqual((flash['bank_hash'],flash['wave_hash'],flash['audio_id']),
                         ('29409c4b','b0a360f5','audio_173abb000_00000000_10a360f5'))
        self.assertEqual(flash['cue_count'],3)
        self.assertFalse(flash['upstream_pair_present'])

    def test_news_has_no_station_assignment(self):
        self.assertEqual(self.report['news_group'],'5e40d848')
        for item in self.rows:
            if item['category']=='news':
                self.assertEqual((item['label'],item['station'],item['stream_candidates']),('','',1))

    def test_no_arbitrary_first_match(self):
        w=Wave(1,0,6000,2,'0c11',123,456)
        entries=[(9,w),(8,w)]
        names={7:'A',6:'B'}
        owners={9:{7},8:{6}}
        self.assertFalse(select(entries,'banter',set(),names,owners))
        self.assertFalse(select(entries,'banter',{'A','B'},names,owners))
        self.assertFalse(select(entries,'news',set(),names,owners))
        self.assertEqual(select(entries,'banter',{'B'},names,owners),[(8,w,6)])
        names[6]='A'
        self.assertEqual(len(select(entries,'banter',{'A'},names,owners)),2)


if __name__=='__main__':
    unittest.main()
