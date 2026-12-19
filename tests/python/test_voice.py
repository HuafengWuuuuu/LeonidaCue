"""Same C++ scanner and JSON logger as the ASI. Synthetic runtime, original ADAT fields."""
import lc_paths as lc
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
    original={a:bytes(x) for a,x in mem.items()}
    v(0,'Q',0)
    frame(100,0,0)
    v(0,'Q',0x60000)
    v(0xd0,'Q',0)
    frame(130,0,0)
    v(0xd0,'Q',0x70000)
    v(0,'Q',0x62000)
    frame(160,0,0)
    v(0,'Q',0x60000)
    dec(0,'Q',base+0xdead)
    frame(190,0,0)
    dec(0x1c,'I',11520)
    dec(0x44,'IQ',1,0x61000)
    mem[0x71000]=bytearray(mem[0x71000])
    for ms,code,vt in [(220,5,0x65f4fc0),(280,2,0x65f4f30)]:
        dec(0,'QI',base+vt,code)
        mem[0x71000][28]=code
        frame(ms,0,0)
        frame(ms+30,960,1920)
    mem[0x71000][28]=11
    frame(340,0,0)
    dec(0,'QI',base+0x65f4730,11)
    mem[0x90000]=bytearray(mem[0x90000])
    mem[0x90000][6]=0x25
    frame(370,0,0)
    mem[base+0x9aeb630+0xaa8][0]=42
    frame(2200,0,0)
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run([str((lc.BUILD / 'test_voice.exe').resolve())],cwd=tmp,input=payload,check=True)
        events=[json.loads(x) for x in Path(tmp,'leonida-voices.log').read_text().splitlines()]
    from read_survey import combine
    totals=combine(events)
    assert totals['legacy']==dict(nullDecoder=1,nullClip=1,readFailed=1,differentTable=6,match11=1),totals
    assert totals['leaves']==dict(nullDecoder=1,nullClip=1,decoderRead=1,otherDecoder=1,
                                   accepted=4,codecMismatch=1,stemNeedsBinding=1),totals
    assert totals['types']['42']==1
    assert [e['codec'] for e in events if e.get('state')=='consume']==[5,2]
    mem.update({a:bytearray(x) for a,x in original.items()})
    payload.clear()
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
        subprocess.run([str((lc.BUILD / 'test_voice.exe').resolve())],cwd=tmp,input=payload,check=True)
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
    node(8,'H',7)
    node(0x34,'H',0xffff)
    node(0x37,'B',255)
    obj(base+0xa924088,8)(0,'Q',0x120000)
    mixer=obj(0x120000,0x1550)
    mixer(0x14,'IQ',3,0x130000)
    mixer(0x28,'Q',0x140000)
    mixer(0x1540,'B',1)
    inp=obj(0x140000,0x600)
    obj(base+0x9aea944,12)(0,'III',1,0,0)
    inp(0x14,'BB',4,1)
    inp(0xa8,'5f',.25,0.,0.,0.,0.)
    inp(0x5b0,'I',1)
    inp(0x5f4,'IHH',7,0,0)
    inp(0x230,'II',2,2)
    inp(0x240,'Q',0x150000)
    sends=obj(0x150000,288)
    for j,(slot,name) in enumerate(((0xaa36930,0xa610d2d8),(0xaa36934,0x09bbf7c4)),1):
        obj(base+slot,2)(0,'H',j)
        bus=obj(0x130000+0x820*j,0x820)
        bus(0x7d0,'IIII',1,j,0,2)
        bus(0x810,'I',name)
        bus(0x7f8,'I',1)
        bus(0x806,'B',1)
        bus(0x80c,'B',1)
        bus(0x90,'f',.25)
        bus(0x2d0,'f',.75)
        obj(base+0x9ac81c0+j*32+24,4)(0,'I',0x80000000|(j<<16))
        offset=(j-1)*144
        sends(offset,'f',.125 if j==1 else 0.)
        sends(offset+64,'f',.0625 if j==1 else 0.)
        sends(offset+128,'H',j)
    bus(0x7cc,'I',1)
    bus(0x4e8,'H',23)
    obj(base+0x9ac81c0+23*32+20,12)(0,'HHI',3,65535,2|(1<<16))
    obj(base+0x9ab81c0+3*64,64)(0,'f',.375)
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
    # Qualify one new history block only after the same voice is observed twice.
    inp(0x5e0,'QI',0x160000,4352)
    ring_history=obj(0x160000,9216)
    ring_history(4352*2,'256h',*([16384,-16384]*128))
    node(0x40,'Q',3840)
    node(0xac,'I',3560)
    frame(360,0,6080)
    inp(0x5e8,'I',0)
    node(0x40,'Q',4800)
    node(0xac,'I',4520)
    frame(420,0,8000)
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run([str((lc.BUILD / 'test_voice.exe').resolve())],cwd=tmp,input=payload,check=True)
        events=[json.loads(x) for x in Path(tmp,'leonida-voices.log').read_text().splitlines()]
    obs=[e for e in events if 'voice' in e]
    assert [e['state'] for e in obs]==['no_decoder','start','idle','read','unconfirmed','inactive','start','discontinuity','read','read'],events
    assert obs[3]['gain'] is None and resolve(db,cat,obs[3])==expected
    edge,=[e for e in events if 'edge' in e]
    assert (edge['srcHash'],edge['dstHash'],edge['coeffMax'])==('09bbf7c4','a610d2d8',.375)
    sends,before,after=[e['sends'] for e in events if 'mix' in e]
    assert before[0]['inputRms']==-1
    assert abs(after[0]['inputRms']-.5)<.0001
    assert after[0]['busRms']==.25
    assert [x['name'] for x in sends]==['ScannerPos','Speech'],sends
    assert sends[0]['filters']==[[0,1,4,.25,0,0,0,0]]
    assert sends[0]['target']==.125 and sends[0]['prior']==.0625
    assert sends[1]['busPeak']==.75 and sends[1]['busRms']==.25 and sends[1]['target']==0
    from mix_report import classify,direct
    # Same ramp, a quiet input, a very loud unrelated bus, and conflicting routes.
    assert classify(sends)=='ScannerPos'
    assert direct(sends[0]) is None
    assert sends[0]['ramping'] and not sends[1]['ramping']
    a=dict(sends[0],prior=.125,inputRms=.5,ramping=0)
    assert direct(dict(a,ramping=1)) is None
    b=dict(sends[1],inputRms=.125,busRms=1.)
    assert direct(a)==.0625 and direct(b)==0
    assert direct(dict(a,inputRms=0))==0
    assert direct(dict(a,alternate=1)) is None
    assert direct(dict(a,blocked=1)) is None
    assert classify([dict(a,name='ScannerFE')])=='ScannerFE'
    assert classify([a,dict(b,target=.2,prior=.2)])=='ambiguous'
    assert classify([dict(a,name='Speech')])=='Speech'
    assert classify([dict(a,name='Radio')])=='Radio'
    assert classify([dict(a,name='unknown')])=='ambiguous'
    assert classify([dict(a,blocked=1)])=='no_direct_route'
    print('PASS both nodes and simultaneous bus sends',rate,expected)

if __name__=='__main__':
    db=sqlite3.connect(lc.DB.as_uri() + '?mode=ro',uri=True)
    for sql in ('select off,asset from police_asset limit 1',
                'select off,id from npc_asset where off not in (select off from police_asset) limit 1',
                'select off,id from npc_asset join police_asset using(off,id) limit 1'):
        off,asset=db.execute(sql).fetchone()
        b=int(asset.split('_')[1],16)
        i=next(x[0] for x in streams(b) if x[2][0]==off)
        fixture(db,b,i)
