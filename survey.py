"""0.7.1. Run in project root. Read-only archives and databases, local aggregate evidence."""
from collections import Counter, defaultdict
from pathlib import Path
import argparse, csv, json, sqlite3, struct, hashlib, math
from voice_map import directory, streams, m, u, banks, rows
from radio_map import records
from police_map import prefix

ROOT=Path('E:/Game/FishSub-v1.7.9.5-win64/GameSub')
APP=Path('E:/Game/vodka-win64-070-1816/app')
def ro(p):
    return sqlite3.connect(Path(p).resolve().as_uri()+'?mode=ro',uri=True)
def check(v,why):
    if not v:raise ValueError(why)
def stem(b):
    # Only the observed two-entry, single-stem ADAT v1 variant. Parent carries the chunks.
    check(0<=b<len(m)-72 and m[b:b+8]==b'ADAT\x01\x00\x25\xff' and u(m,b+8)==2,'layout')
    end=u(m,b+12)
    parent,child=u(m,b+32),u(m,b+36)
    check(parent==3<<29 and child>>29<=1 and u(m,b+16)==3<<16 and end==64+8*(child>>29),'table')
    parts={}
    for i in range((end-40)//8):
        v,=struct.unpack_from('<Q',m,b+40+i*8)
        tag=v>>56;off=v&0xfffffff;size=v>>28&0xfffffff
        check(off>=end and b+off+size<=len(m) and tag not in parts,'chunk')
        parts[tag]=(b+off,size)
    fmt,n=parts[0x48];off,z=parts[0x55]
    check(n==28 and z>0 and u(m,fmt+8)==1 and u(m,fmt+12)==child&0x1fffffff,'stem')
    rate,codec,channels=struct.unpack_from('<HBB',m,fmt+22)
    check(rate and channels in (1,2) and codec==11,'format')
    return child&0x1fffffff,u(m,fmt+16),rate,channels,off,z

def single(b):
    key=directory(b)
    for i,h,(off,size),fmt in streams(b):
        if fmt and m[fmt+28]==11:
            yield (key,i,h,u(m,fmt),struct.unpack_from('<H',m,fmt+8)[0],size),off

def index(db):
    speech=defaultdict(list); known=defaultdict(list); counts=Counter()
    tracks={t:(a,ms) for t,a,ms in db.execute('select track,id,ms from radio_track')}
    ids={a for a,_ in tracks.values()}
    native={t:(sh,ms) for t,sh,_,_,ms in records()}
    snapshots={}
    for x,raw in ro(ROOT/'radio/tracks.sqlite').execute('select id,info from tracks'):
        t=json.loads(raw);cat=t['refs'][0]['category']
        if t.get('source_category')=='video':
            check(t.get('source_archive')=='movies.rpf' and t.get('source_path') and t.get('snapmatic_id'),'video')
            counts['video_metadata']+=1;continue
        b=int(t.get('bank') or t['bank_offset'],16)
        if t['layout']=='speech':
            if b not in snapshots:snapshots[b]={k[1]:k for k,_ in single(b)}
            k=snapshots[b][int(t['stream_index'])]
            check(int(t['stream_id'],16)==k[2] and t['sample_rate']==k[4],'speech')
            speech[k].append(x);counts['radio02']+=1
        else:
            h,n,r,ch,_,_=stem(b)
            check(h==int(t.get('stem_id') or t['stream_id'],16) and
                  ch==t.get('channels',ch) and r==t.get('sample_rate',r),'stem metadata')
            known[b,h].append(x)
            counts['radio25_track' if x in ids else 'radio25_'+cat]+=1
    for x,raw in ro(ROOT/'music/tracks.sqlite').execute('select id,info from tracks'):
        t=json.loads(raw)['game_recording']
        check(native.get(x)==(t['sound_hash'],t['duration_ms']) and x not in tracks,'music')
        tracks[x]=(x,t['duration_ms']);counts['music']+=1
        for a in t['audio']:
            b=int(a['bank'],16)
            try:h,n,r,ch,_,_=stem(b)
            except (KeyError,ValueError):counts['music_other_shape']+=1;continue
            if int(a['stream'],16)==h:
                known[b,h].append(x);counts['music_stem']+=1
    print('library',counts,'collision keys (radio02/stem)',*[sum(len(set(v))>1 for v in d.values()) for d in (speech,known)])
    print('shared IDs',db.execute("select count(*) from audio a join audio b using(id) where a.kind='npc' and b.kind='police'").fetchone()[0])
    print('police aliases, canonical',db.execute('select count(*),count(distinct id) from police_asset').fetchone())
    return speech,tracks

def logrows(path):
    with path.open(encoding='utf8',errors='replace') as inp:
        for line in inp:
            if not line.startswith('{') or not line.endswith('\n'):continue
            yield json.loads(line)
def audit(app,start,dirs,out):
    db=ro('leonida.sqlite')
    speech,tracks=index(db)
    finish=start; data=defaultdict(set); dest=Counter();stats=Counter(); sessions=False
    for e in logrows(app/'leonida-voices.log'):
        if 'session' in e:sessions=e['session']==start
        if not sessions:continue
        finish=max(finish,e.get('scan',0),e.get('ms',0))
        if 'scan' in e:
            stats['snapshots']+=1
            for key in ('nodes','compressed','opus','rings','banks'):stats[key]+=int(e[key]>0)
        if 'mix' in e:dest.update(s['hash'] for s in e['sends'])
        if e.get('state')!='read':continue
        stats['read']+=1
        data[tuple(e[k] for k in ('dir','ord','stream','length','rate','size'))].add(e['voice'])
    check(data,'missing session')
    print('session',start,stats,'routes',dest)
    cat=json.loads(dirs.read_text()) if dirs else __import__('audit_session').scan_dirs()
    watched={k[0] for k in data};found=defaultdict(list)
    for d in watched:
        for b in cat.get(d,[]):
            check(directory(b)==d,'stale directory')
            for k,off in single(b):
                if k in data:found[k].append((b,off))
    print('directory conflicts resolved by full tuple',sum(len(cat.get(k[0],[]))>1 and len(v)==1 for k,v in found.items()))
    pol=ROOT/'police/2026.12.8-communications'
    rawdb=[ro(ROOT/k/'subtitles.zh-Hans.sqlite') for k in ('radio','music','npc')]+[ro(pol/'unified.subtitles.zh-Hans.sqlite')]
    aliases=ro(pol/'unified.tracks.sqlite')
    for name,table in [('npc_asset','npc'),('police_asset','police')]:
        print(table,db.execute('select count(*),count(distinct id) from '+name).fetchone())
    # Upstream track manifest only, never open or query any feature rows.
    ids={a for a, in rawdb[2].execute('select distinct audio_id from subtitle_cue')}
    missing={n for n,a in ro(ROOT/'npc/fingerprints.sqlite').execute('select n,id from tracks') if a not in ids}
    print('NPC direct cue IDs',len(ids),'no cue',len(missing),
          {k:len(missing & {n for n, in rawdb[2].execute('select distinct n from '+k)})
           for k in ('npc_group_clip','npc_group_cue','npc_cue_origin')})
    print('police multi-alias IDs',db.execute('select count(*) from (select id from police_asset group by id having count(*)>1)').fetchone()[0])
    shared=Counter()
    for x, in db.execute("select a.id from audio a join audio b using(id) where a.kind='npc' and b.kind='police'"):
        sets=[db.execute('select a,b,text from cue where kind=? and id=? order by a,b',(k,x)).fetchall() for k in ('npc','police')]
        shared['missing' if not all(sets) else 'same_timeline_text' if sets[0]==sets[1] else 'other']+=1
    print('shared cue comparison',shared)
    counts=Counter();instances=Counter();unmapped=Counter()
    out.parent.mkdir(exist_ok=True,parents=True)
    with out.open('w',encoding='utf-8-sig',newline='') as file:
        w=csv.writer(file);w.writerow('dir ord stream samples rate bytes instances asset candidates result copies'.split())
        for k,voices in data.items():
            hits=[];asset='';copies=[]
            if len(found[k])!=1:status='directory_or_shape_unknown'
            else:
                b,off=found[k][0];asset=f'audio_{b:x}_{k[2]:08x}'
                hits=[(kind,x) for kind,_,x,z in rows(db,off) if z==k[-1]]
                hits.extend(('radio',x) for x in speech.get(k,[]))
                status='ambiguous' if len(hits)>1 else hits[0][0] if hits else 'no_catalog_row'
                if not hits:
                    variants=(asset,asset+'_s'+str(k[1]))
                    if any(s.execute('select 1 from subtitle_cue where audio_id in (?,?) limit 1',variants).fetchone() for s in rawdb):status='upstream_only'
                    if aliases.execute('select 1 from source_aliases where source_asset_id in (?,?) limit 1',variants).fetchone():status='alias_only'
                    size=k[-1];buf=m[off:off+size]
                    digest=hashlib.sha256(prefix(buf[:2048])).digest()[:16]
                    for table in ('npc_asset','police_asset'):
                        for x,o in db.execute('select id,off from '+table+' where digest=? and size=?',(digest,size)):
                            if m[o:o+size]==buf:copies.append(x)
                    if copies:status='exact_copy_only'
                    unmapped[hex(b)]+=1
            counts[status]+=1;instances[status]+=len(voices)
            w.writerow([*k,len(voices),asset,hits,status,copies])
    print('resources',counts,'instances',instances,'unmapped banks',unmapped.most_common(8))
    seen=Counter();snap=defaultdict(Counter); timeline=[]
    frames=[e for e in logrows(app/'leonida-voices.log') if start<=e.get('scan',0)<=finish]
    for e in logrows(app/'leonida.log'):
        if 'posBits' not in e or e['ms']<start:continue
        if e['ms']>finish+250:break
        t=e['track']
        timeline.append((e['ms'],t))
        if t=='00000000':continue
        dur=struct.unpack('>f',bytes.fromhex(e['durBits']))[0]
        valid=t in tracks and math.isfinite(dur) and abs(dur*1000-tracks[t][1])<=2
        seen[t,valid]+=1
    print('track, duration within 2 ms',seen)
    for e in frames:
        delta,t=min(((abs(ms-e['scan']),t) for ms,t in timeline),default=(999,None))
        line=snap[t if delta<=250 else 'unknown']
        line['all']+=1;line['eligible']+=int(e['compressed']>0);line['passed']+=int(e['opus']>0)
    print('nearest track within 250 ms',dict(snap))
if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('--app',type=Path,default=APP)
    p.add_argument('--session',type=int,default=170174546)
    p.add_argument('--dirs',type=Path,help='optional cached directory listing from same game archive')
    p.add_argument('--out',type=Path,default=Path('build/survey.csv'))
    a=p.parse_args();audit(a.app,a.session,a.dirs,a.out)
