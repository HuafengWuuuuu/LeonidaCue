from police_map import lookup,m,prefix
from radio_map import records
import sqlite3,json,struct,collections
db=sqlite3.connect("file:leonida.sqlite?mode=ro",uri=True)
def test(off):
    buf=prefix(m[off:off+2048])
    p=0; packets=[]
    while p<len(buf):
        n=int.from_bytes(buf[p:p+2],'little')
        packets.append(buf[p+2:p+2+n])
        p+=n+2
    return packets
ids=set()
for off,x in db.execute('select off,id from police_asset where rowid%1009<2 limit 2500'):
    packets=test(off)
    assert lookup(db,packets)=={x}
    packets[0]=bytes([packets[0][0]^1])+packets[0][1:]
    assert not lookup(db,packets)
    ids.add(x)
print('packet samples',len(ids))
print('music or radio streams in police banks',db.execute("select count(*) from police_asset where substr(asset,1,instr(substr(asset,7),'_')+5) in (select substr(id,1,instr(substr(id,7),'_')+5) from audio where kind='radio')").fetchone())
tracks={a:ms for a,s,b,h,ms in records()}
hits=collections.Counter()
for line in open(r'E:\Game\vodka-win64-070-1816\app\leonida.log'):
    if not line.startswith('{'):continue
    v=json.loads(line);a=v['track']
    if a=='00000000':continue
    rows=list(db.execute("select kind,id from lookup where key=? and kind in ('radio','music')",(a,)))
    assert len(rows)==1 and abs(tracks[a]-1000*struct.unpack('>f',bytes.fromhex(v['durBits']))[0])<1
    hits[rows[0]]+=1
print('distinct matches',collections.Counter(k for k,a in hits),sum(hits.values()))
from police_map import at_position
assert at_position(db,0) is None
assert not db.execute("select 1 from (select off+size e,lead(off) over(order by off) n from police_asset) where e>n limit 1").fetchone()
for off,size,asset,x in db.execute('select off,size,asset,id from police_asset where rowid%1009<2 limit 2500'):
    assert at_position(db,off+size-1)==(asset,x,size-1)
print('Position checks passed')
