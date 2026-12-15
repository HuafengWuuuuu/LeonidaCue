"""Static catalog only. Never opens Mod captures, encoded audio packets or sample data."""
import argparse
import collections
import hashlib
import json
from pathlib import Path
import re
import sqlite3
import struct

from audio_index import Game, GAME, SHA

ROOT=Path('E:/Game/FishSub-v1.7.9.5-win64/GameSub')
POLICE='police/2026.12.8-communications/'
MASK=0x1fffffff


def suffix_key(seed,variant):
    # 43d2b80 ordinary suffix, AFTER any variant rewrite. Does not include optional final override.
    for b in ('_%02d'%variant).encode('ascii'):
        seed=((seed+b)*1025)&0xffffffff
        seed^=seed>>6
    value=seed*9&0xffffffff
    return ((value^(value>>11))*32769)&0xffffffff


def directory(f,bank):
    """Disk equivalent of 1107c0 for ADAT v1. Return stream words and chunk lists."""
    f.seek(bank)
    magic,version,flags,count,limit=struct.unpack('<4sHHII',f.read(16))
    if magic!=b'ADAT' or version!=1 or count>0xffff:
        raise ValueError(f'invalid ADAT {bank:x}')
    flags&=255
    if flags&64:
        f.seek(4,1)
    index=None
    if flags&1:
        index=struct.unpack(f'<{count}H',f.read(count*2))
    if flags&32:
        f.seek(4+4*count,1)
    words=struct.unpack(f'<{count}I',f.read(count*4))
    n=sum(w>>29 for w in words)
    if f.tell()+n*8>bank+limit:
        raise ValueError(f'chunk table size {bank:x}')
    fields=struct.unpack(f'<{n}Q',f.read(n*8))
    chunks=[]
    j=0
    for i,w in enumerate(words):
        start=index[i] if index else j
        end=start+(w>>29)
        if end>n:
            raise ValueError(f'chunk index {bank:x}')
        chunks.append([(z>>56,z&0xfffffff,(z>>28)&0xfffffff) for z in fields[start:end]])
        j=end
    return flags,[w&MASK for w in words],chunks


def video_matches(f,info):
    # Exact whole-video digest, streamed in memory. Never write media to disk.
    if info['source_archive']!='movies.rpf':
        return False
    f.seek(int(info['source_offset_hex'],16))
    header=f.read(8)
    if header[:3]!=b'KB2':
        return False
    left=int.from_bytes(header[4:],'little')
    digest=hashlib.sha256(header)
    while left:
        data=f.read(min(1<<20,left))
        if not data:
            return False
        digest.update(data)
        left-=len(data)
    return digest.hexdigest()==info['source_video_sha256']


