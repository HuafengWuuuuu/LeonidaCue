"""Offline join from ADAT byte positions or exact Opus prefixes to canonical cues."""
import lc_paths as lc
from pathlib import Path
import sqlite3,re,struct,mmap,hashlib,collections
from radio_map import m,u

def prefix(raw):
    p=0
    for _ in range(16):
        n=int.from_bytes(raw[p:p+2],'little')
        if not 0<n<=1275 or p+2+n>len(raw):break
        p+=2+n
    return bytes(raw[:p])

def entries(db):
    groups=collections.defaultdict(dict)
    for a,x in db.execute("select key,id from lookup where kind='police'"):
        b,h,i=re.fullmatch(r'audio_([0-9a-f]+)_([0-9a-f]+)(?:_s(\d+))?',a).groups()
        groups[int(b,16)][int(h,16),int(i) if i else None]=(a,x)
    for b,g in sorted(groups.items()):
        assert m[b:b+4]==b'ADAT'
        count=u(m,b+8)
        start=b+16+(2*count if m[b+6]&1 else 0)
        pos=start+count*4
        for i in range(count):
            code=u(m,start+i*4)
            h=code&0x1fffffff
            pair=g.get((h,i),g.get((h,None)))
            end=pos+8*(code>>29)
            if pair:
                v,= [v for v, in struct.iter_unpack('<Q',m[pos:end]) if v>>56==0x55]
                offset=b+(v&0xfffffff)
                size=v>>28&0xfffffff
                assert size>=2048 and offset+size<=len(m)
                data=prefix(m[offset:offset+2048])
                assert len(data)>6
                yield offset,size,*pair,hashlib.sha256(data).digest()[:16]
            pos=end

def lookup(db,packets):
    # Only start-of-stream packets, in order. Caller must independently verify playback.
    data=b''.join(struct.pack('<H',len(x))+x for x in packets[:16])
    data=prefix(data[:2048])
    digest=hashlib.sha256(data).digest()[:16]
    return {x for off,x in db.execute('select off,id from police_asset where digest=?',(digest,)) if prefix(m[off:off+2048])==data}

def build(db):

    with db:
        db.execute("drop table if exists police_asset")
        db.execute("create table police_asset(off integer primary key,size,asset,id,digest)")
        db.executemany('insert into police_asset values(?,?,?,?,?)',entries(db))
        db.execute('create index by_packet on police_asset(digest)')
        print(db.execute('select count(*),count(distinct id),count(distinct digest) from police_asset').fetchone())
        print('ambiguous prefixes',db.execute('select count(*) from (select digest from police_asset group by digest having min(id)!=max(id))').fetchone())
        assert db.execute("select count(*) from police_asset").fetchone()[0]==1114087
        assert not db.execute('select 1 from police_asset a left join cue c on c.kind="police" and c.id=a.id where c.id is null limit 1').fetchone()
if __name__=='__main__':
    build(sqlite3.connect(lc.DB.as_uri() + '?mode=rw',uri=True))


def at_position(db,absolute):
    """Only for known audio.rpf byte positions. A file read alone is not playback."""
    row=db.execute("select off,size,asset,id from police_asset where off<=? order by off desc limit 1",(absolute,)).fetchone()
    if row and absolute<row[0]+row[1]:
        return row[2],row[3],absolute-row[0]
    return None
