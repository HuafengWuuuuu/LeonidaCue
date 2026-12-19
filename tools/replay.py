"""Exercise the subtitle matcher on an existing LCAD file. No rendering or synthetic playback."""
import lc_paths as lc
from pathlib import Path
from capture import Capture
from survey import single
from broadcast import radio_frame
import csv,sys,collections,struct

def main(path):
    root=Path(sys.argv[2]) if len(sys.argv)>2 else path/'analysis-073'
    def rows(name):
        with (root/(name+'.csv')).open(encoding='utf-8-sig') as f:yield from csv.DictReader(f)
    sources={(int(r['node']),int(r['generation'])):r for r in rows('source_selection') if r['asset'] and r['kind'] in ('music','npc','police','radio')}
    dirs={}
    for key,r in sources.items():
        if r['layout']!='2':continue
        bank=int(r['asset'].split('_')[1],16)
        for (d,i,h,n,rate,z),_ in single(bank):
            if h==int(r['stream'],16):dirs[key]=d
    counts=collections.Counter()
    c=Capture(path)
    with open(root/'replay_session.txt' if len(sys.argv)>2 else lc.BUILD / 'replay.txt','w') as out:
        def snapshots():
            prev=None
            for now,name,j,sub,v in c.events():
                if name!='clock':continue
                t=prev;prev=now
                if t is None:continue
                for (j,sub),(at,e) in c.state['entry'].items():
                    if at==t and not sub and (j,e[8]) in sources:yield t,j,e
        for t,j,v in snapshots():
            src=c.state['source'].get((j,0))
            if not src or src[0]!=t:continue
            s=src[1]
            if s[0]!=v[8] or s[17]:continue
            game=c.state['game'].get((0,0))
            if not game or game[1][1] or game[1][2]==1 or not game[1][3]:continue
            r=radio_frame(c.state,t)
            station,track,control,pos=(r[2],r[3],r[4],r[-2]) if r[0]=='player_on' else (0,0,65535,0)
            pos=struct.unpack('<f',struct.pack('<I',pos))[0]
            pos=int(pos*1000) if 0<=pos<86400 else 4294967295
            if v[3]==37 and not s[18]:continue
            if v[3]==2:
                dec=c.state['decoder'].get((j,0))
                ring=c.state['ring'].get((j,0))
                if not dec or not ring or dec[0]!=t or ring[0]!=t:continue
                if not (s[11]==1 and s[13]&3==2 and s[12]!=4294967295 and s[14]&3!=3):continue
                if (j,v[8]) not in dirs:continue
                cap,head=dec[1][7],ring[1][3]
            elif v[3]==37:cap=head=0
            else:continue
            counts[v[3]]+=1
            print(t,j,v[8],dirs.get((j,v[8]),'0'*80),v[1],v[4],s[6],s[5],s[7],s[4],s[8],s[9]+(s[10]<<32),cap,head,s[15],station,track,control,pos,v[3],file=out)
    print(counts,c.warnings)
if __name__=='__main__':main(Path(sys.argv[1]))
