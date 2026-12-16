"""Extract player-owned stereo rows for the C++ 0.8.2 replay. No audio content."""
import csv
from pathlib import Path
import struct
import sys

def ms(bits):
    n=struct.unpack('<f',struct.pack('<I',int(bits)))[0]
    return int(1000*n) if 0<=n<86400 else 0xffffffff

def export(root,output):
    def rows(name):
        with (root/(name+'.csv')).open(encoding='utf-8-sig') as f:
            yield from csv.DictReader(f)
    frames={r['ms']:r for r in rows('radio_frames')}
    stems={(r['node'],r['generation']) for r in rows('exact_stems') if r['decision']=='exact'}
    with output.open('w') as out:
        for r in rows('radio_samples'):
            g=frames[r['ms']]
            if g['state'] not in ('player_on','tuning_or_invalid_control'):continue
            if (g['station']!=r['owner_station'] or g['control']!=r['control']
                    or (r['node'],r['generation']) not in stems or r['paused']!='0'):continue
            print(r['ms'],r['node'],r['generation'],r['stream'],r['samples'],r['rate'],
                  r['channels'],r['sample'],g['control'],g['station'],g['tuned'],g['track'],
                  ms(g['position_bits']),ms(g['duration_bits']),g['car'],file=out)
if __name__=='__main__':
    export(Path(sys.argv[1]),Path(sys.argv[2]))
