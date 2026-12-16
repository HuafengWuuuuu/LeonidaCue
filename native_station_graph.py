"""Offline station membership in the original 1.0.2.1 audio tables.
No player, vehicle or device inputs. This graph cannot assert current playback.
"""
from collections import Counter, defaultdict
from contextlib import closing
import argparse
import csv
import hashlib
import json
from pathlib import Path
import sqlite3
import struct

from audio_index import Game
from audit_native_catalog import ROOT
import radio_map as raw

DIGEST = ('2400fd0e19b1638d4762c53d0869b1c071c1356586077810979b19f81862ae08',
          '6ee6638ac7f5b1ad308a6f6971500434b1f03272a02cf14daa3efe2ebd236a7d')


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def ident(value):
    return f'{value:08x}'


def table():
    """Only follow typed references. Keep unreferenced playlists separate."""
    require(tuple(hashlib.sha256(x).hexdigest() for x in (raw.b,raw.w)) == DIGEST,
            'unverified radio tables')
    b=raw.b
    u=lambda p: raw.u(b,p)
    pos=8+u(4)
    end=pos
    for _ in range(2):
        pos+=4+u(pos)
    count=u(pos)
    pos+=4
    entries=sorted((offset+8,k) for k,offset in
                   struct.iter_unpack('<II',b[pos:pos+count*8]))
    entries.append((end,None))
    index={k:(p,q) for (p,k),(q,_) in zip(entries,entries[1:])}
    require(count==len(index) and all(p<q for p,q in index.values()),'record bounds')
    pos+=count*8
    pos+=4+4*u(pos)
    require(b[pos:pos+8]==bytes(8),'intervening sections')
    refs=pos+12
    require(refs==0x77c43b,'reference table')
    def resolve(p,tag=4):
        row=u(p)
        require(row<u(refs-4) and u(refs+8*row+4)==tag,'reference kind')
        return u(refs+8*row)
    return index,resolve


def parse():
    index,resolve=table()
    b=raw.b
    u=lambda p: raw.u(b,p)
    stations,groups,descriptors={},{},{}
    for k,(p,q) in index.items():
        kind=b[p]
        if kind==16:
            require(q-p>=64 and u(p+8)==k and 64+12*u(p+60)<=q-p,'station record')
            stations[k]=[resolve(p+64+12*i) for i in range(u(p+60))]
        elif kind==17:
            n=struct.unpack_from('<H',b,p+72)[0]
            require(q-p>=76 and q-p==76+4*n,'group record')
            ref=u(p+68)
            if ref==0xffffffff:
                child=None
                items=[resolve(p+76+4*i) for i in range(n)]
            else:
                child=resolve(p+68)
                a,z=index[child]
                require(n==0 and b[a]==2 and z-a==12+4*u(a+8),'indirect list')
                items=[resolve(a+12+4*i) for i in range(u(a+8))]
            groups[k]=(child,items)
        elif kind==15:
            require(q-p==20 and u(p+8)==k,'track descriptor')
            descriptors[k]=resolve(p+12,2)
    require(all(g in groups for gs in stations.values() for g in gs),'unresolved group')
    missing={t for _,ts in groups.values() for t in ts if t not in descriptors}
    require(not missing.intersection(index),'wrong track kind')
    return stations,groups,descriptors,missing


def read_db(folder):
    path=(ROOT/folder/'tracks.sqlite').resolve().as_uri()+'?mode=ro&immutable=1'
    with closing(sqlite3.connect(path,uri=True)) as db:
        return {k:json.loads(info) for k,info in db.execute('select id,info from tracks')}


