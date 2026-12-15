"""Read-only LCAD v1 index, complete block and checkpoint survey. No inferred tail."""
import collections, csv, json, struct, sys
from pathlib import Path
from capture import Capture, R, TYPES, MASK, U32, busname, require

def rows(raw):
    p=0
    while p<len(raw):
        key,t,b,tag=R.unpack_from(raw,p)
        p+=R.size
        n=tag&255
        require(n<=60 and b==(1<<n)-1,'partial row inside checkpoint')
        yield TYPES[key>>56],key>>24&U32,key&MASK,t,struct.unpack_from(f'<{n}I',raw,p)
        p+=n*4
    require(p==len(raw),'trailing bytes')

def survey(path):
    cap=Capture(path)
    peaks=collections.Counter()
    node_types=collections.Counter()
    station=collections.Counter()
    edges=collections.Counter()
    streams=collections.Counter()
    dec=collections.Counter()
    layouts=collections.Counter()
    failures=collections.Counter()
    levels=set()
    last=None;count=0
    for seq,t,flags,raw in cap.blocks_iter():
        last=raw
        if not flags&1:continue
        count+=1
        obs=collections.defaultdict(dict)
        for k,i,j,when,v in rows(raw):
            if k=='node':node_types[v[1],v[2]]+=1
            if k=='decoder':dec[v[3],v[4]]+=1
            if k=='entry':streams[v[3],j]+=1
            if k=='bank':layouts[v[2]]+=1
            if k=='levels':levels.add(v)
            obs[k][i,j]=v
        for k,v in obs.items():peaks[k]=max(peaks[k],len(v))
        for (i,_),v in obs['edge'].items():
            a=obs['bus'].get((i,0));b=obs['bus'].get((v[1],0))
            if a and b:edges[busname(a[1]),busname(b[1])]+=1
        game=obs['game'].get((0,0));root=obs['radio'].get((0,0))
        if game and root and game[8] not in (0,U32):
            active=[r for r in obs['station'].values() if r[0]==root[1]]
            station['track']+=1
            if len(active)==1:
                st=active[0]
                station['pointer']+=1
                if st[1]==game[7]:station['hash_matches']+=1
                sources=[r for r in obs['source'].values() if r[15]==st[2]!=65535]
                station['matching_controls']+=len(sources)
                station['has_control']+=bool(sources)
                station['unique_control']+=len(sources)==1
            controls=[v[2] for v in obs['station'].values()]
            station['contiguous_ids']+=sorted(controls)==list(range(len(controls)))
        for (i,_),v in obs['bank'].items():
            n=sum(len(page)-4 for j in range(0,v[3],56)
                  if (page:=obs['directory'].get((i,j))) and page[0]==v[1])
            if n!=v[3]:failures[v[2]]+=1
    require(last is not None,'no complete blocks')
    index=False
    try:
        with (path/'capture.index').open() as f:
            r=csv.reader(f);next(r,None)
            index=[tuple(map(int,x)) for x in r]==cap.ledger
    except (OSError,ValueError):pass
    clock=[];pos=0
    while pos<len(last):
        key,ms,b,tag=R.unpack_from(last,pos)
        if key>>56==1:clock.append(ms)
        pos+=R.size+4*b.bit_count()
    require(pos==len(last),'partial row in final block')
    def fmt(counter):return {str(k):v for k,v in sorted(counter.items())}
    observed=cap.ledger[-1][2]+40+cap.ledger[-1][5]
    dest=path/'analysis';dest.mkdir(exist_ok=True)
    with (dest/'checkpoint_edges.csv').open('w',newline='',encoding='utf-8-sig') as f:
        w=csv.writer(f);w.writerow(['origin','destination','edge_slot_observations'])
        for (a,b),n in sorted(edges.items()):w.writerow([a,b,n])
    report=dict(session=cap.meta['session'],clean_shutdown=bool(cap.meta['closed']),index_matches=index,
                complete_bytes=observed,tail_bytes=(path/'capture.lcad').stat().st_size-observed,
                intact_blocks=cap.blocks,checkpoints=count,final_block_ticks=clock,warnings=cap.warnings,
                peak_checkpoint_counts=peaks,node_kind_and_vtable=fmt(node_types),
                decoder_family_and_codec=fmt(dec),banks=fmt(layouts),partial_stream_tables=fmt(failures),
                layout_and_layer_flag=fmt(streams),station=station,setting_values=sorted(levels))
    data=json.dumps(report,indent=2)
    (dest/'recovery.json').write_text(data,encoding='utf8')
    print(data)
if __name__=='__main__':survey(Path(sys.argv[1]))
