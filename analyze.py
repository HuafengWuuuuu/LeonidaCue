import json,sqlite3,struct,sys,collections
from pathlib import Path
db=sqlite3.connect(Path(__file__).with_name('leonida.sqlite').as_uri()+'?mode=ro',uri=True)
counts=dict(db.execute('select kind,count(*) from cue group by kind'))
print(counts)
assert counts==dict(npc=82134,police=1114071,music=32172,radio=33728)
assert db.execute("select count(*) from audio where role='机组警员'").fetchone()[0]==1904
assert db.execute("select count(*) from audio where role='军方'").fetchone()[0]==238
assert db.execute("select count(*) from audio where role='警用无线电'").fetchone()[0]==35903
assert db.execute("select id from lookup where kind='music' and key='4ecc4f4e'").fetchone()[0]=='019de834'
assert db.execute("select count(*) from audio a join audio b using(id) where a.kind='npc' and b.kind='police'").fetchone()[0]==517
if len(sys.argv)<2:sys.exit()
seen=collections.defaultdict(list)
events=collections.Counter()
for line in Path(sys.argv[1]).open(encoding='utf8',errors='replace'):
 start=line.find('{"ms":')
 if start<0:continue
 try:r=json.JSONDecoder().raw_decode(line[start:])[0]
 except ValueError:continue
 if 'posBits' not in r:continue
 events['samples']+=1
 events['wanted']+=r['wanted']>0
 events['unknown']+=r['wanted']<0
 for k in ('errors','visible','playerContext'):
  events[k]+=r[k] not in (0,'00000000')
 seen[r['station'],r['track']].append(struct.unpack('>f',bytes.fromhex(r['posBits']))[0])
print(events)
for (station,track),v in seen.items():
 hits=db.execute("select kind,id from lookup where kind in ('music','radio') and key=?",(track,)).fetchall()
 print(station,track,len(v),v[0],v[-1],hits[:3])

