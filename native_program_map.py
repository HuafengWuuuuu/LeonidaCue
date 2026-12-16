"""Follow sound -> wave references, including short radio inserts and news.
Candidate mapping only. No capture processing and no changes to the installed index.
"""
from collections import Counter,defaultdict
from dataclasses import dataclass
from pathlib import Path
import argparse
import csv
import json
import struct

from native_station_graph import raw,build,read_db,require,ident
from station_catalog import rows,ROOT,GAME

MASK=0x1fffffff


@dataclass(frozen=True)
class Wave:
    sound:int
    slot:int
    duration_ms:int
    wave_key:int
    form:str
    bank:int
    wave:int


def sound_records(descriptors):
    """W table revision checked by build(). Never use adjacency between records."""
    w=raw.w
    def u(p):
        return raw.u(w,p)
    pos=8+u(4)
    for _ in range(2):
        pos+=4+u(pos)
    n=u(pos)
    pos+=4
    entries=sorted((v+8,k) for k,v in struct.iter_unpack('<II',w[pos:pos+8*n]))
    entries.append((8+u(4),None))
    bounds={k:(p,q) for (p,k),(q,_) in zip(entries,entries[1:])}
    require(len(bounds)==n,'sound table keys')
    pos+=8*n
    for _ in range(3):
        pos+=4+u(pos)*4
    require(pos+4==0xbf49cb,'wave reference table')
    for t,s in descriptors.items():
        p,q=bounds[s]
        if w[p:p+5]!=bytes.fromhex('080b000102'):
            require(t==0x66095e0e and w[p]==6,'unsupported sound type')
            continue
        count=w[p+20]
        require(q-p==21+count*4 and w[p+19]==12,'sound references')
        for j in range(count):
            row=u(p+21+4*j)
            off=pos+4+row*8
            require(row<u(pos) and u(off+4)==2,'wave reference kind')
            child=u(off)
            a,z=bounds[child]
            if w[a:a+2]==bytes.fromhex('0c00') and z-a in (13,21):
                delta=2
            elif w[a:a+5]==bytes.fromhex('0c11004003') and z-a==16:
                delta=5
            else:
                raise ValueError('unexpected wave layout '+ident(child))
            yield t,Wave(s,j,u(p+15),child,w[a:a+2].hex(),u(a+delta),u(a+delta+4))


def select(entries,category,source,names,owners):
    if category=='news' and not source:
        # Do not invent a station for news. A unique descriptor and a separate list are required.
        return [(t,w,None) for t,w in entries if w.form=='0c00' and not owners.get(t)]
    if category not in ('banter','ident') or len(source)!=1:
        return []
    return [(t,w,s) for t,w in entries if w.form=='0c11' for s in owners.get(t,())
            if names.get(s) in source]


def resolve():
    graph=build()
    _,_,groups,desc,old,music,_,_,names,tracks,_=graph
    waves=list(sound_records(desc))
    refs=defaultdict(list)
    owners=defaultdict(set)
    sound=defaultdict(list)
    for t,w in waves:
        refs[w.wave&MASK].append((t,w))
        sound[t].append(w)
    for s,ts in tracks.items():
        for t in ts:
            owners[t].add(s)
    legacy={int(t,16):(int(s,16),int(bk,16),int(h,16),ms) for t,s,bk,h,ms in raw.records()}
    for t in old.keys()|music.keys():
        w,=sound[t]
        require((w.sound,w.bank,w.wave,w.duration_ms)==legacy[t],'legacy mismatch '+ident(t))
    catalog=read_db('radio')
    checked={r['audio_id']:r for r in rows(ROOT,GAME.parent)}
    known=set(old.values())
    pending={k:d for k,d in catalog.items() if d.get('layout')=='stem' and k not in known}
    result=[]
    news=set()
    used=set()
    for audio,d in sorted(pending.items()):
        item=checked[audio]
        stream=int(item['child'],16)
        candidates=refs[stream]
        source=set(item['sources'])
        category,=item['categories']
        options=select(candidates,category,source,names,owners)
        require(len(options)==1,'not unique '+audio)
        t,w,s=options[0]
        require(t not in old and t not in music and t not in used,'track conflict '+ident(t))
        require(len(sound[t])==1 and stream==w.wave&MASK,'wave conflict '+audio)
        used.add(t)
        if category=='news':
            require(len(candidates)==1,'ambiguous news '+audio)
            news.add(t)
        else:
            require(owners[t]=={s},'multiple possible stations '+ident(t))
        pairs={(int(r['bank_hash'],16),int(r['wave_hash'],16)) for r in d.get('wave_references',[])}
        require(not pairs or (w.bank,w.wave) in pairs,'conflicting upstream wave '+audio)
        result.append(dict(audio_id=audio,category=category,station=ident(s) if s else '',
                           label=names.get(s,''),track=ident(t),sound=ident(w.sound),
                           wave_key=ident(w.wave_key),form=w.form,bank_hash=ident(w.bank),
                           wave_hash=ident(w.wave),stream=ident(stream),file_offset=item['file_offset'],
                           stream_candidates=len(candidates),upstream_pair_present=int(bool(pairs)),
                           duration_ms=w.duration_ms,catalog_minus_native_ms=round(d['duration']*1000-w.duration_ms,3),
                           cue_count=item['cue_count'],basis='news_list_and_stream' if s is None else 'station_and_stream'))
    # Cross-check AFTER selection. Group identity did not participate in station assignment.
    complete=[ident(g) for g,(_,ts) in groups.items() if set(ts)==news and len(ts)==len(news)]
    require(complete==['5e40d848'] and len(news)==130,'news group mismatch')
    require(len(result)==538 and len(known)+len(result)==1639,'incomplete catalog')
    deltas=[r['catalog_minus_native_ms'] for r in result]
    remaining=[ident(t) for t,ws in sound.items() if any(w.form=='0c11' for w in ws) and t not in used]
    summary=dict(legacy_unchanged=len(old)+len(music),sound_descriptors=len(sound),
                 multi_ref=sum(len(ws)>1 for ws in sound.values()),wave_rows=len(waves),
                 extra_candidates=len(result),unique_tracks=len(used),
                 by_category=dict(Counter(r['category'] for r in result)),
                 station_count=len({r['station'] for r in result if r['station']}),
                 news_group=complete[0],upstream_pair_checks=sum(r['upstream_pair_present'] for r in result),
                 extra_0c11_without_assignment=sorted(remaining),
                 min_delta_ms=min(deltas),max_delta_ms=max(deltas),
                 cues=sum(r['cue_count'] for r in result))
    return summary,result


def write(out):
    summary,result=resolve()
    out.mkdir(parents=True,exist_ok=True)
    with (out/'additional_programs.csv').open('w',encoding='utf-8-sig',newline='') as f:
        writer=csv.DictWriter(f,fieldnames=list(result[0]))
        writer.writeheader()
        writer.writerows(result)
    text=json.dumps(summary,indent=2)
    (out/'additional_programs.json').write_text(text+'\n',encoding='utf8')
    print(text)


if __name__=='__main__':
    ap=argparse.ArgumentParser()
    ap.add_argument('output',type=Path)
    write(ap.parse_args().output)
