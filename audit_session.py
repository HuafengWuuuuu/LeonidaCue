"""Compare native source reads with original ADAT, upstream and derived catalogs."""
from voice_map import *
from police_map import prefix
from pathlib import Path
import json,hashlib,csv

def scan_dirs():
    groups=collections.defaultdict(list)
    for b in range(0,len(m)-16,4096):
        if m[b:b+4]==b'ADAT' and m[b+6]==2 and 0<u(m,b+8)<=32768 and u(m,b+12)>=32+4*u(m,b+8):
            groups[directory(b)].append(b)
    return groups

def source_label(hits,info):
    if not hits:return '未收录'
    if len(hits)!=1:return '共用片段'
    if hits[0][0]=='npc':return '路人'
    if (info.get('event_system')=='DispatchEvent' and
        info.get('metadata_status')=='verified_event' and
        info.get('confirmed',{}).get('events')):
        return {'dispatch_central':'调度中心','dispatch_heli':'空中调度'}.get(info.get('category'),'调度')
    return '警务语音（通道未确认）'

def audit(log,root,db,dirs):
    def connect(rel):
        return sqlite3.connect((root/rel).as_uri()+'?mode=ro',uri=True)
    pol='police/2026.12.8-communications/'
    meta=connect(pol+'police-metadata.sqlite')
    tracks=connect(pol+'unified.tracks.sqlite')
    sub=[connect(k+'subtitles.zh-Hans.sqlite') for k in ['npc/','radio/','music/',pol+'unified.']]
    cat=catalog(db)
    keys={}
    for line in log.read_text().splitlines():
        e=json.loads(line)
        if e.get('state')=='read' and e.get('source')==1:
            keys.setdefault((e['dir'],e['ord'],e['stream'],e['length'],e['rate'],e['size']),e)
    results=[]
    for (key,i,h,length,rate,size),e in keys.items():
        if len(dirs.get(key,[]))!=1:
            print('Skipped non-unique or missing bank',i,hex(h))
            continue
        b,=dirs[key]
        _,stream,(off,z),fmt=next(v for v in streams(b) if v[0]==i)
        assert (h,length,rate,size)==(stream,u(m,fmt),struct.unpack_from('<H',m,fmt+8)[0],z)
        asset=f'audio_{b:x}_{h:08x}'
        variants=[asset,asset+'_s'+str(i)]
        hits=resolve(db,cat,e)
        upstream=[s.execute('select count(*) from subtitle_cue where audio_id in (?,?)',variants).fetchone()[0] for s in sub]
        aliases=tracks.execute('select count(*) from source_aliases where source_asset_id in (?,?)',variants).fetchone()[0]
        duplicates=[]
        if not hits:
            digest=hashlib.sha256(prefix(m[off:off+2048])).digest()[:16]
            for table in ('npc_asset','police_asset'):
                for x,o in db.execute('select id,off from '+table+' where digest=? and size=?',(digest,size)):
                    if m[o:o+size]==m[off:off+size]:duplicates.append(x)
        info=meta.execute('select metadata_json from audio_metadata where asset_id in (?,?)',variants).fetchone()
        info=json.loads(info[0]) if info else {}
        results.append([asset,i,rate,length,size,int(key in cat),str(hits),*upstream,aliases,str(duplicates),info.get('metadata_status',''),info.get('event_system',''),info.get('category',''),source_label(hits,info)])
    with open('session-audit.csv','w',newline='',encoding='utf-8-sig') as out:
        w=csv.writer(out)
        w.writerow('asset ordinal rate samples bytes known_bank mapped npc radio music police aliases exact_duplicates metadata system category classification'.split())
        w.writerows(results)
    print(collections.Counter(tuple(x[5:6]+x[7:]) for x in results if x[6]=='[]'))
    print(collections.Counter(x[-1] for x in results if x[6]!='[]'))

if __name__=='__main__':
    root=Path(r'E:\Game\FishSub-v1.7.9.5-win64\GameSub')
    db=sqlite3.connect('file:leonida.sqlite?mode=ro',uri=True)
    audit(Path('build/leonida-voices.log'),root,db,scan_dirs())
