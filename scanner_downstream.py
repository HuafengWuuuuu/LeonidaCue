"""Offline scanner graph. No audio samples or attribution of bus energy to a sentence."""
import csv
import json
from collections import Counter, defaultdict
import math
from pathlib import Path
from capture import Capture, busname as base_name, floats
from gain083 import EFFECTS
from mix083 import dispatch, returns, route_bus, post_branch


def busname(h):
    name=base_name(h)
    return EFFECTS.get(name,name)


POS, FE, SFX, BED = 'ScannerPos', 'ScannerFE', 'SFX Mix', 'Bed Channels'
TRACK = {POS, FE, SFX, BED, 'Spatial_Reverb', 'Delay_Reflection',
         'NonEnv_Small', 'NonEnv_Medium', 'NonEnv_Large', 'Convolution_Reverb', 'Convolution_ER'}


def scene(c, t, tick, inputs):
    # Input generation and observed node generation have different clocks.
    # Record the node only as context. Never use labels to prove sound output.
    gate,_=dispatch(c,t,tick)
    post=post_branch(c,t,tick)
    snapshot=dict(ms=t,tick=tick,dispatch=gate,post=post,rows=[],buses={})
    for i,v in sorted(inputs):
        for j in range(min(v[6],256)):
            ts,s=c.state['send'].get((i,j),(None,()))
            if ts!=t or not s or s[0]!=v[0] or not 1<=s[3]<=16 or len(s)!=7+2*s[3]:
                continue
            b=c.at('bus',s[2])
            if not b or b[0]!=s[2]:
                continue
            target=busname(b[1])
            data=returns(c,i,v[0],v[2],0x500)
            links=data[1] if data and data[0]==t else []
            if not (target in (POS,FE) or target.startswith('SpchDsp_') or
                    any(src in (POS,FE) for src,_,_ in links)):
                continue
            node_time,n=c.state['node'].get((v[1],0),(None,()))
            snapshot['rows'].append(dict(input=i,node=v[1],node_ms=node_time,node_header=n[:3],
                gen=v[0],buffer=v[2],state=v[4],flags=v[5],dest=target,links=links,
                gains=[floats(x) for x in s[7:]],rms=floats(v[9]),masks=v[11:14]))
    for (i,_),(bt,b) in c.state['bus'].items():
        if bt!=t or b[9]!=tick:
            continue
        name=busname(b[1])
        if name not in (POS,FE,SFX,BED) and not name.startswith('SpchDsp_'):
            continue
        def current(sub, field):
            stamp,val=c.state['extra'].get((i,sub),(None,()))
            return val if stamp==t and val and val[field]==tick else ()
        snapshot['buses'][name]=dict(sends=b[4],channels=b[2],phase=current(0x300,4),
                                    fx=current(0x801,1),edges=b[3])
    return snapshot


def report(session, folder):
    c = Capture(Path(session))
    config = Counter()
    dirty, buses = set(), set()
    evidence = []
    ids = set()
    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    path = folder / (c.path.name + '.csv')
    with path.open('w', newline='') as out:
        writer = csv.writer(out)
        writer.writerow('ms tick input node gen src dst state mask factor rms cur prev ramp dispatch stages post count gains'.split())

        def flush():
            for i in buses:
                t, b = c.state['bus'].get((i,0),(None,()))
                if not b or b[0]!=i or busname(b[1]) not in TRACK:
                    continue
                def fresh(name, sub):
                    when, val = c.state[name].get((i,sub),(None,()))
                    return val if t==when else ()
                fx, phase = fresh('extra',0x801), fresh('extra',0x300)
                connections = []
                for j in range(b[3]):
                    edge, mask = fresh('edge',j), fresh('extra',0x900+j)
                    if not edge or not edge[6]:
                        connections.append(None)
                        continue
                    dest = c.at('bus',edge[1])
                    connects = mask[4:] if mask and mask[1:4]==(b[9],edge[0],edge[1]) else ()
                    connections.append((busname(dest[1]) if dest else None,edge[2],edge[3],
                                        floats(edge[7]) if len(edge)>7 else None,connects))
                key = (busname(b[1]),b[2],b[5],b[7],phase[3:4]+phase[5:7],fx[2:8],tuple(connections))
                config[key]+=1
            buses.clear()
            frames=defaultdict(list)
            for i in dirty:
                stamp,v=c.state['input'].get((i,0),(None,()))
                if v:
                    frames[stamp,v[10]].append((i,v))
            for i in sorted(dirty):
                t,v = c.state['input'].get((i,0),(None,()))
                if not v or not 1<=v[6]<=256 or v[2]>=65535:
                    continue
                data = returns(c,i,v[0],v[2],0x500)
                if not data or data[0]!=t or len(data[1])!=1:
                    continue
                src,mask,factor=data[1][0]
                src=EFFECTS.get(src,src)
                if src not in TRACK and not src.startswith('SpchDsp_'):
                    continue
                up=c.at('extra',i,0x600)[2]
                head=c.at('extra',i,0x500)
                tick=v[10]
                gate,last=dispatch(c,t,tick)
                before=route_bus(c,up,t,tick)
                if src.startswith("SpchDsp_") and (t,tick) not in ids:
                    ids.add((t,tick))
                    evidence.append(scene(c,t,tick,frames[t,tick]))
                for slot in range(v[6]):
                    ts,s=c.state['send'].get((i,slot),(None,()))
                    if ts!=t or not s or s[0]!=v[0] or not 1<=s[3]<=16 or len(s)!=7+2*s[3]:
                        continue
                    b=c.at('bus',s[2])
                    if not b or b[0]!=s[2]:
                        continue
                    values=[floats(z) for z in s[7:]]
                    if None in values:
                        continue
                    dst=route_bus(c,s[2],t,tick)
                    ok=bool(last is not None and last<0x80000000 and before and dst and
                            len(head)==6 and before[0]<head[5]+1<=dst[0]<=last and
                            mask & before[1] and factor and b[5]==1 and dst[1])
                    post=post_branch(c,t,tick)
                    count=c.at('extra',0,0x400)[11] if post else ''
                    writer.writerow([t,tick,i,v[1],v[0],src,busname(b[1]),v[4],mask,factor,
                                     floats(v[9]),max(values[:s[3]]),max(values[s[3]:]),s[6],gate,int(ok),post,count,
                                     ' '.join(map(str,values))])
            dirty.clear()

        for _,name,i,_,v in c.events():
            if name=='input' and v:dirty.add(i)
            elif name=='bus' and v:buses.add(i)
            elif name=='clock' and (buses or dirty):flush()
        flush()
    path.with_suffix('.json').write_text(json.dumps(dict(blocks=c.blocks,warnings=c.warnings,
        scenes=evidence,configs=[[count,*key] for key,count in config.most_common()]),indent=2))
    print(path,c.blocks,c.warnings,flush=True)


