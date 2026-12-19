"""Read LC captures, retaining only numeric routing observations from one input sweep."""
import lc_paths as lc
import csv
from collections import Counter, defaultdict
from pathlib import Path
from capture import Capture, busname, floats, joaat

DYNAMIC = {joaat(f'{prefix}{i}'): f'{prefix}{i}' for prefix,n in [('Dyn',32),('DynStereo',16)] for i in range(n)}
def label(h):
    return DYNAMIC.get(h) or busname(h)

def extract(session, dest):
    c = Capture(Path(session))
    dirty = set()
    with Path(dest).open('w', newline='') as f:
        w = csv.writer(f)
        w.writerow('ms tick input node channel src dest slots mask scalar gain rms blocked mode contributors busTick upCount upTick'.split())
        def flush():
            for i in sorted(dirty):
                t,m = c.state['input'].get((i,0),(0,()))
                if not m or not 1 <= m[6] <= 256:
                    continue
                gen,node,buf,ch,_,_,n,_,_,rms,tick = m[:11]
                th,h = c.state['extra'].get((i,0x500),(0,()))
                tl,l = c.state['extra'].get((i,0x600),(0,()))
                src,slots,mask,scalar,up = 'other',0,0,0,None
                if th == tl == t and h and l and h[1] == l[1] == gen and h[3] == buf and not h[4]&2:
                    up = c.at('bus',l[2])
                    if up:
                        src,slots,mask,scalar = label(up[1]),h[2],l[3],l[5]
                for k in range(n):
                    tf,s = c.state['send'].get((i,k),(0,()))
                    if tf != t or not s or s[0] != gen or not 1 <= s[3] <= 16:
                        continue
                    b = c.at('bus',s[2])
                    if not b:
                        continue
                    dst = label(b[1])
                    if not (dst.startswith(('Radio','Dyn','Scanner','Speech','Spch')) or
                            src.startswith(('Radio','Dyn','Spch','Scanner')) and dst in ('SFX Mix','Bed Channels')):
                        continue
                    gains = [floats(x) for x in s[7:]]
                    if not gains or None in gains:
                        continue
                    w.writerow([t,tick,i,node,ch,src,dst,slots,mask,scalar,max(gains),floats(rms),s[5],b[5],b[4],b[9],
                                up[4] if up else -1,up[9] if up else -1])
            dirty.clear()
        for t,k,i,j,v in c.events():
            if k == 'input' and v:
                dirty.add(i)
            elif k == 'clock' and dirty:
                flush()
        flush()
    print(c.blocks, c.warnings)

def batches(path):
    with Path(path).open(newline='') as f:
        frame = defaultdict(list)
        last = None
        for row in csv.DictReader(f):
            t = row['ms']
            if t != last:
                yield from frame.values()
                frame.clear()
                last = t
            frame[row['tick']].append(row)
        yield from frame.values()

def estimate(r):
    # Level proxy from captured input RMS, not samples at the send callback.
    if r['blocked'] != '0' or r['mode'] != '1' or not r['rms']:
        return None
    rms = float(r['rms'])
    return None if rms < 0 else rms * max(0.,float(r['gain']))

def unit(r):
    return r['slots']=='1' and r['mask']=='1' and r['scalar']=='15360'

def radio_paths(frame):
    for a in frame:
        mid = a['dest']
        if not (a['src'].startswith('Radio_M_') and mid.startswith('Dyn') and mid[3:].isdigit()):
            continue
        if not unit(a) or a['mode']!='1' or a['blocked']!='0' or float(a['gain'])<=1.e-5:
            continue
        if sum(x['dest']==mid for x in frame)!=1:
            continue
        ends = [r for r in frame if r['src']==mid and r['dest']=='SFX Mix' and unit(r)]
        for b in ends:
            if a['ms']==b['ms'] and a['tick']==b['tick']:
                yield a,b

