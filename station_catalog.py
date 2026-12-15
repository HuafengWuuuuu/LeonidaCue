"""Static radio IDs and conservative labels for offline research. No device or playback state."""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import sqlite3

from audio_index import GAME,Game
from audit_native_catalog import ROOT,directory,video_matches

FIELDS=('audio_id','layout','file_offset','row','stream','child','sources','programs',
        'categories','label','label_basis','cue_count','first_start','last_end','speaker_count')


def labels(refs):
    def distinct(key):
        return sorted({r[key].strip() for r in refs if r.get(key) and r[key].strip()})
    sources,programs,categories=map(distinct,['station','program','category'])
    if len(sources)==1:
        value=sources[0]
        basis='single_source'
    elif not sources and len(programs)==1:
        value=programs[0]
        basis='single_program'
    else:
        value=''
        basis='ambiguous' if sources or programs else 'unknown'
    return dict(sources=sources,programs=programs,categories=categories,label=value,label_basis=basis)


def rows(root,game):
    def db(name):
        return sqlite3.connect((root/'radio'/name).resolve().as_uri()+'?mode=ro&immutable=1',uri=True)
    cues=db('subtitles.zh-Hans.sqlite')
    tracks=db('tracks.sqlite')
    summary={key:rec for key,*rec in cues.execute('''select audio_id,count(*),min(a),max(b),
                count(nullif(trim(speaker),'')) from subtitle_cue group by audio_id''')}
    with (game/'audio.rpf').open('rb') as f,(game/'movies.rpf').open('rb') as movies:
        for key,raw in tracks.execute('select id,info from tracks order by id'):
            d=json.loads(raw)
            layout=d.get('layout','video')
            result=dict(audio_id=key,layout=layout,**labels(d['refs']))
            count,first,last,speakers=summary.pop(key)
            result.update(cue_count=count,first_start=first,last_end=last,speaker_count=speakers)
            if layout=='video':
                if not video_matches(movies,d):
                    raise ValueError('movie mismatch '+key)
                result.update(file_offset=d['source_offset_hex'])
                result.update(label='',label_basis='video_separate')
            else:
                bank=int(d.get('bank') or d['bank_offset'],16)
                idx=int(d['stream_index'])
                flag,keys,chunks=directory(f,bank)
                target=int(d.get('stem_id') or d['stream_id'],16)
                result.update(file_offset=hex(bank),row=idx,stream=f'{keys[idx]:08x}')
                if layout=='speech':
                    if flag!=2 or keys[idx]!=target:
                        raise ValueError('speech mismatch '+key)
                elif layout=='stem':
                    parent=int(d.get('parent_stream_id') or d['stream_id'],16)
                    if flag!=0x25 or keys[idx]!=parent or target not in keys:
                        raise ValueError('parent mismatch '+key)
                    [(off,size)]=[(o,s) for tag,o,s in chunks[idx] if tag==0x48]
                    if size<12 or size>65536:
                        raise ValueError('unexpected child list '+key)
                    f.seek(bank+off)
                    data=f.read(size)
                    n=int.from_bytes(data[8:12],'little')
                    if len(data)!=12+n*16 or sum(int.from_bytes(data[p:p+4],'little')==target
                            for p in range(12,len(data),16))!=1:
                        raise ValueError('child mismatch '+key)
                    result['child']=f'{target:08x}'
                else:
                    raise ValueError('unknown layout '+layout)
            yield result
    if summary:
        raise ValueError('unmatched cue IDs')


def write(path,root=ROOT,game=GAME.parent):
    Game()
    table=list(rows(root,game))
    path.parent.mkdir(parents=True,exist_ok=True)
    with path.open('w',encoding='utf-8-sig',newline='') as out:
        writer=csv.DictWriter(out,fieldnames=FIELDS)
        writer.writeheader()
        for item in table:
            writer.writerow({k:json.dumps(v,ensure_ascii=False) if isinstance(v,list) else v
                             for k,v in item.items()})
    print(len(table),'resources',sum(r['cue_count'] for r in table),'cues',
          sum(r['speaker_count'] for r in table),'named cue speakers')
    print(Counter((r['layout'],r['label_basis']) for r in table))


if __name__=='__main__':
    ap=argparse.ArgumentParser()
    ap.add_argument('output',type=Path)
    write(ap.parse_args().output)
