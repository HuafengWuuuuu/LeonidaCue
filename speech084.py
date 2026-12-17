"""0.8.4 offline side index. Never feeds the live UI or infers audibility."""
import argparse
from collections import Counter, defaultdict
import csv
import hashlib
import json
import mmap
from pathlib import Path
import sqlite3
import struct
import tempfile
from audit_speech_bindings import rows
from audio_index import GAME, SHA

def index_catalog(data, metadata, db):
    magic, n, m = struct.unpack_from('<8sII', data)
    records = 16 + n*80
    strings = records + m*16
    if magic != b'LC080v1\0' or not n or not m or strings >= len(data):
        raise ValueError('catalog header')
    stats = defaultdict(Counter)
    db.executescript("""
    CREATE TABLE binding(voice INTEGER, context INTEGER, take INTEGER,
        kind INTEGER, asset TEXT, first_cue INTEGER, count INTEGER, unique_resource INTEGER,
        PRIMARY KEY(voice,context,take), UNIQUE(kind,asset)) WITHOUT ROWID;
    CREATE TABLE line(cue INTEGER PRIMARY KEY, start_ms INTEGER, end_ms INTEGER);
    CREATE TABLE info(name TEXT PRIMARY KEY, value TEXT);
    """)
    db.execute("INSERT INTO info VALUES ('catalog_sha256',?)",(hashlib.sha256(data).hexdigest(),))
    db.execute("INSERT INTO info VALUES ('version','084-1')")
    previous = b""
    for off in range(16, records, 80):
        key = data[off:off+64]
        if key < previous:
            raise ValueError("unsorted catalog")
        previous = key
        layout, first, count, kind = struct.unpack_from('<4I', data, off+60)
        if layout != 2 or kind not in (1,2):
            continue
        if count == 0 or first + count > m:
            raise ValueError('catalog range')
        asset = None
        times = []
        for j in range(first, first+count):
            a,b,p,size = struct.unpack_from('<4I', data, records+16*j)
            if strings+p+size>len(data) or not size or b<=a or (times and a<times[-1][1]):
                raise ValueError('invalid timeline')
            name,role,text = data[strings+p:strings+p+size].split(b'\0',2)
            if not name or not text or asset is not None and name.decode()!=asset:
                raise ValueError('cue ownership')
            asset = name.decode()
            times.append((j,a,b))
        st = stats['npc' if kind==1 else 'radio_short']
        st['resources']+=1
        triple = metadata.get((kind,asset))
        if triple is None:
            st['missing']+=1
            continue
        # cue080.hpp rejects ambiguous exact resource keys, including shared police aliases.
        unique = all(data[x+64:x+76]==data[off+64:off+76] for x in (off-80,off+80)
                     if 16<=x<records and data[x:x+64]==key)
        # Index entries are sorted by key; do not promote ambiguous keys to UI matches.
        db.execute('INSERT INTO binding VALUES(?,?,?,?,?,?,?,?)', (*triple,kind,asset,first,count,int(unique)))
        db.executemany('INSERT INTO line VALUES(?,?,?)',times)
        st.update(mapped=1, ambiguous_resource=int(not unique), multiline=int(count>1),
                  single_zero_start=int(count==1 and times[0][1]==0),
                  delayed_first=int(times[0][1]>0), lines=count,
                  overlap=int(any(t[2]>u[1] for t,u in zip(times,times[1:]))),
                  short_lines=sum(b-a<500 for j,a,b in times))
    if not db.execute('SELECT count(*) FROM binding').fetchone()[0]:
        raise ValueError('no bindings')
    return stats

def assess(db, triple, kind, asset, position, *, consumed=False, native=None, ordinary=False):
    """Shadow only. Require independently verified instance, ordinary request and native status."""
    if not ordinary or not consumed or position<0:
        return 'unverified',None
    hit = db.execute('SELECT kind,asset,first_cue,count,unique_resource FROM binding '
                     'WHERE voice=? AND context=? AND take=?',triple).fetchone()
    if not hit:
        return 'unmapped',None
    if hit[:2] != (kind,asset):
        return 'conflict',None
    if not hit[4]:
        return 'shared',None
    if native is not False:
        return 'native' if native else 'unknown',None
    lines = db.execute('SELECT cue FROM line WHERE cue>=? AND cue<? AND start_ms<=? AND end_ms>?',
                       (hit[2],hit[2]+hit[3],position,position)).fetchall()
    if len(lines)!=1:
        return 'overlap' if lines else 'gap',None
    return 'candidate',lines[0][0]