def direct_ceiling(rows):
    """Conditional upper limit of the strongest direct lane, in linear RMS.

    Assumes the supplied RMS really describes the samples sent in this
    block. Historical meters may use another filter buffer. Never a gate.
    """
    if not rows:
        return None
    lanes=[0.]*16
    for row in rows:
        rms,gains=row["rms"],row["gains"]
        if (row["dest"]!=SFX or row["links"]!=[[POS,1,1.0]] or
                rms is None or not math.isfinite(rms) or rms<0 or
                len(gains)!=32 or any(x is None or not math.isfinite(x) for x in gains)):
            return None
        for i in range(16):
            current,previous=gains[i],gains[i+16]
            if max(current,previous)>1e-5:
                lanes[i]+=rms*max(abs(current),abs(previous))
    return max(lanes)


def summarize(path):
    path=Path(path)
    data=json.loads(path.read_text())
    links=defaultdict(list)
    counts=Counter()
    with path.with_suffix(".csv").open(newline="") as f:
        for r in csv.DictReader(f):
            if r["src"] not in (POS,FE) and not r["src"].startswith("SpchDsp_"):
                continue
            links[int(r["ms"]),int(r["tick"])].append(r)
    for snap in data["scenes"]:
        key=snap["ms"],snap["tick"]
        pairs=links[key]
        first=[r for r in pairs if r["src"].startswith("SpchDsp_") and r["dst"]==POS]
        tail=[r for r in pairs if r["src"]==POS and r["dst"]==SFX]
        if not first:
            continue
        counts["observed"]+=1
        if not tail or any(r["state"]!="1" or r["stages"]!="1" or r["post"]!="bus0_candidate"
                           or r["mask"]!="1" or float(r["factor"])!=1 for r in first+tail):
            counts["excluded"]+=1
            continue
        counts["paired"]+=1
        rows=snap["rows"]
        receivers=[r for r in rows if r["dest"]==SFX and r["links"]==[[POS,1,1.0]]]
        if len(receivers)!=len(tail):
            raise ValueError(("inconsistent sweep",key))
        limit=direct_ceiling(receivers)
        level=round(20*math.log10(limit),2) if limit else "silent" if limit==0 else "unknown"
        dsp=[r for r in rows if any(p["src"]==r["dest"] for p in first)]
        extras=[r for r in rows if r["dest"]==POS and not r["links"]]
        counts["multiple_dsp_inputs"]+=int(len(dsp)>1)
        counts["extra_pos_input"]+=int(bool(extras))
        print(*key,"dsp_nodes",[r["node"] for r in dsp],"pos_extra",[r["node"] for r in extras],
              "direct_receivers",len(receivers),"conditional_ceiling_db",level)
    print(path.name,dict(counts),"warnings",data["warnings"])


def legacy_peaks(folder):
    """0.8.17 only. Compare the logged decision and available downstream peak.
    Missing samples and unrecorded parallel paths cannot establish silence.
    """
    folder=Path(folder)
    events=defaultdict(list)
    with (folder/"aligned.tsv").open(encoding="utf-8-sig",newline="") as f:
        for r in csv.DictReader(f,delimiter="\t"):
            if r["kind"]=="0" and r["wav_ms"]:
                events[r["token"]].append(r)
    with (folder/"cues.tsv").open(encoding="utf-8-sig",newline="") as f:
        visible=[r for r in csv.DictReader(f,delimiter="\t") if r["kind"]=="police" and r["visible"]]
    print("token gate_db threshold first_pos_db peak_pos_db hits samples visible_ms")
    paired=0
    for c in visible:
        es=events[c["token"]]
        gate=next((e for e in es if e["event"]=="gate_pass"),None)
        peaks=[float(e["dbfs"]) for e in es if e["event"]=="pos_mix" and e["dbfs"]]
        if not peaks or not gate or not gate["limit_dbfs"]:
            continue
        paired+=1
        lim=float(gate["limit_dbfs"])
        print(c["token"],gate["dbfs"],lim,peaks[0],max(peaks),sum(p>=lim for p in peaks),
              len(peaks),c["visible"])
    print("visible",len(visible),"paired",paired)


if __name__=='__main__':
    import sys
    for folder in sys.argv[2:]:
        if sys.argv[1]=="--legacy":
            legacy_peaks(folder)
        elif sys.argv[1]=="--summary":
            summarize(folder)
        else:
            report(folder,sys.argv[1])
            summarize(Path(sys.argv[1])/(Path(folder).name+".json"))
