"""Align a local presentation trace with a completed capture using shared handles."""
import csv,json,statistics,sys
from pathlib import Path
from collections import Counter

def audit(trace,folder):
    with trace.open(encoding='utf-8') as f:
        rows=list(csv.DictReader(f,delimiter='\t'))
    markers=[json.loads(line) for line in (folder/'markers.jsonl').read_text().splitlines()]
    shown={r['handle']:int(r['ms']) for r in rows if r['event']=='visible'}
    start={str(r['a']):r['ms'] for r in markers if r['kind']==16 and r['c']==1}
    end={str(r['a']):r['ms'] for r in markers if r['kind']==16 and r['c']==0}
    common=shown.keys() & start.keys()
    if not common:raise ValueError('No shared visible handle')
    shift=statistics.median(shown[h]-start[h] for h in common)
    consistent={h for h in common if abs(shown[h]-start[h]-shift)<=120}
    if len(consistent)<0.9*len(common):raise ValueError('Trace and capture do not align')
    native=[(start[h],end[h]) for h in start if h not in shown and h in end]
    print('aligned handles',len(consistent),'offset ms',shift)
    for kind in '0123':
        tokens=Counter()
        interrupted=Counter()
        for r in rows:
            if r['kind']!=kind:continue
            h=r['handle']
            if r['event']=='visible' and h in consistent and h in end:
                tokens[r['token']]+=end[h]-start[h]
            if r['event']=='native_priority':
                t=int(r['ms'])-shift
                if not 0<=t<=max(end.values()):continue
                if any(a-8<=t<=b+8 for a,b in native):interrupted['visible']+=1
                elif any(0<=a-t<400 for a,b in native):interrupted['upcoming']+=1
                else:interrupted['no_visible_within_400ms']+=1
        print(kind,'confirmed tokens with both edges',len(tokens),'under 300ms',sum(t<300 for t in tokens.values()),'priority',dict(interrupted))
    for r in markers:
        if r['kind']==15:
            print('wanted',r['ms'],r['b'],r['c'])
            for x in rows:
                if x['event']=='visible' and x['kind']=='0' and x['handle'] in consistent:
                    delta=start[x['handle']]-r['ms']
                    if abs(delta)<=10000:print('  offset ms',delta,'handle',x['handle'],'asset',x['asset'])
if __name__=='__main__':audit(*map(Path,sys.argv[1:3]))
