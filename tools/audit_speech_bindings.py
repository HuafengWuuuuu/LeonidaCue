"""Offline check of ordinary speech keys in FishSub and original 1.0.2.1 text tables.
No audio, no fingerprint rows, no text export. A hit never authorizes deduplication.
"""
import lc_paths as lc
from collections import Counter, defaultdict
from contextlib import closing
import csv
import json
import mmap
from pathlib import Path
import re
import sqlite3
import struct
import sys
import zlib

from audit_native_catalog import GAME, ROOT, MASK, directory, suffix_key


def db(p):
    return closing(sqlite3.connect((ROOT/p).as_uri()+'?mode=ro&immutable=1', uri=True))


def finish(c):
    x = (c*9) & 0xffffffff
    return (x ^ (x >> 11))*32769 & 0xffffffff


def seed(s):
    a = 0
    for b in s.lower().encode('ascii'):
        a = ((a+b)*1025) & 0xffffffff
        a ^= a >> 6
    return a


def key(v, c, n):
    """2a9d36a, assuming no remap and no explicitly supplied text key."""
    x = finish(c)
    return finish(seed('%X_%02d' % (v ^ x if v != x else v, n)))


def rows(stats):
    banks = {}
    with (GAME.parent/'audio.rpf').open('rb') as f:
        for kind, p in [('npc','npc/fingerprints.sqlite'), ('radio','radio/tracks.sqlite')]:
            with db(kind+'/subtitles.zh-Hans.sqlite') as sub:
                cues = defaultdict(list)
                for a, text in sub.execute("select audio_id,src from subtitle_cue where trim(zh)!='' order by a,b,rowid"):
                    cues[a].append(text or '')
            with db(p) as tracks:
                for a, raw in tracks.execute('select id,info from tracks'):
                    d = json.loads(raw)
                    origin = 'stored'
                    if kind == 'npc':
                        v, = d['voice_hashes']
                        ctx, take = d.get('context_hash'), d['take']
                        context = seed(d['context_name'])
                        if ctx and context != int(ctx,16):
                            raise ValueError(a)
                        if not ctx:
                            origin = 'name'
                    elif d.get('layout') == 'speech':
                        refs = [x for x in d['refs'] if x.get('voice')]
                        if not refs:
                            stats[kind+'.no_voice'] += 1
                            continue
                        row, = refs
                        v, take = row['voice'], row['take']
                        context = int(row['context_hash'],16)
                    else:
                        stats[kind+'.'+d.get('layout','video')] += 1
                        continue
                    bank = int(d['bank'],16)
                    if bank not in banks:
                        banks[bank] = directory(f,bank)[1]
                    stream = banks[bank][int(d['stream_index'])]
                    if stream != int(d['stream_id'],16) or suffix_key(context,int(take)) & MASK != stream:
                        raise ValueError('audio mismatch '+a)
                    stats[kind+'.'+origin] += 1
                    yield kind, a, int(v,16), context, int(take), origin, cues[a]


def blobs(m):
    # Observed page framing of the language resources. Join aligned continuations.
    for p in range(16,len(m),4096):
        if m[p:p+2] not in (b'\x78\xda', b'\x78\x9c', b'\x78\x01'):
            continue
        d = b''
        j = p
        for _ in range(8):
            z = zlib.decompressobj()
            try:
                chunk = m[j:j+262144]
                body = z.decompress(chunk,4194304)
                if not z.eof and not z.unconsumed_tail:
                    chunk += m[j+262144:j+4194304]
                    body += z.decompress(chunk[262144:],16777216-len(body))
                if not z.eof:
                    break
            except zlib.error:
                break
            d += body
            j = (j+len(chunk)-len(z.unused_data)+15) & ~15
            if j%4096 == 16 or m[j:j+2] != b'x\xda':
                break
        if d:
            yield p,d


def records(m, wanted, stats):
    # Self-consistent resource descriptor, slots, row array and UTF-8 pool required.
    for p,d in blobs(m):
        k = d.find(bytes.fromhex('898847a8'))
        if k < 0 or d[k+16:k+20] != bytes.fromhex('89103399'):
            continue
        spans = []
        for offset in (4,36,52):
            size,base = struct.unpack_from('<IQ',d,k+offset)
            spans.append((base-0x50000000,size))
        (st,ln),(i,size),(tx,sz) = spans
        if any(not 0 <= a <= len(d)-b for a,b in spans) or ln%16 or size%272:
            raise ValueError(hex(p))
        stats['tables'] += 1
        data = memoryview(d)
        for b in range(i,i+size,272):
            for h,n in struct.iter_unpack('<I4xQ',data[b+16:b+272]):
                if not n or h not in wanted:
                    continue
                t = n >> 24
                if n & 0xffffff != 1 or t >= ln//16:
                    raise ValueError((hex(p),hex(h)))
                off = struct.unpack_from('<Q',d,st+t*16+8)[0] >> 20
                if off >= sz:
                    raise ValueError(hex(p))
                yield h,p,d[tx+off:d.index(0,tx+off,tx+sz)].decode('utf8')


def audit(out):
    stats = Counter()
    resources = list(rows(stats))
    by_pair = Counter((v,key(v,c,n)) for _,_,v,c,n,_,_ in resources)
    by_key = Counter(k for v,k in by_pair)
    stats['distinct_pairs'] = len(by_pair)
    stats['distinct_keys'] = len(by_key)
    hits = defaultdict(list)
    with (GAME.parent/'data.rpf').open('rb') as f, mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as m:
        for h,p,text in records(m,by_key,stats):
            hits[h].append((p,text))
    out.mkdir(parents=True,exist_ok=True)
    with (out/'speech-bindings.csv').open('w',encoding='utf8',newline='') as f:
        writer = csv.writer(f)
        writer.writerow('kind asset voice context take context_origin candidate_key distinct_voices zh_cues native_slots nonempty_slots exact_src_line'.split())
        for kind,a,v,c,n,origin,cues in resources:
            h = key(v,c,n)
            texts = [s for _,s in hits[h] if s]
            # Only after a numeric join, compare complete segments exactly, no fuzzy matching.
            lines = {line for s in texts for line in re.split(r'~sl:[^~]*~',s) if line}
            exact = any(s in lines for s in cues if s)
            stats[kind+'.rows'] += 1
            stats[kind+'.zh_cues'] += len(cues)
            stats[kind+'.has_zh'] += bool(cues)
            stats[kind+'.slots'] += bool(hits[h])
            stats[kind+'.nonempty'] += bool(texts)
            stats[kind+'.nonempty_has_zh'] += bool(texts and cues)
            stats[kind+'.exact_src_line'] += exact
            writer.writerow([kind,a,f'{v:08x}',f'{c:08x}',n,origin,f'{h:08x}',by_key[h],
                             len(cues),len(hits[h]),len(texts),int(exact)])
    print(json.dumps(stats,sort_keys=True,indent=2))


if __name__ == '__main__':
    audit(Path(sys.argv[1]) if len(sys.argv)>1 else (lc.BUILD / 'control073'))
