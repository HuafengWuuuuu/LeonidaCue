import lc_paths as lc
import re
import sqlite3
import struct
from audit_speech_bindings import GAME, blobs
import unittest

from radio_labels import NAMES, radio_label


def native_names(offset):
    # Read just one 1.0.2.1 language resource. Its strings span three pages.
    with (GAME.parent / 'data.rpf').open('rb') as game:
        game.seek(offset - 16)
        start, data = next(blobs(game.read(8 << 20)))
    if start != 16:
        raise ValueError('Unexpected text resource')
    table = data.index(bytes.fromhex('898847a8'))

    def span(index):
        size, address = struct.unpack_from('<IQ', data, table + 4 + 16 * index)
        pos = address - 0x50000000
        if not 0 <= pos <= len(data) - size:
            raise ValueError('Invalid language table bounds')
        return data[pos:pos+size]

    entries, slots = span(0), span(2)
    pages = {n+1:span(n) for n in (3,4,5)}
    wanted = {h for h, _ in NAMES.values()}
    result = {}
    for p in range(0, len(slots), 272):
        for key, ref in struct.iter_unpack('<I4xQ', slots[p+16:p+272]):
            if key not in wanted or not ref:
                continue
            if ref & 0xffffff != 1:
                raise ValueError('Unexpected label reference')
            value, = struct.unpack_from('<Q', entries, (ref >> 24)*16 + 8)
            page = pages[value & 0xfffff]
            off = value >> 20
            text = page[off:page.index(0, off)].decode('utf8')
            result[key] = re.sub(r'~fo(?:[|]FontName=[$]font7)?~', '', text)
    return result


class RadioLabelTests(unittest.TestCase):
    def test_paired_game_labels(self):
        en, zh = native_names(0x19be010), native_names(0x2f2c010)
        aliases = {'WKTT Talk Radio':'WKTT', 'The Wipe Talk Radio':'The Wipe',
                   'Vice City Rap Radio':'VCRR', 'Fuck Marry Murder':'Fuck, Marry, Murder'}
        overrides = {'Vice City Rap Radio', 'The Sniper of La Perle'}
        for key, (h, label) in NAMES.items():
            with self.subTest(key=key):
                self.assertEqual(en[h].lower(), aliases.get(key, key).lower())
                self.assertEqual(zh[h], en[h] if key in overrides else label)

    def test_catalog_station_and_program_coverage(self):
        db = sqlite3.connect(lc.DB.as_uri() + '?mode=ro&immutable=1', uri=True)
        try:
            current = {r[0] for r in db.execute("select distinct role from audio where kind='radio'")}
        finally:
            db.close()
        self.assertFalse({s for s in current if s and s.isascii()} - NAMES.keys())
        self.assertEqual(len({label for _,label in NAMES.values()}), len(NAMES))
        for key, (_, label) in NAMES.items():
            if key!='Snapmatic':
                self.assertRegex(label, r'[一-龥]')
            self.assertNotIn('~', label)
            self.assertEqual(radio_label(key), label)

    def test_display_only(self):
        self.assertEqual(radio_label(' The Chamber 106.6 '), '步室106.6')
        self.assertEqual(radio_label('Emotion 98.3'), '情感98.3')
        self.assertEqual(radio_label('Final Act'), '终结之篇')
        for role in ('新闻', '广告', '播客', '电台'):
            self.assertEqual(radio_label(role), role)
        for role in ('', 'New station', '新台 FM'):
            self.assertEqual(radio_label(role), '电台')