class NativeSelection:
    """Call only the 1.0.2.1 position selector in synthetic memory, with no live handle."""
    def __init__(self):
        from test_control_logic import AudioMachine,Game
        self.machine=AudioMachine(Game(),(0x1fbf794,))

    def at(self, db, first, n, pos):
        m=self.machine
        ctrl,base=0x20000,0x30000
        if not 0<n<=8192 or not 0<=pos<2**31-500:
            raise ValueError('selector input')
        timeline=db.execute('SELECT start_ms,end_ms FROM line WHERE cue>=? AND cue<? ORDER BY cue',
                            (first,first+n)).fetchall()
        if len(timeline)!=n:
            raise ValueError('timeline length')
        m.put(ctrl,'QH',base,n)
        for i,(a,b) in enumerate(timeline):
            m.put(base+32*i+16,'III',0,a,b)
        m.call(0x1fbf794,end=0x1fbf7f0,RSI=ctrl,RAX=pos,RBX=0,limit=50+25*n)
        ptr=m.reg('RCX')
        if not ptr:
            return None
        if not base<=ptr<base+32*n or (ptr-base)%32:
            raise ValueError('invalid selection')
        return first+(ptr-base)//32

def history(db, path, selector):
    # Older traces contain the result of a catalog lookup, not native request fields.
    counts = defaultdict(Counter)
    with path.open(encoding='utf-8-sig',newline='') as f:
        visible={r['token'] for r in csv.DictReader(f,delimiter='\t') if r['event']=='visible'}
        f.seek(0)
        for r in csv.DictReader(f,delimiter='\t'):
            if r['event']!='candidate' or r['kind'] not in ('1','2'):
                continue
            kind=int(r['kind'])
            st=counts['npc' if kind==1 else 'radio_all']
            st['candidates']+=1
            item=db.execute('SELECT first_cue,count FROM binding WHERE kind=? AND asset=?',
                            (kind,r['asset'])).fetchone()
            if not item:
                st['outside_index']+=1
                continue
            st['indexed']+=1
            first,n=item
            cue,pos=int(r['cue']),int(r['pos'])
            timeline=db.execute('SELECT start_ms,end_ms FROM line WHERE cue=?',(cue,)).fetchone()
            if not first<=cue<first+n or timeline!=(int(r['start']),int(r['end'])):
                st['catalog_mismatch']+=1
                continue
            st['in_range']+=int(timeline[0]<=pos<timeline[1])
            st['later_line']+=int(cue>first)
            st['remaining_lt_500']+=int(timeline[1]-pos<500)
            selected=selector.at(db,first,n,pos)
            st['native_selection_matches']+=int(selected==cue)
            if selected is None:
                st['no_native_selection']+=1
                st['no_selection_but_visible_in_log']+=int(r['token'] in visible)
            elif selected!=cue:
                st['different_native_selection']+=1
    return counts

def build(catalog, out, logs):
    with GAME.open('rb') as game:
        digest = hashlib.file_digest(game,'sha256').hexdigest()
    if digest!=SHA:
        raise ValueError('different game build')
    meta = {}
    for name,asset,v,c,n,_,_ in rows(Counter()):
        k = (1 if name=='npc' else 2,asset)
        if k in meta or not v or not c or n<=0:
            raise ValueError(k)
        meta[k]=(v,c,n)
    out.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        dest=Path(tmp)/'speech084.sqlite'
        db=sqlite3.connect(dest)
        try:
            with catalog.open('rb') as f, mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as data:
                stats=index_catalog(data,meta,db)
            db.commit()
            if db.execute('PRAGMA integrity_check').fetchone()!=('ok',):
                raise ValueError('bad index')
            selector=NativeSelection()
            result={'index':dict(db.execute('SELECT * FROM info')),'static':stats,
                    'history':{p.name:history(db,p,selector) for p in sorted(logs.glob('LC08*.tsv'))}}
        finally:
            db.close()
        dest.replace(out/dest.name)
    report=json.dumps(result,indent=2,sort_keys=True)
    (out/'report.json').write_text(report+'\n',encoding='utf8')
    print(report)

if __name__=='__main__':
    arg=argparse.ArgumentParser()
    arg.add_argument('--catalog',type=Path,default=Path('build/catalog.bin'))
    arg.add_argument('--out',type=Path,default=Path('build/084'))
    arg.add_argument('--logs',type=Path,default=Path('E:/Game/vodka-win64-070-1816/app/leonida-diagnostics'))
    build(**vars(arg.parse_args()))
