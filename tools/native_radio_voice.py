"""Static radio speech references. No live device, playback or speaker inference."""
from collections import Counter
from pathlib import Path
import argparse
import csv
import json

from audit_native_catalog import suffix_key, MASK, directory
from native_station_graph import raw, build, table, ident, require, read_db
from audio_index import GAME


def initial_stations():
    index,resolve=table()
    b=raw.b
    lists={k:(p,q) for k,(p,q) in index.items() if b[p]==14}
    require(set(lists)=={name_key('radio_stations_01')},'station lists')
    (p,q),=lists.values()
    require(q-p==8+4*b[p+5],'list bounds')
    ids=[resolve(i) for i in range(p+8,q,4)]
    require(len(set(ids))==len(ids) and all(b[index[k][0]]==16 for k in ids),'station refs')
    return set(ids)


def station_voices():
    index,resolve=table()
    b=raw.b
    u=lambda p: raw.u(b,p)
    owners={}
    for station,(p,end) in index.items():
        if b[p]!=0x10 or u(p+28)==0xffffffff:
            continue
        require(p+32<=end and u(p+8)==station,'station header')
        first=resolve(p+28)
        begin,limit=index[first]
        if b[begin]==0x38:
            children={first}
        else:
            require(b[begin]==0x1f and begin+8<=limit,'voice container')
            children=set()
            at=begin+8
            for _ in range(b[begin+5]):
                require(at+5<=limit,'voice branch')
                children.add(resolve(at))
                count=b[at+4]
                at+=8+count*4
                require(at<=limit,'voice conditions')
            require(at==limit,'voice branch end')
        for child in sorted(children):
            start,stop=index[child]
            require(b[start]==0x38 and start+16+u(start+12)*4==stop,'voice record')
            voice=resolve(start+8,1)
            require(voice not in owners,'voice with multiple owners')
            owners[voice]=(station,first,child)
    require(len(owners)==sum(b[p]==0x38 for p,_ in index.values())==20,'voice coverage')
    return owners


def hash_seed(name):
    x=0
    for c in name.encode('ascii'):
        x=((x+c)*1025)&0xffffffff
        x^=x>>6
    return x


def name_key(name):
    base,take=name.rsplit('_',1)
    require(name==base+'_%02d'%int(take),'name shape')
    return suffix_key(hash_seed(base),int(take))


def lookup(records,*,station=None,voice=None,stream=None,bank=None):
    """Static identity only. Require an actual stream plus a verified bank or voice."""
    if stream is None or (voice is None and bank is None):
        return None
    filters={'station':station,'voice':voice,'stream':stream,'bank':bank}
    hits=[r for r in records if all(r[k]==v for k,v in filters.items() if v is not None)]
    return hits[0] if len(hits)==1 else None


def collect():
    graph=build()
    names=graph[8]
    owners=station_voices()
    initial=initial_stations()
    require(all(s in initial for s,_,_ in owners.values()),'unlisted station voice')
    by_name={names[s]:s for s,_,_ in owners.values()}
    require(len(by_name)==18,'station names')
    banks={}
    result=[]
    with (GAME.parent/'audio.rpf').open('rb') as f:
        for key,item in sorted(read_db('radio').items()):
            if item.get('layout')!='speech':
                continue
            bank=int(item['bank'],16)
            if bank not in banks:
                flags,words,_=directory(f,bank)
                require(flags==2,'speech directory')
                banks[bank]=words
            idx=int(item['stream_index'])
            stream=int(item['stream_id'],16)
            require(0<=idx<len(banks[bank]) and banks[bank][idx]==stream,'speech row '+key)
            label,={r['station'] for r in item['refs']}
            station=by_name[label]
            typed=[r for r in item['refs'] if 'voice' in r]
            name=item.get('resolved_wave_name')
            # A name may agree on the stored 29 bits yet disagree on the full key.
            voice=first=child=context=take=full=''
            if typed:
                r,=typed
                v=int(r['voice'],16)
                owner,a,b=owners[v]
                require(station==owner,'station conflict '+key)
                voice,first,child=map(ident,(v,a,b))
                context=r['context_hash']
                take=int(r['take'])
                native=suffix_key(int(context,16),take)
                require(native&MASK==stream,'suffix mismatch '+key)
                full=ident(native)
                check='missing' if not name else 'exact' if native==name_key(name) else 'conflict'
                basis='voice_context_take'
            else:
                r,=item['refs']
                require(r['kind'] in ('intro','outro') and
                        name=='dj_'+r['kind']+'_'+r['program']+'_%02d'%r['extra'][0] and
                        name_key(name)&MASK==stream,'unverified name '+key)
                check='name_low29_only'
                basis='catalog_station_only'
            result.append(dict(audio_id=key,station=ident(station),station_label=label,
                               basis=basis,selector=first,descriptor=child,voice=voice,
                               context_seed=context,take=take,computed_key=full,name_check=check,
                               bank=hex(bank),row=idx,stream=ident(stream),cues=item['cue_count']))
    linked=[r for r in result if r['voice']]
    counts=Counter((r['station'],r['stream']) for r in result)
    keys={(r['voice'],r['stream']) for r in linked}
    require(len(keys)==len(linked),'voice and stream collision')
    require(len({(r['bank'],r['stream']) for r in result})==len(result),'bank and stream collision')
    require(len(result)==3417,'speech coverage')
    summary=dict(initial_station_count=len(initial),total=len(result),linked=len(linked),banks=len(banks),stations=len(by_name),
                 voices=len(owners),name_checks=dict(Counter(r['name_check'] for r in result)),
                 multiple_voices=[names[s] for s,n in sorted(Counter(v[0] for v in owners.values()).items()) if n>1],
                 ambiguous_station_stream=sum(n>1 for n in counts.values()),
                 ambiguous_station_rows=sum(n for n in counts.values() if n>1),
                 conflict_ids=[r['audio_id'] for r in result if r['name_check']=='conflict'],
                 max_stream_reuse=max(Counter(r['stream'] for r in result).values()),
                 cues=sum(r['cues'] for r in result),linked_cues=sum(r['cues'] for r in linked))
    return summary,result


def write(path):
    summary,records=collect()
    path.mkdir(parents=True,exist_ok=True)
    with (path/'radio_voices.csv').open('w',encoding='utf-8-sig',newline='') as f:
        writer=csv.DictWriter(f,fieldnames=list(records[0]))
        writer.writeheader()
        writer.writerows(records)
    text=json.dumps(summary,indent=2,ensure_ascii=False)
    (path/'radio_voices.json').write_text(text+'\n',encoding='utf8')
    print(text)


if __name__=='__main__':
    ap=argparse.ArgumentParser()
    ap.add_argument('output',type=Path)
    write(ap.parse_args().output)