def run(root,game):
    def db(rel):
        return sqlite3.connect((root/rel).resolve().as_uri()+'?mode=ro&immutable=1',uri=True)
    stats=collections.Counter()
    errors=[]
    banks=collections.defaultdict(list)
    npc=set()
    radio=set()
    def register(kind,bank,stream,idx,parent=None):
        b=int(bank,16)
        s=int(stream,16)
        banks[b].append((kind,s,int(idx) if idx is not None else None,
                         int(parent,16) if parent is not None else None))
        if kind=='npc':npc.add((b,s))
        if kind.startswith('radio'):radio.add((b,s))
        stats[kind+'.rows']+=1
    video=[]
    shared_cues=[]
    short_names=collections.Counter()
    tracks_by_key=collections.Counter()
    for source in ['npc/fingerprints.sqlite','music/tracks.sqlite','radio/tracks.sqlite']:
        # Only read the upstream resource metadata table. No fingerprints.
        for identifier,info in db(source).execute('select id,info from tracks'):
            d=json.loads(info)
            if source.startswith('npc') or d.get('layout')=='speech':
                category='npc' if source.startswith('npc') else 'radio_short'
                refs=[d] if category=='npc' else d.get('refs',[])
                variants={suffix_key(int(i['context_hash'],16),int(i['take'])) for i in refs
                          if i.get('context_hash') and i.get('take')}
                if variants:
                    stats[category+'.has_context_take']+=1
                    if any(v&MASK==int(d['stream_id'],16) for v in variants):
                        stats[category+'.suffix_matches']+=1
            if d.get('layout') in ('speech','stem') and source.startswith('radio'):
                names={i['station'] for i in d.get('refs',[]) if i.get('station')}
                label='none' if not names else ('one' if len(names)==1 else 'many')
                stats['radio_'+d['layout']+'.station_'+label]+=1
                if d['layout']=='speech' and len(names)==1:
                    short_names.update(names)
            if source.startswith('npc'):
                register('npc',d['bank'],d['stream_id'],d['stream_index'])
            elif source.startswith('music'):
                refs=d['game_recording']['audio']
                if len(refs)!=1:
                    raise ValueError('expected one primary music mapping')
                a=refs[0]
                tracks_by_key[a['bank'],a['parent'],a['stream']]+=1
                register('music',a['bank'],a['stream'],a['stream_index'],a['parent'])
            elif d.get('source_archive')=='movies.rpf':
                video.append(d)
            elif d.get('stem_id'):
                register('radio_stem',d['bank_offset'],d['stem_id'],d['stream_index'],d['stream_id'])
            elif d['layout']=='stem':
                register('radio_stem',d['bank'],d['stream_id'],d['stream_index'],d['parent_stream_id'])
            else:
                register('radio_short',d['bank'],d['stream_id'],d['stream_index'])
    stats['music.shared_static_keys']=sum(v>1 for v in tracks_by_key.values())
    with (game/'movies.rpf').open('rb') as f:
        for d in video:
            stats['video.rows']+=1
            stats['video.exact']+=int(video_matches(f,d))
    police=db(POLICE+'unified.tracks.sqlite')
    police.execute('attach database ? as sub',((root/POLICE/'unified.subtitles.zh-Hans.sqlite').resolve().as_uri()+'?mode=ro&immutable=1',))
    stats['police.missing_canonical']=police.execute('''select count(*) from source_aliases a left join
        sub.subtitle_sources b using(canonical_source_id) where b.canonical_source_id is null''').fetchone()[0]
    for asset,canonical in police.execute('select source_asset_id,canonical_source_id from source_aliases'):
        b,h,i=re.fullmatch(r'audio_([0-9a-f]+)_([0-9a-f]+)(?:_s([0-9]+))?',asset).groups()
        register('police',b,h,i)
        if canonical!=asset:stats['police.remapped']+=1
        if (int(b,16),int(h,16)) in npc:
            shared_cues.append((asset,canonical))
    npc_cues=db('npc/subtitles.zh-Hans.sqlite')
    def cues(c,identifier):
        return c.execute('select a,b,src,zh,speaker from subtitle_cue where audio_id=? order by a,b,rowid',(identifier,)).fetchall()
    for asset,canonical in shared_cues:
        left=cues(npc_cues,asset)
        right=police.execute('select a,b,src,zh,speaker from sub.subtitle_cue where audio_id=? order by a,b,rowid',(canonical,)).fetchall()
        if left and right:
            stats['shared.both_have_cues']+=1
            for col,name in [(2,'src'),(3,'zh'),(4,'speaker')]:
                if all(row[col] for row in left) and [r[col] for r in left]==[r[col] for r in right]:
                    stats['shared.exact_'+name]+=1
            if [r[:2] for r in left]==[r[:2] for r in right]:
                stats['shared.exact_times']+=1
    seen={}
    repeated=set()
    kinds=collections.defaultdict(set)
    with (game/'audio.rpf').open('rb') as f:
        for b,group in sorted(banks.items()):
            flag,keys,chunks=directory(f,b)
            stats[f'bank.{flag:02x}']+=1
            freq=collections.Counter(keys)
            if any(x>y for x,y in zip(keys,keys[1:])):
                stats['bank.unsorted']+=1
            for kind,key,idx,parent in group:
                stats[f'{kind}.flag_{flag:02x}']+=1
                if key in seen:
                    repeated.add(key)
                    if seen[key]!=b:
                        kinds['multiple_banks'].add(key)
                else:
                    seen[key]=b
                kinds[kind].add(key)
                if kind=='police':
                    if (b,key) in npc:stats['police.npc_same_pair']+=1
                    if (b,key) in radio:stats['police.radio_same_pair']+=1
                if not freq[key]:
                    stats[kind+'.missing_key']+=1
                if freq[key]>1:
                    stats[kind+'.same_bank_duplicate']+=1
                if parent is not None:
                    parent_ok=0<=idx<len(keys) and keys[idx]==parent
                    if parent_ok:stats[kind+'.parent_ok']+=1
                    if parent_ok and freq[key]:
                        stats[kind+'.both_keys']+=1
                    if parent_ok:
                        for tag,off,size in chunks[idx]:
                            if tag!=0x48 or size<12 or size>65536:continue
                            f.seek(b+off)
                            meta=f.read(size)
                            n=struct.unpack_from('<I',meta,8)[0]
                            if 12+16*n==size:
                                sub=[struct.unpack_from('<I',meta,12+i*16)[0] for i in range(n)]
                                if key in sub:
                                    stats[kind+'.child_in_48']+=1
                                    if sub.count(key)==1:stats[kind+'.unique_child_in_48']+=1
                    ok=parent_ok and bool(freq[key])
                else:
                    ok=(idx is not None and 0<=idx<len(keys) and keys[idx]==key) or (idx is None and freq[key]==1)
                if ok:stats[kind+'.directory_ok']+=1
                elif len(errors)<12:errors.append([kind,hex(b),hex(key),idx,hex(flag),freq[key]])
    shared=kinds['multiple_banks']
    stats['global.cross_bank_stream_ids']=len(shared)
    stats['global.unique_stream_values']=len(seen)
    stats['global.repeated_stream_values']=len(repeated)
    for kind,values in kinds.items():
        if kind!='multiple_banks':
            stats[kind+'.distinct_stream_values']=len(values)
            stats[kind+'.values_seen_in_multiple_banks']=len(values&shared)
    stats['global.banks']=len(banks)
    return {'exe_sha256':SHA,'static_short_names':dict(sorted(short_names.items())),'counts':dict(sorted(stats.items())),'first_mismatches':errors}


if __name__=='__main__':
    ap=argparse.ArgumentParser()
    ap.add_argument('--root',type=Path,default=ROOT)
    args=ap.parse_args()
    Game()  # verify local executable before applying layout
    print(json.dumps(run(args.root,GAME.parent),indent=2))
