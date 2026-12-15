import unittest
from station_catalog import labels


class StationLabelTests(unittest.TestCase):
    def test_duplicate_ref_is_single_source(self):
        refs=[dict(station='Flash FM',kind='intro'),dict(station='Flash FM',kind='dj_intro')]
        self.assertEqual(labels(refs)['label'],'Flash FM')

    def test_no_guess_for_shared_content(self):
        refs=[dict(station=s,program='Shared') for s in ('A','B')]
        self.assertEqual(labels(refs)['label'],'')
        self.assertEqual(labels(refs)['sources'],['A','B'])
        self.assertEqual(labels([dict(kind='dj_intro')])['label_basis'],'unknown')

    def test_program_only(self):
        self.assertEqual(labels([dict(program='Show')])['label_basis'],'single_program')
        self.assertEqual(labels([dict(program='Show'),dict(program='Other')])['label'],'')


if __name__=='__main__':
    unittest.main()
