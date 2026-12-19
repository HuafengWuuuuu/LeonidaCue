"""Reconstruct *separate* input, send and bus observations, never a per-voice final level."""
from capture import Capture, busname, floats
from pathlib import Path
import csv
import json
import math
import struct
import sys


def returns(cap, node, generation, buffer, sub=0x100):
    """Checked type-3 bus selectors. A reference is not proof of audible output."""
    t, head = cap.state['extra'].get((node,sub),(0,()))
    if len(head)<5 or head[0]!=0x240 or head[1]!=generation or head[2]>32 or head[3]!=buffer or head[4]&2:
        return None
    result=[]
    for slot in range(head[2]):
        time, link = cap.state['extra'].get((node,sub+0x100+slot),(0,()))
        if time!=t or len(link)!=6 or link[0]!=0x40+16*slot or link[1]!=generation or link[5]>65535:
            return None
        _,_,src,lo,hi,bits=link
        bus=cap.at('bus',src)
        factor=struct.unpack('<e',struct.pack('<H',bits))[0]
        if not bus or bus[0]!=src or not math.isfinite(factor):
            return None
        result.append((busname(bus[1]),lo|(hi<<32),factor))
    return t,result


def dispatch(cap, t, tick):
    tm, item = cap.state['extra'].get((0,0x400),(0,()))
    if tm!=t or len(item) not in (8,12) or item[0]!=0x3cdfa or item[1]!=tick:
        return '', None
    _,_,end,fn,a,b,sink,last=item[:8]
    if end!=tick:
        return 'cross_tick', None
    if b==1 and a!=1:
        return 'skip', last
    if fn!=0x279eb0:
        return 'other', last
    return ('bus0' if sink else 'no_sink'), last


def post_branch(cap, t, tick):
    tm, item=cap.state['extra'].get((0,0x400),(0,()))
    if (tm!=t or len(item)!=12 or item[0]!=0x3cdfa or item[1]!=tick or
            item[2]!=tick or item[8]!=0x5267350 or 0xffffffff in item[9:]):
        return ''
    if item[4] or item[9]&1 or item[10]&1 or not item[11]:
        return 'skip'
    return 'bus0_candidate'


def route_bus(cap, bus, t, tick):
    # Require matching identities from the full bus inventory, but use
    # only the short sample taken during the input sweep for current state.
    tm, row=cap.state['extra'].get((bus,0x700),(0,()))
    if tm!=t or len(row)!=7 or row[0]!=0x7e4 or row[1]!=tick or row[4]>=0x80000000:
        return None
    b=cap.at('bus',bus)
    if len(b)<6 or (b[0],b[1],b[2],b[5])!=(bus,row[2],row[3],row[6]):
        return None
    return row[4],row[5]


def selectors(cap, i, t, v, last):
    # Only an input-bound, contemporaneous descriptor can establish a
    # structural route. A node-only scan is exported separately.
    if last is None or last>=0x80000000:
        return ''
    data=returns(cap,i,v[0],v[2],0x500)
    if not data or data[0]!=t:
        return ''
    head=cap.at('extra',i,0x500)
    if len(head)!=6 or head[5]>=last:
        return ''
    execution=head[5]+1
    entries=[]
    for slot, (_,mask,factor) in enumerate(data[1]):
        src=cap.at('extra',i,0x600+slot)[2]
        count=cap.at('bus',src)[2]
        info=route_bus(cap,src,t,v[10])
        if info is None:
            continue
        before,present=info
        if before>=execution or not 1<=count<=16:
            continue
        bits=mask & ((1<<count)-1) & present
        if bits and factor!=0:
            entries.append([src,bits,factor,before,execution])
    return json.dumps(entries,separators=(',',':'))


def analyze(session, folder, observer=None):
    cap=Capture(session)
    root=Path(folder)
    with (root/'source_selection.csv').open(encoding='utf-8-sig') as f:
        targets={(int(r['node']),int(r['generation'])):r['kind'] for r in csv.DictReader(f)
                 if r['decision'] in ('dialogue_candidate','player_candidate')}
    with (root/'mix083.csv').open('w',newline='') as file:
        w=csv.writer(file)
        w.writerow('ms tick input node gen kind bus state flags inv ch gain previous rms unavailable bus_tick mode meter enabled contributors bus_rms refs_ms return_links phase_closed idle bus_id stage dispatch mode1_mask selectors post_dispatch'.split())
        dirty=set()
        def flush():
            for i in sorted(dirty):
                t,v=cap.state['input'].get((i,0),(0,()))
                if not v or v[6]>256 or v[2]>=65535:continue
                obj=v[1]
                node=cap.at('node',obj)
                if not node:continue
                kind=targets.get((obj,node[0]))
                if node[1]==3:kind='return3'
                if not kind:continue
                if node[1]==0 and (v[3]>=4 or node[3+v[3]]!=v[2]):continue
                if observer is not None and kind!='return3':
                    observer(cap,t,i,v,node,kind)
                link=returns(cap,obj,node[0],v[2]) if node[1]==3 else None
                gate,last=dispatch(cap,t,v[10])
                post=post_branch(cap,t,v[10])
                checks=selectors(cap,i,t,v,last) if kind=='return3' and node[2]==0x65f4d30 else ''
                for slot in range(v[6]):
                    ts,s=cap.state['send'].get((i,slot),(0,()))
                    if ts!=t or not s or s[0]!=v[0] or not s[3] or len(s)!=7+2*s[3]:continue
                    b=cap.at('bus',s[2])
                    if not b or b[0]!=s[2]:continue
                    g=[floats(x) for x in s[7:]]
                    if None in g:continue
                    rms=[floats(x) for x in b[10:10+b[2]]]
                    phase=cap.at('extra',s[2],0x300)
                    status=phase[1:3] if phase and phase[4]==b[9] else ('','')
                    # Signed comparison in the mode 1 path. Keep original
                    # maxima for descriptive analysis of older sessions.
                    mask=sum(1<<c for c in range(s[3]) if max(g[c],g[c+s[3]])>1e-5)
                    info=route_bus(cap,s[2],t,v[10])
                    dest_stage=info[0] if info else None
                    if last is None or last>=0x80000000 or (dest_stage is not None and dest_stage>last):
                        dest_stage=None
                    w.writerow([t,v[10],i,obj,node[0],kind,busname(b[1]),v[4],v[5],s[5],v[3],
                                max(map(abs,g[:s[3]])),max(map(abs,g[s[3]:])),floats(v[9]),b[6],
                                b[9],b[5],b[7],b[8],b[4],
                                max(rms) if b[7] and rms and None not in rms else '',
                                *(link or ('','')), *status, s[2],dest_stage,
                                gate,mask if b[5]==1 else '',checks,post])
            dirty.clear()
        for _,k,i,_,v in cap.events():
            if k=='input' and v:dirty.add(i)
            elif k=='clock':flush()
        flush()
    print(cap.blocks,cap.warnings)
    if cap.warnings:raise ValueError('incomplete session')


if __name__=='__main__':
    analyze(*sys.argv[1:])