def build():
    Game()
    stations,groups,desc,missing=parse()
    songs=read_db('music')
    catalog=read_db('radio')
    records={int(t,16):(s,ms) for t,s,_,_,ms in raw.records()}
    require(all(desc[t]==int(s,16) for t,(s,_) in records.items()),'track sound reference')
    for k,item in songs.items():
        rec=item['game_recording']
        require(records[int(k,16)]==(rec['sound_hash'],rec['duration_ms']),'song mismatch')
    mapped=list(raw.links((k,None,item) for k,item in catalog.items()))
    radio={int(t,16):a for t,a,*_ in mapped}
    require(len(mapped)==len(radio)==len(set(radio.values()))==1101,'radio join')
    music={int(k,16):k for k in songs}
    require(not radio.keys()&music.keys(),'ambiguous track type')
    sources={t:{r['station'].strip() for r in catalog[a]['refs'] if r.get('station')}
             for t,a in radio.items()}
    tracks={s:{t for group in gs for t in groups[group][1]} for s,gs in stations.items()}
    # Do not use the shared adverts to name stations. They are held out for comparison.
    anchors={s:Counter(next(iter(sources[t])) for t in ts
                       if t in sources and len(sources[t])==1) for s,ts in tracks.items()}
    names={s:next(iter(a)) for s,a in anchors.items() if len(a)==1 and sum(a.values())>=2}
    owners=defaultdict(set)
    for s,ts in tracks.items():
        for t in ts:
            owners[t].add(s)
    shared={}
    for t,expected in sources.items():
        if len(expected)>1:
            got={names.get(s) for s in owners[t]}
            shared[t]=bool(got==expected and None not in got)
    all_items=set().union(*tracks.values())
    summary=dict(station_records=len(stations),stations_without_groups=sum(not v for v in stations.values()),
                 groups=len(groups),indirect_groups=sum(c is not None for c,_ in groups.values()),
                 unattached_groups=len(groups.keys()-{g for gs in stations.values() for g in gs}),
                 descriptors=len(desc),missing_descriptors=sorted(map(ident,missing)),
                 missing_sound_records=sorted(map(ident,desc.keys()-records.keys())),
                 attached_tracks=len(all_items),attached_music=len(all_items&music.keys()),
                 attached_radio=len(all_items&radio.keys()),names_with_multiple_anchors=len(names),
                 named_candidates=sum(len(a)==1 for a in anchors.values()),
                 shared=len(shared),exact_source_sets=sum(shared.values()),
                 shared_categories=sorted({r['category'] for t in shared for r in catalog[radio[t]]['refs']}),
                 music_outside_station_lists=sorted(map(ident,music.keys()-all_items)),
                 radio_outside_station_lists=sorted(map(ident,radio.keys()-all_items)))
    return summary,stations,groups,desc,radio,music,sources,anchors,names,tracks,shared


def station_label(station,track,graph):
    """Caller must supply the station and track of the SAME verified program instance.
    Only resolves source labels. Neither a speaker identity nor a subtitle display gate.
    """
    _,_,_,_,radio,music,sources,_,names,tracks,shared=graph
    if station not in names or track not in tracks[station]:
        return None
    label=names[station]
    if track in music:
        return label
    if track in radio and label in sources[track] and shared.get(track,True):
        return label
    return None


def write(out):
    graph=build()
    summary,stations,groups,desc,radio,music,_,anchors,names,tracks,_=graph
    out.mkdir(parents=True,exist_ok=True)
    with (out/'station_names.csv').open('w',encoding='utf-8-sig',newline='') as f:
        writer=csv.writer(f)
        writer.writerow(('station','label','anchor_counts','groups','distinct_tracks'))
        for s in sorted(stations):
            writer.writerow((ident(s),names.get(s,''),json.dumps(anchors[s],sort_keys=True),
                             len(stations[s]),len(tracks[s])))
    with (out/'program_paths.csv').open('w',encoding='utf-8-sig',newline='') as f:
        writer=csv.writer(f)
        writer.writerow(('station','group_slot','group','indirect_list','item_slot','track',
                         'sound','library','audio_id','station_label'))
        for s,gs in [*sorted(stations.items()),(None,sorted(groups.keys()-{g for ls in stations.values() for g in ls}))]:
            for j,g in enumerate(gs):
                c,ts=groups[g]
                for i,t in enumerate(ts):
                    writer.writerow((ident(s) if s is not None else '',j if s is not None else '',ident(g),
                                     ident(c) if c is not None else '',i,ident(t),
                                     ident(desc[t]) if t in desc else '',
                                     'music' if t in music else 'radio' if t in radio else '',
                                     music.get(t,radio.get(t,'')),station_label(s,t,graph) or ''))
    text=json.dumps(summary,indent=2,ensure_ascii=False)
    (out/'station_summary.json').write_text(text+'\n',encoding='utf8')
    print(text)


if __name__=='__main__':
    ap=argparse.ArgumentParser()
    ap.add_argument('output',type=Path)
    write(ap.parse_args().output)
