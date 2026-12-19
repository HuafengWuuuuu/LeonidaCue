"""Offline binding of observed native ADAT keys to exact subtitle rows. No audio analysis."""
import lc_paths as lc
import collections
import re
import sqlite3
import struct
import sys
from police_map import m, u

def banks(db):
    offsets = set()
    for (asset,) in db.execute("select asset from police_asset union all select id from npc_asset"):
        offsets.add(int(asset.split('_')[1], 16))
    return sorted(offsets)

def directory(b):
    n = u(m,b+8)
    assert m[b:b+4] == b'ADAT' and m[b+6] == 2 and 0 < n <= 32768
    table = b+16
    chunks = table+4*n
    assert chunks+16 <= b+u(m,b+12) <= len(m)
    # Exact directory fields. Stream names alone can repeat across different banks.
    return (m[b:b+20]+m[chunks-4:chunks+16]).hex()

def streams(b):
    n = u(m,b+8)
    p = b+16+4*n
    for i in range(n):
        code = u(m,b+16+i*4)
        end = p+8*(code>>29)
        data = fmt = None
        for (v,) in struct.iter_unpack('<Q',m[p:end]):
            tag = v>>56
            loc = b+(v & 0xfffffff)
            size = (v>>28)&0xfffffff
            if tag == 0x55:
                assert data is None
                data = loc,size
            if tag == 0x76 and size == 32:
                fmt = loc
        if data:
            yield i,code&0x1fffffff,data,fmt
        p = end
    assert p == b+u(m,b+12)

def catalog(db):
    result = collections.defaultdict(list)
    for b in banks(db):
        result[directory(b)].append(b)
    return result

def rows(db,off):
    return db.execute("""select 'police',asset,id,size from police_asset where off=?
        union all select 'npc',id,id,size from npc_asset where off=?""",(off,off)).fetchall()

def verify(db):
    cat = catalog(db)
    print('directory keys',len(cat),'banks',sum(map(len,cat.values())),flush=True)
    counts = collections.Counter()
    overlap = collections.Counter()
    for group in cat.values():
        assert len(group)==1
        b, = group
        for i,stream,(off,size),fmt in streams(b):
            options = rows(db,off)
            if not options:
                continue
            assert fmt and m[fmt+28]==11 and u(m,fmt)>0, (hex(b),i,fmt)
            rate = struct.unpack_from('<H',m,fmt+8)[0]
            for kind,asset,cue,stored in options:
                a,h,j = re.fullmatch(r'audio_([0-9a-f]+)_([0-9a-f]+)(?:_s(\d+))?',asset).groups()
                assert int(a,16)==b and int(h,16)==stream and (j is None or int(j)==i)
                assert size==stored and rate>0
                counts[kind,rate]+=1
            if len(options)>1:
                overlap['same cue' if len({o[2] for o in options})==1 else 'ambiguous']+=1
    print('kind/rate',counts,'shared',overlap)
    for kind in ('police','npc'):
        assert sum(v for (k,r),v in counts.items() if k==kind)==db.execute('select count(*) from '+kind+'_asset').fetchone()[0]

def resolve(db,cat,obs):
    group = cat.get(obs['dir'],[])
    if len(group)!=1:
        return []
    for i,h,(off,size),fmt in streams(group[0]):
        if i!=obs['ord']:
            continue
        if (not fmt or m[fmt+28]!=11 or h!=obs['stream'] or size!=obs['size']
            or u(m,fmt)!=obs['length'] or struct.unpack_from('<H',m,fmt+8)[0]!=obs['rate']):
            return []
        return [(kind,cue) for kind,_,cue,s in rows(db,off) if s==size]
    return []

def report(db,path):
    import json
    cat = catalog(db)
    cache = {}
    counts = collections.Counter()
    seen = set()
    ids = collections.defaultdict(set)
    unmatched = collections.Counter()
    candidates = set()
    no_decoder = {}
    virtual = set()
    session = 0
    maxima = collections.Counter()
    with open(path,encoding='utf8') as log:
        for line in log:
            if not line.endswith('\n'):
                continue  # game may still be appending
            if line.startswith('{"session":'):
                session+=1
                continue
            if line.startswith('{"scan":'):
                maxima |= collections.Counter(json.loads(line))
                continue
            if not line.startswith('{"voice":'):
                continue
            e = json.loads(line)
            key = tuple(e[k] for k in ('dir','ord','stream','size','length','rate'))
            if key not in cache:
                cache[key]=resolve(db,cat,e)
            opts=cache[key]
            counts[e['state'], '/'.join(k for k,c in opts) or 'unmapped']+=1
            candidates.update(opts)
            if e['state']=='no_decoder':
                instance=(session,e['voice'])
                if e['sample']>no_decoder.get(instance,e['sample']):
                    virtual.add(instance)
                no_decoder[instance]=e['sample']
            if e['state'] in ('consume','read') and key not in seen:
                seen.add(key)
                if not opts:
                    unmatched['missing cue or mismatched fields' if key[0] in cat else 'unknown directory']+=1
                    continue
                if len(opts)!=1:
                    unmatched['ambiguous']+=1
                    continue
                kind,cue=opts[0]
                ids[kind].add(cue)
                print(e['ms'],opts,'source_ms',round(1000*e['sample']/e['rate'],2))
    print(maxima,counts)
    print('unique IDs with read evidence',{k:len(v) for k,v in ids.items()})
    print('unresolved assets with read evidence',unmatched)
    print('candidate IDs without confirmed mapping and read',len(candidates)-sum(map(len,ids.values())))
    print('no-decoder instances with advancing position',len(virtual),'of',len(no_decoder))

if __name__=='__main__':
    db=sqlite3.connect(lc.DB.as_uri() + '?mode=ro',uri=True)
    if len(sys.argv)>1:
        report(db,sys.argv[1])
    else:
        verify(db)
