"""Offline, conservative routing diagnostics. No speaker inferred from text, rate or wanted level."""
import lc_paths as lc
import collections
import json
import math
import sqlite3
import sys
from pathlib import Path

def direct(send):
    # Only the verified planar positive-coefficient path. A filter-specific
    # alternate input can differ from the one held in the history ring.
    rms=send['inputRms']
    if (send['blocked'] or send['inverted'] or send['mode']!=1 or
        not math.isfinite(rms) or rms<0 or send.get('alternate',1) or send.get('ramping',1) or
        abs(send['prior']-send['target'])>1e-5):
        return None
    if send['target']<=1e-5:
        return 0.
    return rms*send['target']

def classify(sends):
    if not sends:return 'no_binding'
    active=set()
    unknown=False
    for s in sends:
        if s['blocked']:continue
        if s['inverted'] or s['mode']!=1 or s['prior']<0 or s['target']<0:
            unknown=True
            continue
        if max(s['target'],s['prior'])<=1e-5:continue
        if min(s['target'],s['prior'])<=1e-5:
            unknown=True
            continue
        if s['name'] in ('ScannerPos','ScannerFE','Speech','Radio'):
            active.add(s['name'])
        elif s['name']!='Spatial_Reverb':unknown=True
    if unknown or len(active)>1:return 'ambiguous'
    return next(iter(active)) if active else 'no_direct_route'

def report(path):
    from voice_map import catalog,resolve
    db=sqlite3.connect(lc.DB.as_uri() + '?mode=ro',uri=True)
    cat=catalog(db)
    counts=collections.Counter()
    cache={}
    pending={}
    rows=collections.defaultdict(list)
    session=0
    routes=collections.defaultdict(collections.Counter)
    names=collections.Counter()
    last={}
    stable=collections.Counter()
    with open(path,encoding='utf8') as log:
        for line in log:
            if not line.endswith('\n'):break
            e=json.loads(line)
            if 'session' in e:
                pending.clear()
                session+=1
            if 'mix' in e:
                pending[e['mix'],e['ms']]=e['sends']
            if e.get('state')!='read':continue
            sends=pending.pop((e['voice'],e['ms']),None)
            if sends is None:continue
            key=tuple(e[k] for k in ('dir','ord','stream','length','rate','size'))
            if key not in cache:cache[key]=resolve(db,cat,e)
            opts=cache[key]
            route=classify(sends)
            counts[route]+=1
            names.update((s['name'],s['hash']) for s in sends)
            if len(opts)!=1 or e.get('paused')!=0:continue
            occ=(session,e['voice'],*opts[0])
            routes[occ][route]+=1
            prior=last.get(occ)
            last[occ]=(route,e['ms'])
            if prior and prior[0]==route and 0<e['ms']-prior[1]<=100:
                stable[occ,route]+=1
            for s in sends:
                value=direct(s)
                if value is not None and route==s['name']:
                    rows[session,e['voice'],*opts[0],route].append(value)
                    if '--timeline' in sys.argv:
                        print('level',session,e['ms'],e['voice'],route,s['input'],s['inputRms'],s['target'],value,s['filters'])
    print('observations',counts)
    print('destinations',names)
    for occ,observed in routes.items():
        direct_names=set(observed) & {'Speech','ScannerPos','ScannerFE','Radio'}
        label='unconfirmed'
        if len(direct_names)==1 and not observed['ambiguous']:
            bus=next(iter(direct_names))
            if stable[occ,bus]:
                label=bus
        print('route',*occ,label,dict(observed))
    for key,values in rows.items():
        dbfs=round(20*math.log10(max(values)),2) if max(values)>0 else 'silent'
        print(*key,len(values),'max estimated channel RMS dBFS',dbfs)

if __name__=='__main__':report(Path(sys.argv[1]))
