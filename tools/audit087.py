"""Aggregate existing diagnostic CSVs only, without reading audio or assigning speakers."""
import lc_paths as lc
import collections
import csv
import math
import statistics
from pathlib import Path


def rows(root, name):
    with (root/(name+'.csv')).open(encoding='utf-8-sig') as f:
        yield from csv.DictReader(f)


def speakers(root):
    people=collections.defaultdict(set)
    for row in rows(root,'variation_candidates'):
        people[row['node'],row['generation'],row['asset']].add(row['person'])
    return collections.Counter(len(people[r['node'],r['generation'],r['asset']])
        for r in rows(root,'source_selection') if r['kind']=='npc')


def db(v):
    return round(20*math.log10(max(v,1e-6)),1)


def songs(root):
    by_node={(r['node'],r['generation']):r['asset'] for r in rows(root,'exact_stems')
             if r['kind']=='music' and r['decision']=='exact'}
    identities={(r['ms'],r['node']):by_node[r['node'],r['generation']]
        for r in rows(root,'radio_samples') if (r['node'],r['generation']) in by_node}
    upstream={}
    downstream={}
    for r in rows(root,'returns086'):
        k=r['ms'],r['tick'],r['lane']
        peak=float(r['output'])
        if r['stage']!='source':
            downstream[k]=max(downstream.get(k,0),peak)
        elif asset:=identities.get((r['ms'],r['node'])):
            key=k+(asset,)
            if key not in upstream or upstream[key][1]<peak:
                upstream[key]=(float(r['rms']),peak)
    energy=collections.defaultdict(list)
    passes=collections.Counter()
    for key,(raw,source) in upstream.items():
        receiver=downstream.get(key[:3],-1)
        energy[key[3]].append((raw,source,receiver))
        if receiver>=10**(-35/20):
            for limit in (-15,-20,-35):
                if source>=10**(limit/20):passes[limit]+=1
    with (root/'song-levels087.csv').open('w',newline='') as f:
        w=csv.writer(f)
        w.writerow(['asset','samples','input_median_db','source_median_db','max_receiver_db','source_ge_minus15','source_ge_minus20'])
        for asset,values in sorted(energy.items()):
            raw,src,rx=zip(*values)
            w.writerow([asset,len(src),db(statistics.median(raw)),db(statistics.median(src)),
                        db(max(rx)) if max(rx)>0 else '',sum(x>=10**(-15/20) for x in src),sum(x>=.1 for x in src)])
    print('songs, samples, paired snapshots above thresholds',len(energy),len(upstream),passes)


if __name__=='__main__':
    for file in sorted(lc.BUILD.glob('*/variation_candidates.csv')):
        if (file.parent/'source_selection.csv').exists():
            print(file.parent,speakers(file.parent))
    songs((lc.BUILD / 'review085'))
