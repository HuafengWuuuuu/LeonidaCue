import lc_paths as lc
from pathlib import Path
import sqlite3,json,sys,collections
root=Path(sys.argv[1])
lc.LOCAL.mkdir(parents=True, exist_ok=True)
out=lc.DB
lc.DB.with_suffix('.tmp').unlink(missing_ok=True);db=sqlite3.connect(lc.DB.with_suffix('.tmp'))
db.executescript('''PRAGMA synchronous=OFF;
CREATE TABLE audio(kind,id,role,primary key(kind,id)) without rowid;
CREATE TABLE lookup(kind,key,id,primary key(kind,key,id)) without rowid;
CREATE TABLE cue(kind,id,a,b,text,role);
''')
def read(p):return sqlite3.connect(p.resolve().as_uri()+'?mode=ro',uri=True)
for k in ('npc','music','radio','police'):
 d=root/k
 if k=='police':d=d/'2026.12.8-communications'
 s=read(d/(('unified.' if k=='police' else '')+'subtitles.zh-Hans.sqlite'))
 if k=='police':
  t=read(d/'unified.tracks.sqlite')
  aliases=dict(t.execute('select * from source_aliases'))
  db.executemany("insert into lookup values('police',?,?)",aliases.items())
  roles={};categories={}
  for a,raw in read(d/'police-metadata.sqlite').execute('select asset_id,metadata_json from audio_metadata'):
   i=json.loads(raw);b=aliases[a]
   r={'dispatch_central':'调度中心','dispatch_heli':'空中调度','police_radio':'警员'}[i['category']] if i['metadata_status'].startswith('verified_') else ''
   if r:roles[b]=r
   if categories.setdefault(b,i['category'])!=i['category']:categories[b]='conflict'
  for b,cat in categories.items():
   if cat=='conflict':roles[b]=''
  shared=set(x for x, in db.execute("select id from audio where kind='npc'"))
  for x,a in s.execute('select canonical_source_id,source_asset_id from subtitle_sources'):
   en,zh,label=s.execute('select src,zh,speaker from subtitle_cue where audio_id=?',(a,)).fetchone()
   role={'air_unit':'机组警员','military':'军方','Central/heli dispatch':roles.get(x) or '调度','警务无线电':'警用无线电','':roles.get(x) or '警用无线电'}.get(label,label)
   db.execute('insert into audio values(?,?,?)',(k,x,'路人' if x in shared else role))
  db.executemany("insert into cue values('police',?,?,?,?,null)",s.execute("select audio_id,a,b,coalesce(nullif(zh,''),src) from subtitle_cue where audio_id in (select source_asset_id from subtitle_sources)"))
  continue
 t=read(d/('fingerprints.sqlite' if k=='npc' else 'tracks.sqlite'))
 orig={(n,j):r for n,j,r in s.execute('select n,cue_number,role from npc_cue_origin')} if k=='npc' else {}
 for n,x,raw in t.execute('select n,id,info from tracks'):
  i=json.loads(raw);keys=[x];label=''
  if k=='music':
   g=i['game_recording'];keys.extend([g['sound_hash']]+[f"audio_{z['bank']}_00000000_{z['stream']}" for z in g['audio']]);label='instrumental' if i['instrumental'] else ''
  if k=='npc':
   keys.append(i.get('context_hash'));label='电话交谈者' if i.get('context_name','').startswith('phone_') else '路人'
  if k=='radio':
   refs=i['refs'];cat=refs[0]['category'];stations={r.get('station') for r in refs}
   st=next(iter(stations)) if len(stations)==1 else None
   label={'news':'新闻','advert':'广告','snapmatic':'Snapmatic','podcast':refs[0].get('program') or '播客'}.get(cat,st or '电台')
  db.execute('insert into audio values(?,?,?)',(k,x,label))
  db.executemany('insert or ignore into lookup values(?,?,?)',[(k,key,x) for key in keys if key])
  for j,(a,b,en,zh) in enumerate(s.execute('select a,b,src,zh from subtitle_cue where audio_id=? order by a,b',(x,)),1):
   db.execute('insert into cue values(?,?,?,?,?,?)',(k,x,a,b,zh or en,orig.get((n,j))))
db.execute('create index timeline on cue(kind,id,a)')
db.commit()
print(db.execute('select kind,count(*) from cue group by kind').fetchall())
assert db.execute('pragma quick_check').fetchone()[0]=='ok'
db.close()
lc.DB.with_suffix('.tmp').replace(out)

