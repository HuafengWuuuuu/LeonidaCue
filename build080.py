"""Compile local translation kits into an exact resource -> ordered cue index."""
from pathlib import Path
import zipfile,sqlite3,json
D=Path('D:/Admin/Downloads/Compressed')
F=Path('E:/Game/FishSub-v1.7.9.5-win64/GameSub')
def db(p):return sqlite3.connect(p.resolve().as_uri()+'?mode=ro&immutable=1',uri=True)
import csv,io,re
from collections import Counter,defaultdict
pol=F/'police/2026.12.8-communications'
def stamp(s):
 v=[int(a) for a in re.findall(r'\d+',s)]
 return tuple(h*3600000+m*60000+ss*1000+t for h,m,ss,t in zip(*[iter(v)]*4))
def getrows(kit):
 with zipfile.ZipFile(D/f'translation-kit.{kit}.zip') as z:
  for path in z.namelist():
   if path=='INDEX.tsv' or not path.endswith('.tsv'):continue
   with io.TextIOWrapper(z.open(path),encoding="utf-8-sig",newline='') as file:
    for r in csv.DictReader(file,delimiter='\t'):
     yield r

import struct,shutil,tempfile
from survey import single,stem
from voice_map import m
from radio_labels import radio_label

def main(out=Path('build')):
 out.mkdir(exist_ok=True)
 c=db(Path('leonida.sqlite'))
 roles={k:dict(c.execute("select id,role from audio where kind=?",(k,))) for k in ('music','radio','npc','police')}
 remap=dict(db(pol/'unified.tracks.sqlite').execute("select source_asset_id,canonical_source_id from source_aliases where source_asset_id!=canonical_source_id"))
 tracks={x:int(t,16) for t,x in c.execute('select track,id from radio_track')}
 stats=Counter(); ranges={}; keys=[];total=0
 def add(key,kind,x,track=0):
  v=ranges.get((kind,x))
  if not v:return
  keys.append(key+struct.pack('<4I',*v,kind,track))
  stats[f'indexed_{kind}']+=1
 with tempfile.TemporaryFile(dir=out) as cues,tempfile.TemporaryFile(dir=out) as strings:
  for kind,k in enumerate(('police','npc','radio','music')):
   groups=defaultdict(list)
   def emit(x,rows):
    nonlocal total
    start=total
    for a,b,zh,role in sorted(rows):
     data=(x+'\0'+role+'\0'+zh).encode()
     cues.write(struct.pack('<4I',a,b,strings.tell(),len(data)))
     strings.write(data);total+=1
    assert (kind,x) not in ranges,x
    ranges[kind,x]=(start,total-start)
   for kit in (['police_unified','police_unified.mile-zero','police_unified.coverage-20261211'] if not kind else [k]):
    for r in getrows(kit):
     if r['entry_mode']!='translate':stats['context']+=1;continue
     x=r['audio_id'];a,b=stamp(r.get('timing') or r['clip_timing'])
     zh=(r['translation'].strip() or r['reference_zh_hans'].strip())
     if not zh or b<=a:stats['empty_or_invalid']+=1;continue
     if zh.startswith("'") and zh[1:2] in ('=','+','-','@'):zh=zh[1:]
     role=roles[k].get(x,'')
     if not kind:
      new=r.get('speaker') or r.get('role') or ''
      if re.search('[一-龥]',new):role=new
      role={'警务无线电':'警用无线电','air_unit':'机组警员','military':'军方'}.get(role,role) or '警务语音'
     if k=='radio':
      label=radio_label(role)
      if role and role!='电台' and label=='电台':stats['untranslated_label:'+role]+=1
      role=label
     row=(a,b,zh,role)
     if not kind:emit(x,[row])
     else:groups[x].append(row)
     stats[kit]+=1
   for x,rows in groups.items():emit(x,rows)
   print(k,total,flush=True)
  banks=set()
  for kind,x in ranges:
   if kind<=1:banks.add(int(x.split('_')[1],16))
  for x in remap:banks.add(int(x.split('_')[1],16))
  for bank in sorted(banks):
   for (d,i,h,n,r,z),_ in single(bank):
    x=f'audio_{bank:x}_{h:08x}'
    key=bytes.fromhex(d)+struct.pack('<6I',i,h,n,r,z,2)
    for kind in (0,1):
     alias=f'{x}_s{i:05d}'
     asset=alias if (kind,alias) in ranges else x
     add(key,kind,remap.get(asset,asset) if kind==0 else asset)
  for kind,k in ((2,'radio'),(3,'music')):
   for x,raw in db(F/k/'tracks.sqlite').execute('select id,info from tracks'):
    t=json.loads(raw)
    if t.get('source_category')=='video':stats['video']+=1;continue
    if kind==2 and t['layout']=='speech':
     bank=int(t.get('bank') or t['bank_offset'],16)
     for (d,i,h,n,r,z),_ in single(bank):
      if i==int(t['stream_index']) and h==int(t['stream_id'],16):
       add(bytes.fromhex(d)+struct.pack('<6I',i,h,n,r,z,2),kind,x)
     continue
    track=int(x,16) if kind==3 else tracks.get(x,0)
    if track:add(bytes(40)+struct.pack('<6I',0,track,0,0,0,255),kind,x,track)
    for a in (t['game_recording']['audio'] if kind==3 else [t]):
     try:h,n,r,ch,_,_=stem(int(a.get('bank') or a['bank_offset'],16))
     except (ValueError,KeyError):stats['other_shape']+=1;continue
     if h==int(a.get('stream') or a.get('stem_id') or a['stream_id'],16):
      add(bytes(40)+struct.pack('<6I',1,h,n,r,ch,37),kind,x,track)
  if len(keys)<1100000 or total<1200000:raise ValueError('incomplete local resources')
  keys.sort()
  tmp=out/'catalog.tmp'
  with tmp.open('wb') as f:
   f.write(struct.pack('<8sII',b'LC080v1',len(keys),total));f.writelines(keys)
   for source in (cues,strings):source.seek(0);shutil.copyfileobj(source,f)
  tmp.replace(out/'catalog.bin')
  print(stats,len(keys),total)
if __name__=='__main__':main()
