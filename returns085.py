"""Receiver route measurements from a single input sweep. No audio samples."""
import csv
from collections import defaultdict
import sys
from pathlib import Path
from capture import Capture,busname,floats

def extract(session,dest):
    c=Capture(session)
    dirty=set()
    with dest.open('w', newline='') as f:
        out=csv.writer(f)
        out.writerow('ms tick input node ctrl lane stage rms gain output'.split())
        def flush():
            for i in dirty:
                t,m=c.state['input'].get((i,0),(0,()))
                if not m or not m[6] or m[4]!=1 or m[6]>256:continue
                _,node,buf,ch,_,_,n,_,_,rms,tick=m[:11]
                rms=floats(rms)
                if rms is None or rms<0:continue
                for k in range(n):
                    tf,s=c.state['send'].get((i,k),(0,()))
                    if not s or tf!=t or s[0]!=m[0] or s[5] or not 1<=s[3]<=16:continue
                    b=c.at('bus',s[2])
                    if not b or b[5]!=1:continue
                    name=busname(b[1])
                    if name.startswith('RadioDjSc_'):
                        src=c.at('source',node)
                        if not src:continue
                        stage,ctrl='source',src[15]
                    elif name=='SFX Mix':
                        th,h=c.state['extra'].get((i,0x500),(0,()))
                        tl,l=c.state['extra'].get((i,0x600),(0,()))
                        if (th!=t or tl!=t or not l or not h or h[1:4]!=(m[0],1,buf) or h[4]&2 or
                            l[1]!=m[0] or l[5]!=15360 or not l[3]):continue
                        up=c.at('bus',l[2])
                        if not up:continue
                        name=busname(up[1])
                        if not name.startswith(('Radio_M_','Radio_S_')):continue
                        stage,ctrl=name[6],-1
                    else:continue
                    gains=[floats(x) for x in s[7:]]
                    if not gains or None in gains:continue
                    gain=max(gains)
                    out.writerow([t,tick,i,node,ctrl,name[-1],stage,rms,gain,rms*max(gain,0)])
            dirty.clear()
        for t,k,i,j,v in c.events():
            if k=='input' and v:dirty.add(i)
            elif k=='clock' and dirty:flush()
        flush()
        print(c.blocks,c.warnings)
def compare(path):
    signals=defaultdict(dict)
    with path.open() as f:
        for row in csv.DictReader(f):
            scene=signals[int(row['ms']),int(row['tick'])]
            tag=(row['lane'],row['ctrl'])
            scene[tag]=max(scene.get(tag,0),float(row['output']))
    for db in [-35,-31,-15]:
        low=10**(db/20)
        before=after=missing=0
        for (ms,tick),scene in signals.items():
            lanes={k for k,ctrl in scene if ctrl!='-1' and scene[k,ctrl]>=low}
            before+=len(lanes)
            after+=sum(scene.get((k,'-1'),0)>=low for k in lanes)
            missing+=sum((k,'-1') not in scene for k in lanes)
        print(db,'source lanes',before,'both',after,'without measured return',missing)
    for (ms,tick),scene in signals.items():
        if 367400<=ms<=367500:
            print(ms,[(ctrl,round(a,5),round(scene.get((lane,'-1'),-1),5))
                       for (lane,ctrl),a in sorted(scene.items()) if ctrl!='-1'])
if __name__=='__main__':
    if len(sys.argv)==3:extract(Path(sys.argv[1]),Path(sys.argv[2]))
    compare(Path(sys.argv[-1]))
