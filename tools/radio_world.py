"""Replay station activity and exact stereo samples without a player/vehicle query.

Use the existing broadcast.py radio_samples.csv export from the same session.
The native station clock was not captured for non-player stations. Exercise the
sample clock and report candidates only, without inventing RMS or visible events.
"""
import lc_paths as lc
from pathlib import Path
import csv
import subprocess
import sys
from collections import Counter

def export(session, root):
    import capture
    with (root/'station_runtime.csv').open('w', newline='') as out:
        w = csv.writer(out)
        w.writerow('ms slot hash control raw634 raw638'.split())
        for t,k,i,j,v in capture.Capture(session).events():
            if k == 'station':
                w.writerow([t,i,*(v[1:5] if v else (0,65535,0,0))])

def replay(root):
    def rows(name):
        with (root/(name+'.csv')).open(encoding='utf-8-sig') as f:
            yield from csv.DictReader(f)
    source = root/'radio_world.txt'
    cursor = rows('station_runtime')
    current = next(cursor, None)
    slots = {}
    result = Counter()
    with source.open('w') as out:
        for f in rows('radio_samples'):
            t = int(f['ms'])
            while current and int(current['ms']) <= t:
                slots[current['slot']] = current
                current = next(cursor, None)
            if f['paused']!='0' or int(f['control'])>204 or f['fmt_codec']!='11':
                continue
            if any(f[x]!=f['fmt_'+x] for x in ('rate','channels','samples')):
                continue
            owners = [s for s in slots.values() if s['control']==f['control']]
            if len(owners)!=1 or owners[0]['hash']!=f['owner_station']:
                result['ambiguous_or_stale']+=1
                continue
            s = owners[0]
            result['included']+=1
            print(t,f['node'],f['generation'],f['stream'],f['samples'],f['rate'],
                  f['channels'],f['sample'],f['control'],s['hash'],s['raw638'],file=out)
    cursor.close()
    dest = root/'radio_world.out'
    with dest.open('w') as out:
        subprocess.run([lc.BUILD / 'test_subtitles.exe','world',source.resolve()],cwd=lc.LOCAL,stdout=out,check=True)
    print(dict(result))
    groups = {}
    for line in dest.read_text().splitlines():
        time,node,station,asset,cue,position,start,end=line.split()
        if 250000<=int(time)<=270000:
            groups.setdefault((station,asset),[]).append((int(time),int(cue)))
    for key,events in groups.items():
        print(*key, events[0][0], events[-1][0],len(set(c for t,c in events)),'cues')

if __name__=='__main__':
    path=Path(sys.argv[1])
    if len(sys.argv)>2:
        export(Path(sys.argv[2]),path)
    replay(path)