def catalog(path,assets):
    import mmap,struct
    out={}
    with path.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as b:
        n,m=struct.unpack_from('<II',b,8)
        base=16+n*80
        def fetch(i):
            start,end,o,size=struct.unpack_from('<IIII',b,base+16*i)
            p=base+m*16+o
            fields=b[p:p+size].decode().split(chr(0))
            return fields[0],(start,end,fields[1])
        for first,count,kind,track in struct.iter_unpack('<64xIIII',b[16:base]):
            if kind<2 or not count:
                continue
            name,_=fetch(first)
            if name in assets:
                out[name]=[fetch(j)[1] for j in range(first,first+count)]
    return out

def analyze(path, review, index):
    from audit_song_levels import rows
    ids = {(r['node'],r['generation']):r for r in rows(review,'source_selection')
           if r['kind'] in ('music','radio')}
    smp = {(r['ms'],r['node']):r for r in rows(review,'radio_samples')}
    cat = catalog(index,{r['asset'] for r in ids.values()})
    stats,groups,assets,with_text = Counter(),Counter(),Counter(),Counter()
    for frame in batches(path):
        feeds = defaultdict(dict)
        direct = set()
        for r in frame:
            v = estimate(r)
            if not v:
                continue
            if r['src'].startswith(('Radio_M_', 'Radio_S_')) and r['dest']=='SFX Mix':
                direct.add(r['src'][-1])
            if r['dest'].startswith('RadioDjSc_'):
                p = smp.get((r['ms'],r['node']))
                if not p:
                    continue
                z = ids.get((p['node'],p['generation']),{})
                pos = int(p['sample'])*1000//(int(p['rate'])*int(p['channels']))
                asset = z.get('asset','?')
                timed = any(st<=pos<en for st,en,_ in cat.get(asset,[]))
                feeds[r['dest'][-1]][r['node']]=(z.get('kind','?'),asset,pos,p['control'],timed)
        for lane,src in feeds.items():
            if len(src)<2 or lane not in direct:
                continue
            sig = '+'.join(sorted(x[0] for x in src.values()))
            groups[sig]+=1
            if len({x[3] for x in src.values()})>1:
                stats['control_conflicts']+=1
                continue
            if any(x[0]=='music' and x[4] for x in src.values()) and any(x[0]=='radio' and x[4] for x in src.values()):
                stats['same_control_timed_overlap']+=1
        for a,b in radio_paths(frame):
            stats['observed_pairs']+=1
            lane=a['src'][-1]
            if lane in direct:
                stats['with_direct']+=1
            if (estimate(b) or 0)>=.01:
                stats['proxy_above_minus40']+=1
                for kind,asset,pos,ctrl,timed in feeds[lane].values():
                    assets[asset]+=1
                    if timed:
                        with_text[asset]+=1
        if len({r['node'] for r in frame if r['dest']=='Speech' and estimate(r)})>1:
            stats['speech_multiple']+=1
        for r in frame:
            if not r['src'].startswith('SpchDsp_') or r['dest']!='ScannerPos':
                continue
            tails=[x for x in frame if x['src']=='ScannerPos' and x['dest']=='SFX Mix']
            initial=[x for x in frame if x['dest']==r['src']]
            if initial and tails:
                stats['scanner_chain']+=1
                if len(initial)>1:
                    stats['scanner_multiple']+=1
                if max(estimate(x) or 0 for x in initial)>=.01 and all(estimate(x) is not None for x in tails):
                    if max(estimate(x) for x in tails)<.01:
                        stats['scanner_high_then_low']+=1
    return dict(summary=dict(stats),shared=dict(groups),above_by_asset=dict(assets),timed=dict(with_text))

if __name__=='__main__':
    import argparse,json
    ap=argparse.ArgumentParser()
    ap.add_argument('csv',type=Path)
    ap.add_argument('--extract',type=Path)
    ap.add_argument('--review',type=Path,required=True)
    ap.add_argument('--catalog',type=Path,default=(lc.BUILD / 'catalog.bin'))
    args=ap.parse_args()
    if args.extract:
        extract(args.extract,args.csv)
    print(json.dumps(analyze(args.csv,args.review,args.catalog),indent=2))
