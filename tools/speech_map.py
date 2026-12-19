import lc_paths as lc
from police_map import prefix,m,u,lookup
import hashlib,json,sqlite3,sys,struct,collections
from pathlib import Path
def finish(x):
    x=x*9&0xffffffff
    return '%08x'%(((x^(x>>11))*32769)&0xffffffff)
def jo(name):
    x=0
    for c in name.lower().encode():
        x=((x+c)*1025)&0xffffffff
        x^=x>>6
    return finish(x)
def build(target,root):
    src=sqlite3.connect((root/'npc/fingerprints.sqlite').resolve().as_uri()+'?mode=ro',uri=True)
    checked=0
    rows=[]
    for a,raw in src.execute('select id,info from tracks'):
        i=json.loads(raw);ctx=jo(i['context_name'])
        if i.get('context_hash'):
            assert finish(int(i['context_hash'],16))==ctx
            checked+=1
        stream=int(jo(i['original_name']),16)&0x1fffffff
        assert stream==int(i['stream_id'],16)
        b=int(i['bank'],16);idx=i['stream_index']
        assert m[b:b+4]==b'ADAT'
        start=b+16+(2*u(m,b+8) if m[b+6]&1 else 0)
        assert u(m,start+4*idx)&0x1fffffff==stream
        off=b+i['data_offset'];size=i['data_size']
        data=prefix(m[off:off+2048])
        assert len(data)>6
        rows.append((a,ctx,i['voice_hashes'][0],i['take'],i['container_hash'],i['stream_id'],off,size,hashlib.sha256(data).digest()[:16]))
    assert checked==33409 and len(rows)==35485
    with target:
        target.execute('drop table if exists npc_asset')
        target.execute('create table npc_asset(id primary key,context,voice,take,container,stream,off unique,size,digest,unique(context,voice,take),unique(container,stream))')
        target.executemany('insert into npc_asset values(?,?,?,?,?,?,?,?,?)',rows)
        target.execute('create index npc_packet on npc_asset(digest)')
        target.execute("delete from lookup where kind='npc' and key!=id")
        target.execute("insert into lookup select 'npc',context,id from npc_asset")
        print('shared exact ranges',target.execute('select count(*) from npc_asset n join police_asset p using(off,size,id,digest)').fetchone())
        print('conflicts',target.execute('select count(*) from (select digest from (select digest,id from npc_asset union all select digest,id from police_asset) group by digest having min(id)!=max(id))').fetchone())
        print('context,voice groups/unique',target.execute('select count(*),sum(c=1) from (select count(*) c from npc_asset group by context,voice)').fetchone())
if __name__=='__main__':
    build(sqlite3.connect(lc.DB.as_uri() + '?mode=rw',uri=True),Path(sys.argv[1]))


def packets(offset):
    pos=0
    while pos<2046:
        n=int.from_bytes(m[offset+pos:offset+pos+2],'little')
        if not 0<n<=1275 or pos+2+n>2048:return
        yield m[offset+pos+2:offset+pos+2+n]
        pos+=n+2

def identify(db,seq):
    # Stream start only, in original order. No vote or approximate match.
    seq=tuple(seq)
    if not seq:return None
    raw=b''.join(struct.pack('<H',len(x))+x for x in seq[:16])
    key=hashlib.sha256(prefix(raw[:2048])).digest()[:16]
    options=set()
    for table in ('npc_asset','police_asset'):
        for off,x in db.execute('select off,id from '+table+' where digest=?',(key,)):
            recorded=tuple(packets(off))
            n=min(len(seq),len(recorded))
            if n>=min(16,len(recorded)) and seq[:n]==recorded[:n]:options.add(x)
    return next(iter(options)) if len(options)==1 else None
