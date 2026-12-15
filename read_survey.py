"""Read 0.7.1 bounded logs. No game or archive access needed."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path

def combine(events):
    totals=defaultdict(Counter)
    for row in events:
        if 'survey' not in row:
            continue
        for hist,n in [('types','active'),('leaves','validVoices'),('legacy','eligible'),
                       ('slots','eligible'),('slotShapes','eligible')]:
            if sum(row[hist].values())!=row[n]:
                raise ValueError(f"{row['survey']} {hist} != {n}")
        for key,val in row.items():
            if isinstance(val,dict):
                totals[key].update(val)
            elif isinstance(val,int) and key!='survey':
                totals['counts'][key]+=val
        totals['counts']['windows']+=1
    return totals

def rows(path):
    with path.open(encoding='utf-8',errors='replace') as f:
        for line in f:
            if line.startswith('{') and line.endswith('\n'):
                yield json.loads(line)

def main(app):
    start=None
    intervals=[]
    sends=Counter()
    edges=Counter()
    for row in rows(app/'leonida-voices.log'):
        if 'session' in row:
            start=row['session']
            intervals.clear()
            sends.clear()
            edges.clear()
        if 'edge' in row:
            v=row['coeffMax']
            edges[row['srcHash'],row['dstHash'],'unknown' if v is None else 'zero' if v==0 else 'nonzero']+=1
        if 'survey' in row:
            intervals.append(row)
        if 'mix' in row:
            sends.update(s['hash'] for s in row['sends'])
    if not start or not intervals:
        raise SystemExit('No 0.7.1 survey in latest session')
    totals=combine(intervals)
    end=intervals[-1]['survey']
    perf=Counter()
    tracks=Counter()
    for row in rows(app/'leonida.log'):
        if start<=row.get('perf',0)<=end:
            for k,v in row.items():
                if k.startswith('max') or k=='full':
                    perf[k]=max(perf[k],v)
                elif k!='perf':
                    perf[k]+=v
        if start<=row.get('ms',0)<=end and 'track' in row:
            tracks[row['track']]+=1
    print('session',start,'last complete window',end)
    print('tracks',tracks,'direct sends',sends)
    print('configured bus links, coefficient class',edges)
    print('perf',perf,'wall us/call',round(perf['wallUs']/max(1,perf['calls']),1))
    for key,values in totals.items():
        print(key,len(values),values.most_common(24))
    print('last nonempty layer example',next((e['examples'][0] for e in reversed(intervals) if e['examples']),None))

if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('--app',type=Path,default=Path('E:/Game/vodka-win64-070-1816/app'))
    main(p.parse_args().app)
