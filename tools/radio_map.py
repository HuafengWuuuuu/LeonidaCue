import lc_paths as lc
import sqlite3,json,struct,sys
from pathlib import Path
import mmap
with (lc.GAME_DIR / 'audio.rpf').open('rb') as file:
 m=mmap.mmap(file.fileno(),0,access=mmap.ACCESS_READ)
import zlib,re,collections
def rel(off):
 b=b''
 while True:
  z=zlib.decompressobj();raw=z.decompress(m[off:off+66000]);b+=raw
  off=(off+66000-len(z.unused_data)+15)&~15
  if len(raw)<65536 or m[off:off+2]!=b'x\xda':return b
b=rel(0x74e000);w=rel(0xb02000)
def u(b,p):return struct.unpack_from('<I',b,p)[0]
def find(b,h):return b.find(bytes.fromhex(h)[::-1])
w+=m[0xcf68e0:0xd268e0]+rel(0xd268e0)
def records():
 assert len(w)==0xeda5bf and len(b)==0xa850fb
 sounds=dict(struct.iter_unpack('<II',w[0x96205b:0x96205b+8*u(w,0x962057)]))
 for match in re.finditer(bytes.fromhex('0faaaaaaaa000000'),b):
  j=match.start()+8
  k=u(b,j+4)
  if k>=u(b,0x77c437):continue
  sh=u(b,0x77c43b+k*8)
  if sh not in sounds:continue
  o=sounds[sh]+8
  if w[o:o+5]!=bytes.fromhex('080b000102'):continue
  yield '%08x'%u(b,j),'%08x'%sh,'%08x'%u(w,o+27),'%08x'%u(w,o+31),u(w,o+15)
def links(radio):
 wave=collections.defaultdict(set)
 for x,d,i in radio:
  for ref in i.get('wave_references',[]):wave[ref['bank_hash'],ref['wave_hash']].add(x)
  if i.get('bank_container_hashes'):wave[i['bank_container_hashes'],i.get('stem_id')].add(x)
 for a,s,bk,h,ms in records():
  hits=wave[bk,h]|wave[bk,'%08x'%(int(h,16)&0x1fffffff)]
  if len(hits)==1:yield a,next(iter(hits)),ms,s,bk,h

def update(target,root):
 def source(k):return sqlite3.connect((root/k/'tracks.sqlite').resolve().as_uri()+'?mode=ro',uri=True)
 songs={a:json.loads(i)['game_recording'] for a,i in source('music').execute('select id,info from tracks')}
 valid={a for a,s,bk,h,ms in records() if a in songs and songs[a]['sound_hash']==s and songs[a]['duration_ms']==ms}
 if len(valid)!=798:raise ValueError(('unsupported audio.rpf',len(valid)))
 rows=list(links((a,d,json.loads(i)) for a,d,i in source('radio').execute('select id,duration,info from tracks')))
 if len(rows)!=len(set(r[0] for r in rows)) or len(rows)!=1101:raise ValueError('unknown radio layout')
 with target:
  target.execute('create table if not exists radio_track(track primary key,id unique,ms,sound,bank,wave)')
  target.execute('delete from radio_track')
  target.executemany('insert into radio_track values(?,?,?,?,?,?)',rows)
  target.executemany("insert or ignore into lookup values('radio',?,?)",[(a,x) for a,x,*_ in rows])
  if target.execute("select count(*) from radio_track r where not exists(select 1 from cue c where c.kind='radio' and c.id=r.id)").fetchone()[0]:raise ValueError('missing cues')
 print('validated',len(valid),'songs and',len(rows),'radio tracks')
if __name__=='__main__':
 update(sqlite3.connect(lc.DB.as_uri() + '?mode=rw',uri=True),Path(sys.argv[1]))

