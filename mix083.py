"""Reconstruct *separate* input, send and bus observations, never a per-voice final level."""
from capture import Capture, busname, floats
from pathlib import Path
import csv
import math
import struct
import sys


def returns(cap, node, generation, buffer):
    """Checked type-3 bus selectors. A reference is not proof of audible output."""
    t, head = cap.state['extra'].get((node,0x100),(0,()))
    if not head or head[1]!=generation or head[2]>32 or head[3]!=buffer or head[4]&2:
        return None
    result=[]
    for slot in range(head[2]):
        time, link = cap.state['extra'].get((node,0x200+slot),(0,()))
        if time!=t or len(link)!=6 or link[1]!=generation:
            return None
        _,_,src,lo,hi,bits=link
        bus=cap.at('bus',src)
        factor=struct.unpack('<e',struct.pack('<H',bits))[0]
        if not bus or bus[0]!=src or not math.isfinite(factor):
            return None
        result.append((busname(bus[1]),lo|(hi<<32),factor))
    return t,result


def analyze(session, folder):
    cap=Capture(session)
    root=Path(folder)
    with (root/'source_selection.csv').open(encoding='utf-8-sig') as f:
        targets={(int(r['node']),int(r['generation'])):r['kind'] for r in csv.DictReader(f)
                 if r['decision'] in ('dialogue_candidate','player_candidate')}
    with (root/'mix083.csv').open('w',newline='') as file:
        w=csv.writer(file)
        w.writerow('ms tick input node gen kind bus state flags inv ch gain previous rms unavailable bus_tick mode meter enabled contributors bus_rms refs_ms return_links phase_closed idle'.split())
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
                link=returns(cap,obj,node[0],v[2]) if node[1]==3 else None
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
                    w.writerow([t,v[10],i,obj,node[0],kind,busname(b[1]),v[4],v[5],s[5],v[3],
                                max(map(abs,g[:s[3]])),max(map(abs,g[s[3]:])),floats(v[9]),b[6],
                                b[9],b[5],b[7],b[8],b[4],
                                max(rms) if b[7] and rms and None not in rms else '',
                                *(link or ('','')), *status])
            dirty.clear()
        for _,k,i,_,v in cap.events():
            if k=='input' and v:dirty.add(i)
            elif k=='clock':flush()
        flush()
    print(cap.blocks,cap.warnings)
    if cap.warnings:raise ValueError('incomplete session')


if __name__=='__main__':
    analyze(*sys.argv[1:])
