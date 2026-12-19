"""Correlate offline results by generation and time. Do not treat a text digest as an audio ID."""
import lc_paths as lc
import ast
import collections
import csv
import json
import sqlite3
import sys
from pathlib import Path

def read(p):
    with p.open(encoding='utf-8-sig') as f:
        yield from csv.DictReader(f)

def write(out,name,header,rows):
    with (out/(name+'.csv')).open('w',encoding='utf-8-sig',newline='') as f:
        w=csv.writer(f)
        w.writerow(header.split())
        w.writerows(rows)

def compare(out,library):
    db=sqlite3.connect(library.resolve().as_uri()+'?mode=ro',uri=True)
    evidence=collections.Counter()
    variants=collections.Counter()
    catalog=collections.defaultdict(set)
    instances={}
    clips=collections.defaultdict(list)
    events=collections.defaultdict(list)
    result=[];counts=collections.Counter()
    dual={(r['node'],r['generation']) for r in read(out/'dual_input.csv')}
    for r in read(out/'markers.csv'):
        if r['kind']=='16':
            events[r['object']].append((int(r['ms']),int(r['after'])))
    for r in read(out/'sources.csv'):
        raw=r['matches_or_candidates']
        if not raw:continue
        item=ast.literal_eval(raw)
        if isinstance(item,tuple):
            candidates=item[1]
            variants[len(candidates),candidates[0][0] if len(candidates)==1 else '-']+=1
            continue
        key=r['node'],r['generation']
        names=ast.literal_eval(r['positive_input'])
        dsp=any(n.startswith('SpchDsp_') for n in names)
        route=('dual' if key in dual else 'both' if dsp and 'Speech' in names else 'dsp' if dsp
               else 'speech' if 'Speech' in names else 'radio_dj' if any(n.startswith('RadioDjSc_') for n in names)
               else 'other_or_missing')
        for kind,asset in item:
            role=db.execute('select role from audio where kind=? and id=?',(kind,asset)).fetchone()
            catalog[kind].add(asset)
            evidence[kind,role[0] if role else '',route]+=1
        if len(item)==1:instances[key]=(*item[0],route)
    for r in read(out/'instances.csv'):
        key=r['object'],r['generation']
        if r['type']=='source' and key in instances:
            kind,asset,route=instances[key]
            clips[kind,asset].append((*key,route,int(r['first_ms']),int(r['last_change_ms']),int(r['ring_agreements'])))
    for r in read(out/'native.csv'):
        times=events[r['handle']]
        for kind,asset,a,b in ast.literal_eval(r['possible_same_text']):
            # When a handle reappears, handle-only markers cannot identify the generation.
            if len(times)!=2 or times[0][1]!=1 or times[1][1]!=0:
                counts['ambiguous_handle']+=1
                continue
            start,end=times[0][0],times[1][0]
            for node,gen,route,first,last,pairs in clips[kind,asset]:
                overlap=max(0,min(end,last)-max(start,first))
                verdict='overlap' if overlap and pairs else 'insufficient'
                counts[verdict]+=1
                result.append((r['handle'],r['generation'],start,end,kind,asset,node,gen,first,last,route,pairs,overlap,verdict))
    write(out,'native_windows','handle handle_gen start end kind id node source_gen first last_change route ring_checks overlap_ms review',sorted(result,key=lambda row:row[2]))
    write(out,'role_routes','catalog role route count',((*k,v) for k,v in evidence.items()))
    if (out/'exact_stems.csv').exists():
        for r in read(out/'exact_stems.csv'):
            n=int(r['stream_candidates'])
            variants[n,r['kind'] if n==1 else '-']+=1
    write(out,'stem_candidates','options unique_kind count',((*k,v)for k,v in variants.items()))
    tracks=[]
    for r in read(out/'tracks.csv'):
        for kind,count in db.execute('select kind,count(*) from cue where id=? group by kind',(r['subtitle_asset'],)):
            tracks.append((r['native_track'],kind,count,r['duration_match']))
    write(out,'track_cues','native_track kind cues duration_match',tracks)
    db.close()
    print('Catalog IDs', {k:len(v) for k,v in catalog.items()}, 'text/time checks',dict(counts),'cue rows',sum(t[2] for t in tracks))

if __name__=='__main__':
    compare(Path(sys.argv[2]) if len(sys.argv)>2 else Path(sys.argv[1])/'analysis',lc.DB)
