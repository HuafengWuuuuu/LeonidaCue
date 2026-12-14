"""Same C++ scanner and JSON logger as the ASI. Synthetic runtime, original ADAT fields."""
from voice_map import *
from pathlib import Path
import json
import tempfile
import subprocess

def fixture(db,b,i):
    _,stream,(off,size),fmt=next(x for x in streams(b) if x[0]==i)
    rate=struct.unpack_from('<H',m,fmt+8)[0]
    base=0x140000000
    mem={}
    def obj(a,n):
        mem[a]=bytearray(n)
        def put(off,kind,*values):
            struct.pack_into('<'+kind,mem[a],off,*values)
        return put
    obj(base+0x9af29f8,16)(0,'QII',0x10000,1,512)
    obj(base+0x9aeb630,256)(0,'B',1)
    obj(base+0x9aeb630+0xaa8,2048)(0,'B',1)
    obj(base+0xa9246e8,8)(0,'Q',0x20000)
    node=obj(0x10000,512)
    node(0,'Q',base+0x65f4ad0)
    node(0x108,'IIQ',12,1,0x10118)
    node(0x118,'Q',0x30000)
    group=obj(0x30000,0x1b0)
    group(0,'Q',1234)
    group(0xc4,'IQ',1,0x40000)
    group(0x1a7,'B',64)
    obj(0x40000,8)(0,'Q',0x50000)
    v=obj(0x50000,0x118)
    v(0,'Q',0x60000)
    v(0xc2,'BB',1,0)
    v(0xc7,'BB',1,1)
    v(0xd0,'Q',0x70000)
    v(0x113,'B',1)
    v(0x26,'H',rate)
    dec=obj(0x60000,0x140)
    dec(0,'QI',base+0x65f4730,11)
    dec(0x10c,'I',11520)
    dec(0x134,'IQ',1,0x61000)
    ring=obj(0x61000,16)
    c=obj(0x70000,0x60)
    c(0x30,'Q',0x71000)
    c(0x50,'HH',0,i)
    c(0x5c,'I',size)
    mem[0x71000]=m[fmt:fmt+32]
    bank=obj(0x20000,0xb8)
    bank(8,'Q',0x80000)
    obj(0x80000,0x48)(0x30,'QQQ',0x90000,0,0x90010)
    mem[0x90000]=m[b:b+u(m,b+12)]
    payload=bytearray()
    def frame(ms,sample,head,gain=1,prefill=0,tick=None,queued=1024):
        node(0x1ec,'I',ms if tick is None else tick)
        v(0x18,'II',120,sample)
        v(0xa8,'f',gain)
        v(0xc9,'B',prefill)
        ring(0,'IIII',head,(head+queued)%11520,queued,0)
        for a,data in mem.items():
            payload.extend(struct.pack('<QI',a,len(data))+data)
        payload.extend(struct.pack('<QI',0,ms))
    frame(100,0,11000,prefill=1)
    frame(130,0,11000,prefill=1,queued=4096)
    frame(160,0,11000)
    frame(190,0,11000,queued=6144)
    frame(220,960,1400)
    frame(250,1920,1400)
    frame(280,2880,3320,gain=0)
    frame(310,3840,5240)
    frame(340,4800,7160,tick=310)
    frame(370,0,0)
    frame(400,960,1920)
    group(0x1a7,'B',0)
    frame(430,1920,3840)
    v(0xc3,'B',1)
    frame(460,2880,5760)
    v(0xc3,'B',0)
    group(0x1a7,'B',64)
    frame(490,3840,7680)
    c(0x52,'H',0xffff)
    frame(520,4800,9600)
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run([str(Path('build/test_voice.exe').resolve())],cwd=tmp,input=payload,check=True)
        log=Path(tmp,'leonida-voices.log').read_text().splitlines()
    events=[json.loads(line) for line in log]
    obs=[e for e in events if 'voice' in e]
    assert [e['state'] for e in obs]==['prefill','start','idle','consume','unconfirmed','muted','start','idle','reset','consume','inactive','start'],events
    assert len([e for e in events if 'lost' in e])==2
    assert obs[-1]['voice']!=obs[0]['voice']
    cat={directory(b):[b]}
    expected=[(k,x) for k,_,x,_ in rows(db,off)]
    e=obs[3]
    assert e['sample']==1080 and e['rate']==rate and e['stream']==stream
    assert resolve(db,cat,e)==expected and expected
    for k in ['stream','size','rate','length','ord']:
        assert not resolve(db,cat,dict(e,**{k:e[k]+1}))
    assert not resolve(db,{directory(b):[b,b]},e)
    # Same directory and decoder under a type 0 standalone source.
    payload.clear()
    obj(base+0x9aeb630+0xaa8,2048)(0,'B',0)
    node=obj(0x10000,512)
    node(0,'Q',base+0x65f4e20)
    node(0x68,'HH',0,i)
    node(0x70,'QH',0x71000,1)
    node(0xbc,'H',rate)
    node(0xc0,'I',1)
    node(0xd8,'III',u(m,fmt),u(m,fmt),size)
    node(0x117,'B',2)
    frame(100,0,0)
    node(0x60,'Q',0x60000)
    frame(130,0,0)
    frame(160,0,0,queued=4096)
    node(0x40,'Q',960)
    node(0xac,'I',960)
    frame(190,0,1920)
    node(0x40,'Q',1920)
    node(0xac,'I',1920)
    frame(220,0,2240)
    node(0xd0,'I',0xffffffff)
    frame(250,0,2240)
    node(0xd0,'I',1)
    frame(280,0,2240)
    node(0x40,'Q',2880)
    node(0xac,'I',2600)
    frame(310,0,4160)
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run([str(Path('build/test_voice.exe').resolve())],cwd=tmp,input=payload,check=True)
        events=[json.loads(x) for x in Path(tmp,'leonida-voices.log').read_text().splitlines()]
    obs=[e for e in events if 'voice' in e]
    assert [e['state'] for e in obs]==['no_decoder','start','idle','read','unconfirmed','inactive','start','discontinuity'],events
    assert obs[3]['gain'] is None and resolve(db,cat,obs[3])==expected
    print('PASS both node types',rate,expected)

if __name__=='__main__':
    db=sqlite3.connect('file:leonida.sqlite?mode=ro',uri=True)
    for sql in ('select off,asset from police_asset limit 1',
                'select off,id from npc_asset where off not in (select off from police_asset) limit 1',
                'select off,id from npc_asset join police_asset using(off,id) limit 1'):
        off,asset=db.execute(sql).fetchone()
        b=int(asset.split('_')[1],16)
        i=next(x[0] for x in streams(b) if x[2][0]==off)
        fixture(db,b,i)
