"""Per-input, per-send branch measurements. No PCM and no final-output claims."""
from pathlib import Path
from collections import Counter, defaultdict
import math
import statistics
import csv
import json
import sys

from capture import busname, floats
from mix083 import analyze, dispatch, route_bus


def unity_bed_route(cap,t,tick,index):
    """Conservative eligibility for a single ordinary 16->16 unity path.
    Polling only establishes configuration, never actual execution.
    """
    gate,last=dispatch(cap,t,tick)
    if gate!='bus0' or last is None or last>=0x80000000:
        return False
    def current(i,sub):
        when,row=cap.state['extra'].get((i,sub),(None,None))
        return row if when==t and row and row[1]==tick else ()
    stages={}
    for i in {index,0}:
        b=cap.at('bus',i)
        info=route_bus(cap,i,t,tick)
        if not info or b[2]!=16 or b[5]!=1 or info[1]!=65535 or info[0]>last:
            return False
        stages[i]=info[0]
        fx=current(i,0x801)
        if len(fx)!=9 or fx[0]!=0x508 or any(fx[2:6]):
            return False
        when,phase=cap.state['extra'].get((i,0x300),(None,()))
        if (when!=t or len(phase)<9 or phase[4]!=tick or phase[3]!=info[0] or
                phase[2] or phase[5] or phase[6] or phase[7]!=65535 or phase[8]!=65535):
            return False
    if index==0:
        return True
    b=cap.at('bus',index)
    if b[3]!=1 or stages[index]>=stages[0]:
        return False
    when,edge=cap.state['edge'].get((index,0),(None,()))
    if when!=t or len(edge)<7 or edge[1]!=0 or edge[3]!=65535 or not edge[6]:
        return False
    mask=current(index,0x900)
    return bool(len(mask)==8 and mask[0]==0x4e8 and mask[2:4]==(edge[0],0)
                and mask[4]&65535==65535 and mask[6]&65535==65535)


def extract(session, folder):
    out = Path(folder)/'sends083.csv'
    with out.with_suffix('.tmp').open('w',newline='') as f:
        writer=csv.writer(f)
        writer.writerow('ms tick input binding node generation kind lane bus edge state flags mode channels alternate_mask peak rms inverted gains first second bed_unity packed'.split())

        def observe(cap,t,i,v,node,kind):
            # The second 4dcc500 call uses mask 9aea94c (+8), not +4.
            enabled=0
            for n in range(6):
                when,fx=cap.state['filter'].get((i,n),(None,None))
                if when==t and fx and fx[0]==v[0] and fx[2]==1:
                    enabled|=1<<n
            alt=v[13]&enabled if len(v)>=14 else -1
            when,info=cap.state['extra'].get((i,0x800),(None,None))
            moments=('','')
            if when==t and info and len(info)==6 and info[:4]==(0x5e8,v[0],v[10],v[7]):
                moments=tuple(map(floats,info[4:]))
            for slot in range(v[6]):
                when,s=cap.state['send'].get((i,slot),(None,None))
                if when!=t or not s or s[0]!=v[0] or not 1<=s[3]<=16 or len(s)!=7+2*s[3]:
                    continue
                bus=cap.at('bus',s[2])
                if not bus or bus[0]!=s[2]:
                    continue
                coeffs=[floats(x) for x in s[7:]]
                if None in coeffs:
                    continue
                when,fx=cap.state['extra'].get((s[2],0x801),(None,()))
                packed=fx[5] if when==t and len(fx)==9 and fx[1]==v[10] else ''
                bed=int(s[3]==16 and unity_bed_route(cap,t,v[10],s[2]))
                writer.writerow([t,v[10],i,v[0],v[1],node[0],kind,v[3],busname(bus[1]),s[1],
                                 v[4],v[5],bus[5],bus[2],alt,floats(v[8]),floats(v[9]),
                                 (s[4]>>30)&1,json.dumps(coeffs,separators=(',',':')),*moments,bed,packed])

        analyze(session,folder,observe)
    out.with_suffix('.tmp').replace(out)


# 4dccb50, 4dccba0 and 4dccbe0. Keep hashes from historical exports readable.
EFFECTS={'88092fab':'NonEnv_Small','552eebc0':'NonEnv_Medium','0f2e68d0':'NonEnv_Large',
         'dad89c8f':'Convolution_Reverb','de1e017c':'Convolution_ER'}
DELAY={'Spatial_Reverb','Convolution_ER'}

# 43a8440, branch 279eb0 only. The weights refer to buffer offsets, not
# named physical speakers. Applying these requires a confirmed bus-0 layout.
K=0.7069999575614929
BED=((1,.5,0,K,0,K,.5,0,.5,0,.5,0,.5,0,.5,0),
     (0,.5,1,0,K,0,.5,K,0,.5,0,.5,0,.5,0,.5))


def bed_stereo(gains):
    if len(gains)!=16:
        raise ValueError('requires 16 bed lanes')
    return tuple(math.fsum(a*b for a,b in zip(side,gains)) for side in BED)


def mode1(gains, inverted=False):
    """First and last sample gains for the ordinary 256-sample ramp."""
    if not 2<=len(gains)<=32 or len(gains)%2 or not all(map(math.isfinite,gains)):
        raise ValueError('invalid coefficient vector')
    n=len(gains)//2
    sign=-1 if inverted else 1
    for current,previous in zip(gains[:n],gains[n:]):
        current*=sign
        previous*=sign
        if max(previous,current)<=1e-5:
            yield 0.,0.
        else:
            yield previous+(current-previous)/256,current


def contribution(pair,rms,moments=None):
    """Conditional on the SAME block, same stream, no saturation or other DSP.
    With only block RMS, bound the possible channel RMS over the gain ramp.
    """
    first,end=pair
    if first==end:
        return (abs(first)*rms,)*2
    if moments is None:
        lo=min(abs(first),abs(end)) if first*end>0 else 0.
        return lo*rms,max(abs(first),abs(end))*rms
    m1,m2=moments
    if not (0<=m1<=1 and 0<=m2<=m1 and m2>=m1*m1-1e-6):
        raise ValueError('invalid energy moments')
    delta=(end-first)*256/255
    prev=end-delta
    power=(prev+delta*m1)**2 + delta**2*max(0,m2-m1*m1)
    return (rms*math.sqrt(power),)*2


def estimate(r):
    """Explain exclusions. An estimate never certifies that the bus was written."""
    name=EFFECTS.get(r['bus'],r['bus'])
    if int(r['state']) in (0,3,4):
        return 'inactive',None
    if r['mode']!='1' or name in DELAY or r.get('packed') not in (None,'','0'):
        return 'special_path',None
    gains=list(mode1(json.loads(r['gains']),bool(int(r['inverted']))))
    if len(gains)>int(r['channels']):
        return 'layout_unknown',None
    if not any(a or b for a,b in gains):
        return 'coefficients_off',[(0.,0.)]*len(gains)
    alt=int(r['alternate_mask'])
    if alt<0 or (alt and name not in EFFECTS.values() and name!='Delay_Reflection'):
        return 'branch_unknown',None
    if not r['rms'] or not r['peak'] or min(float(r['rms']),float(r['peak']))<0:
        return 'meter_missing',None
    if float(r['peak'])>=1:
        return 'possible_clip',None
    moments=None
    if r.get('first') and r.get('second'):
        moments=(float(r['first']),float(r['second']))
    bounds=[contribution(pair,float(r['rms']),moments) for pair in gains]
    status='steady'
    if any(a!=b for a,b in gains):
        status='moments' if moments else 'range'
    return status,bounds


def report(folder):
    root=Path(folder)
    groups=defaultdict(Counter)
    instances=defaultdict(set)
    levels=defaultdict(list)
    with (root/'sends083.csv').open(newline='') as source,(root/'gain083.csv').open('w',newline='') as out:
        writer=csv.writer(out)
        writer.writerow('ms tick node generation kind lane input edge bus status max_lane_low max_lane_high lane_bounds max_configured_gain channel_start_end conditional_stereo_bounds'.split())
        for r in csv.DictReader(source):
            name=EFFECTS.get(r['bus'],r['bus'])
            group=(r['kind'],name.split('_')[0] if name.startswith(('RadioDjSc_','SpchDsp_')) else name)
            status,bounds=estimate(r)
            groups[group][status]+=1
            instances[group].add((r['node'],r['generation']))
            limits=['','','']
            if bounds is not None:
                limits=[max(lo for lo,_ in bounds),max(hi for _,hi in bounds),json.dumps(bounds,separators=(',',':'))]
            # Configured coefficients exist even if the input meter is on
            # a different branch. Never use this as a measured voice level.
            configured=['','']
            if r['mode']=='1' and name not in DELAY and r.get('packed') in (None,'','0'):
                pairs=list(mode1(json.loads(r['gains']),bool(int(r['inverted']))))
                configured=[max(abs(x) for pair in pairs for x in pair),json.dumps(pairs,separators=(',',':'))]
            stereo=''
            if r.get('bed_unity')=='1' and status in ('steady','moments','range'):
                # Combine correlated copies of the SAME mono input before
                # measuring power. Do not add independent lane RMS values.
                start,end=zip(*pairs)
                matrix_pairs=zip(bed_stereo(start),bed_stereo(end))
                energy=(float(r['first']),float(r['second'])) if status=='moments' else None
                stereo=json.dumps([contribution(x,float(r['rms']),energy) for x in matrix_pairs])
            if status=='steady':
                levels[group].append(limits[0])
            writer.writerow([*(r[k] for k in ('ms','tick','node','generation','kind','lane','input','edge')),
                             name,status,*limits,*configured,stereo])
    for key,stats in sorted(groups.items()):
        median=statistics.median(levels[key]) if levels[key] else None
        print(*key,len(instances[key]),stats.total(),dict(stats),'steady median',median)


if __name__=='__main__':
    if len(sys.argv) not in (2,3):
        raise SystemExit('usage: python gain083.py [capture-session] report-folder')
    if len(sys.argv)==3:
        extract(*sys.argv[1:])
    report(sys.argv[-1])
