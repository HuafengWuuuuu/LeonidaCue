"""LCAD v1 offline decoder and evidence reports. Standard Python 3.11+, Windows."""
import shutil
import argparse, collections, csv, ctypes as ct, json, math, sqlite3, struct, sys, zlib
from pathlib import Path
from broadcast import FrameLog, StemIndex

DOMAINS='core nodes layers inputs buses categories radio people subtitles banks'.split()
TYPES=['_']+'clock game radio pool node source group layer slot decoder ring bank entry input filter send bus edge category station person subtitle control extra coverage gap marker fault mixer vehicle levels tag emitter directory'.split()
EVENTS={'clock','coverage','gap','marker','fault'}
NAMES=dict(line.split(':',1) for line in """clock:gap_ms wall_us cpu_us reads errors complete missed dropped from_ms to_ms level count
game:timer loading clock_paused player car wanted positive station track position duration on started camX camY camZ line
radio:count stationToken vehicleToken driver on
pool:token count stride
node:gen kind vtable output0 output1 output2 output3
source:gen bank ord codec channels rate samples bytes sample totalLow totalHigh enabled status flags flags38 control channel paused decoder clip rawEC rawDC raw114 fmtCodec fmtChannels fmtRate fmtSamples
group:token count flags tick rawC0
layer:gen node group index clip bank ord codec channels rate samples bytes slots current next init prefill disabled enabled flag113 gain phase loop rawF4 tick groupToken
slot:gen slotGen decoder origin relative raw20 raw24 factor raw28 selected
decoder:token gen vtable family codec expected count capacity cursor raw0C
ring:decoder slot channel read write available base capacity valid
bank:token gen layout count size first last header0 header4 valid desc0 desc1 desc2 desc3
entry:bank ord token layout stream chunks count size gen
input:gen node buffer channel state flags sends cursor peak rms tick mask0 mask1 mask2
filter:gen type enabled alternate a b c d e
send:gen edge dest channels word invert ramp
bus:id hash channels edges contributors mode blocked meter enabled tick
edge:index dest flags gainIndex otherIndex simple valid
category:hash id parent baseDb dynamicDb flags resolvedDb rawB8 rawBC resolved48 resolved4C
station:token hash control raw634 raw638 raw63C raw64E raw658
person:gen player model relationship cop voice context last ambient scripted x y z heading vehicle
subtitle:gen visible category textKnown digestLo digestHi tags
extra:offset
coverage:domain round count first next complete elapsed worst
gap:domain first next count elapsed
marker:kind object before after
fault:domain reason object
mixer:inputs buses tick
vehicle:driver isDriver loudness on station tuned
levels:music master raw0 raw8 raw12 raw16 raw20
tag:gen delay duration
control:active raw1 paused raw3
emitter:current previous loudness on station tuned x y z
directory:gen layout first count""".splitlines())
NAMES={k:v.split() for k,v in NAMES.items()}
H=struct.Struct('<4sIIIQIIII')
R=struct.Struct('<QQQI')
MASK=(1<<24)-1
U32=0xffffffff
def floats(v):
    f=struct.unpack('<f',struct.pack('<I',v))[0]
    return f if math.isfinite(f) else None
def joaat(s):
    h=0
    for c in s.lower().encode():
        h=(h+c)*1025&U32
        h^=h>>6
    h=h*9&U32
    return ((h^(h>>11))*32769)&U32
BUSHASH={joaat(s):s for s in ['Speech','ScannerPos','ScannerFE','Radio','Delay_Reflection','Spatial_Reverb','Bed Channels','SFX Mix','Filtered Bandpass','Music','Base']+
         [f'{s}_{i}' for s in ['SpchDsp','RadioDjSc','RadioDSP','Radio_M','Radio_S'] for i in range(8)]}
def busname(h):return BUSHASH.get(h,f'{h:08x}')
def unpack(data,size):
    api=ct.WinDLL('cabinet',use_last_error=True)
    h=ct.c_void_p()
    if not api.CreateDecompressor(4,None,ct.byref(h)):raise ct.WinError(ct.get_last_error())
    try:
        output=ct.create_string_buffer(size)
        actual=ct.c_size_t()
        if not api.Decompress(h,data,ct.c_size_t(len(data)),output,ct.c_size_t(size),ct.byref(actual)) or actual.value!=size:
            raise ValueError('XPRESS_HUFF decode failed')
        return output.raw
    finally:api.CloseDecompressor(h)

def require(cond,msg):
    if not cond:raise ValueError(msg)
class Capture:
    def __init__(self,path):
        self.path=Path(path)
        self.meta=json.loads((self.path/'session.json').read_text(encoding='utf8'))
        self.blocks=0
        self.ledger=[]
        require(self.meta.get("format")==1,"unknown session version")
        self.warnings=[]
        self.counts=collections.Counter()
        self.state={k:{} for k in TYPES}
        self.time=0
        self.cycles=collections.defaultdict(list)
        self.unresolved=collections.Counter()
    def blocks_iter(self):
        with (self.path/'capture.lcad').open('rb') as f:
            while True:
                buf=f.read(H.size)
                if not buf:break
                if len(buf)<H.size:
                    self.warnings.append('partial header at end');break
                magic,ver,seq,flags,ms,size,n,crc,hcrc=H.unpack(buf)
                require(magic==b'LCAD' and ver==1 and flags<=3 and zlib.crc32(buf[:-4])==hcrc,'bad block header')
                require(seq==self.blocks and ms>=self.time and 0<n<=size<=128<<20,f'invalid block {seq}')
                require(seq or flags&1,'no initial checkpoint')
                data=f.read(n)
                if len(data)<n:
                    self.warnings.append(f'partial final block {seq}');break
                require(zlib.crc32(data)==crc,f'CRC mismatch in block {seq}')
                raw=unpack(data,size) if flags&2 else data
                require(len(raw)==size,'size mismatch')
                self.ledger.append((seq,ms,f.tell()-H.size-n,flags,size,n,crc))
                self.blocks+=1
                yield seq,ms,flags,raw
        if not self.meta.get('closed'):self.warnings.append('no clean shutdown')
        elif self.meta['blocks']!=self.blocks:self.warnings.append('incomplete block count')
        if self.meta.get('error'):self.warnings.append('writer error '+str(self.meta['error']))
    def events(self):
        state=self.state
        for seq,block_ms,flags,raw in self.blocks_iter():
            restoring=bool(seq and flags&1)
            if restoring:
                prior=state
                state={k:{} for k in TYPES}
            pos=0
            while pos<len(raw):
                key,ms,bits,tag=R.unpack_from(raw,pos);pos+=R.size
                typ=key>>56;obj=key>>24&U32;sub=key&MASK
                n=tag&255;mod=tag>>8
                require(0<typ<len(TYPES) and mod<len(DOMAINS) and n<=60 and bits>>n==0,'invalid row')
                name=TYPES[typ];identity=obj,sub
                records=state[name]
                if not n:
                    require(identity in records,'unmatched removal')
                    del records[identity]
                    yield ms,name,obj,sub,None
                    continue
                old=records.get(identity)
                if bits==(1<<n)-1:
                    values=struct.unpack_from(f'<{n}I',raw,pos);pos+=n*4
                else:
                    require(old is not None and n==len(old[1]),'delta without base')
                    if not bits:
                        records[identity]=(ms,old[1])
                        continue
                    x=list(old[1])
                    while bits:
                        x[(bits&-bits).bit_length()-1]=struct.unpack_from('<I',raw,pos)[0]
                        bits&=bits-1;pos+=4
                    values=tuple(x)
                if name not in EVENTS:records[identity]=(ms,values)
                if restoring:continue
                if name=='clock':
                    require(ms>=self.time,'clock reversal')
                    self.time=ms
                self.counts[name]+=1
                yield ms,name,obj,sub,values
            if restoring:
                require(prior==state,f'checkpoint divergence {seq}')
                self.state=state
            require(pos==len(raw),'invalid block end')
    def at(self,name,obj,sub=0):
        return self.state[name].get((obj,sub),(0,()))[1]

def labels(name,v):
    keys=NAMES.get(name,[])
    d=dict(zip(keys,v))
    if len(keys)<len(v):d['tail']=v[len(keys):]
    if name in ('bus','category') and 'hash' in d:d['label']=busname(d['hash'])
    for k in ('peak','rms','loudness','position','duration','gain','phase','baseDb','dynamicDb','resolvedDb','x','y','z','camX','camY','camZ','heading'):
        if k in d:d[k]=floats(d[k])
    return d
def match(args,cap,name,obj,sub,v):
    if args.kind and name!=args.kind:return False
    if args.instance is not None and not(name in ('source','layer','slot','entry','decoder','ring') and obj==args.instance):return False
    if args.resource is not None:
        e=cap.at('entry',obj,int(name=='layer' or name=='entry' and sub==1 or name=='slot'))
        if name not in ('source','entry','layer','slot') or not e or e[4]!=args.resource:return False
    if args.person is not None and not(name=='person' and obj==args.person):return False
    if args.bus is not None and not(name in ('bus','edge') and obj==args.bus or name in ('send','edge') and v and v[2 if name=='send' else 1]==args.bus):return False
    if args.category is not None and not(name=='category' and v and v[1]==args.category):return False
    return True
def topology(edges,src):
    reached=set();q=[src]
    while q:
        n=q.pop()
        if n not in reached:
            reached.add(n);q.extend(edges.get(n,()))
    reached.discard(src)
    return sorted(reached)

def archive_lookup(cap,e,source,db,cache):
    if not e or not db or len(source)>=27 and (source[23]!=11 or source[25]!=source[5] or source[26]!=source[6]):return ''
    info=cap.at('bank',e[0])
    if not info or info[0]!=e[2] or not info[9] or info[2]!=2:return ''
    d=struct.pack('<10I',info[7],info[8],info[3],info[4],info[5],info[6],*info[10:14]).hex()
    key=(d,e[1],e[4],source[6],source[5],source[7])
    if key not in cache:
        from voice_map import resolve
        cache[key]=resolve(db[0],db[1],dict(zip('dir ord stream length rate size'.split(),key)))
        cache[key].extend(('radio',x) for x in db[2].get(key,[]))
    return cache[key]
def library():
    if not Path('leonida.sqlite').exists():return None
    from survey import index,ro
    from voice_map import catalog
    db=ro('leonida.sqlite')
    import contextlib
    with contextlib.redirect_stdout(sys.stderr):speech,tracks=index(db)
    return db,catalog(db),speech,tracks

class Analysis:
    def __init__(self,db):
        self.db=db
        self.cache={}
        self.bus={}
        self.cat={}
        self.paths=set()
        self.unbound=collections.defaultdict(dict)
        self.layers={}
        self.controls=set()
        self.screens=set()
        self.instances={}
        self.connections=collections.Counter()
        self.touches=collections.Counter()
        self.tracks_seen={}
        self.observed=collections.defaultdict(set)
        self.fault_ids=collections.defaultdict(collections.Counter)
        self.stable_inputs=collections.defaultdict(set)
        self.evidence=collections.Counter()
        self.dual=set()
        self.positive=collections.defaultdict(dict)
        self.kinds=collections.Counter()
        self.directory={}
        self.emitters=set()
        self.sources={}
        self.tracks=set()
        self.live={}
        self.ring={}
        self.stats=collections.Counter()
        self.person={}
        self.fields={}
        self.faults=collections.Counter()
        self.gaps=[]
        self.distances={}
        self.levels=set()
        self.voice={}
        self.timeline=[]
        self.variants=set()
        self.pairs=[]
        self.npcByStream=collections.defaultdict(list)
        self.stems=StemIndex()
        self.stemCandidates=self.stems.streams
        self.matches={}
        self.frame_log=FrameLog()
        if db:
            for context,stream,take,voice,asset in db[0].execute('select context,stream,take,voice,id from npc_asset'):
                self.npcByStream[int(stream,16)].append((int(context,16),take,voice,asset))
            self.stems.load(db[0])
    def process(self,c,t,k,i,j,v):
        if v is None:
            self.live.pop((k,i,j),None)
            if k=='ring':self.ring.pop((i,j),None)
            return
        if k=='source' or k=='layer':
            obs=self.instances.setdefault((k,i,v[0]),[t,t,0,0,0])
            obs[1]=t
            if k=='source':
                obs[2]+=int(v[17]==1)
                self.observed['source_codec'].add(v[23] if len(v)>23 else v[3])
            elif v[15]:self.observed['layer_codec'].add(v[7])
        elif k=='fault':self.fault_ids[v[1]][v[2]]+=1
        elif k=='bank':self.observed['bank_layout'].add(v[2])
        elif k=='decoder':self.observed['decoder_family'].add(v[3])
        elif k=='gap':self.gaps.append((t,DOMAINS[i],*v[1:]))
        if k=='fault':self.faults[DOMAINS[v[0]],v[1]]+=1
        if k=='clock' and v[7]:self.gaps.append((t,'all',v[8],v[9],v[7],v[9]-v[8]))
        if k=='bus':self.bus[i]=busname(v[1])
        elif k=='node':self.kinds[v[1]]+=1
        elif k=='directory':self.directory[i,v[0],j]=v[3]
        elif k=='emitter':self.emitters.add((i,*v[:2],floats(v[2]),*v[3:6]))
        elif k=='subtitle' and v[1] and v[3]:
            self.screens.add((i,v[0],v[4]|v[5]<<32))
        elif k=='bank':
            for key,(entry,source) in list(self.unbound.get((i,v[0]),{}).items()):
                if key in self.sources and self.sources[key][:2]==list(entry[:2]):
                    self.sources[key][5]=archive_lookup(c,entry,source,self.db,self.cache)
            self.unbound.pop((i,v[0]),None)
        elif k=='station' or k=='source':
            if k=='source' and v[15]>204:candidates=()
            else:candidates=c.state['station'].items() if k=='source' else [((i,j),(t,v))]
            for (station,_),(at,st) in candidates:
                if st[2]>204:continue
                snds=c.state['source'].items() if k=='station' else [((i,j),(t,v))]
                for (node,_),(when,src) in snds:
                    if st[2]==src[15] and abs(at-when)<=200:
                        self.controls.add((station,st[1],node,src[0],st[2]))
        elif k=='category':self.cat[v[1]]=v
        elif k=='edge' and v[6]:self.paths.add((i,v[1],v[2],v[5]))
        elif k=='game':
            if v[8] not in (0,U32):
                track=f'{v[8]:08x}';dur=floats(v[10]);pos=floats(v[9])
                ref=self.db[3].get(track) if self.db else None
                ok=bool(ref and dur and abs(dur*1000-ref[1])<=2)
                self.tracks.add((track,ref[0] if ref else '',ok))
                x=self.tracks_seen.setdefault(track,[t,t,pos,pos,0,0])
                x[1]=t
                if pos is not None and x[3] is not None:
                    x[4]+=int(pos>x[3]);x[5]+=int(pos<x[3])
                x[3]=pos
                if ok and pos is not None and 0<=pos<dur:self.stats['clock_position_valid']+=1
        elif k=='marker':self.timeline.append((t,*v))
        elif k=='vehicle':self.levels.add((i,floats(v[2]),v[3],v[4],v[5]))
        elif k=='person':
            self.person[i]=v
            g=c.at('game',0)
            if g:
                a=list(map(floats,v[10:13]));b=list(map(floats,g[13:16]))
                if None not in a+b:
                    d=math.dist(a,b);lo,hi=self.distances.get(i,(d,d));self.distances[i]=min(lo,d),max(hi,d)
            if self.db and v[6] not in (0,U32) and v[6] not in self.voice:
                self.voice[v[6]]=self.db[0].execute('select count(*),count(distinct voice) from npc_asset where context=?',(f'{v[6]:08x}',)).fetchone()
        elif k=='layer':
            if v[15] and v[9]!=0:self.stats['initialized_layer_changes']+=1
        elif k=='ring':
            old=self.ring.get((i,j));slot=v[1]
            source=c.at('source',i) if not slot else c.at('layer',i)
            sl=c.at('slot',i,slot-1) if slot else ()
            if not source or slot and not sl:return
            pos=sl[3]+sl[4] if slot else source[8]
            gen=(source[0],sl[1] if sl else 0,v[0],v[7])
            self.ring[i,j]=(t,gen,pos,v[3],v[8])
            if old and old[1]==gen and old[4] and v[8] and 0<t-old[0]<=100:
                diff=2*(pos-old[2])
                if 0<diff<v[7] and (old[3]+diff)%v[7]==v[3]:
                    self.stats['layer_ring_agreement' if slot else 'source_ring_agreement']+=1
                    x=self.instances.get(('layer' if slot else 'source',i,source[0]))
                    if x:x[3]+=1
        elif k=='entry':
            if j:
                layer=c.at('layer',i)
                if layer:self.layers[i,layer[0]]=(layer[1],*v[:2],v[3],f'{v[4]:08x}',layer[7],layer[9],sorted(self.stemCandidates.get(v[4],())))
                return
            src=c.at('source',i)
            if not src:return
            bind=archive_lookup(c,v,src,self.db,self.cache)
            if v[3]==37:
                attr,reason,bind=self.stems.resolve(v,src)
                if not self.db:reason='no_library'
                identity=(i,src[0])
                prev=self.matches.get(identity)
                if prev and prev[:2]!=(attr,reason):
                    reason='identity_conflict'
                    bind=[]
                self.matches[identity]=(attr,reason,bind)
            if v[4] in self.npcByStream:
                for (ped,_),(at,p) in c.state['person'].items():
                    if t-at>200:continue
                    for ctx,take,voice,asset in self.npcByStream[v[4]]:
                        if p[6]==ctx:self.variants.add((i,src[0],ped,p[5],ctx,take,voice,asset))
            key=(i,src[0])
            if not bind and self.db and v[3]==2:self.unbound[v[0],v[2]][key]=(v,src)
            prev=self.sources.get(key,[set(),set()])
            self.sources[key]=[v[0],v[1],v[3],f'{v[4]:08x}',src[15],bind,*prev[-2:]]
        elif k in ('input','send'):
            inp=c.at('input',i)
            if not inp or inp[6]>256 or inp[4] in (0,3,4) or inp[5]&1:return
            node=inp[1];src=c.at('source',node);n=c.at('node',node)
            if not src or not n or n[0]!=src[0] or t-c.state["source"][node,0][0]>100 or inp[3]>=4 or n[3+inp[3]]!=inp[2]:return
            ref=self.sources.get((node,src[0]))
            if not ref:return
            for index in ([j] if k=='send' else range(inp[6])):
                s=c.at('send',i,index)
                if not s or s[0]!=inp[0] or s[5] or s[3]==0:continue
                bus=c.at('bus',s[2])
                if not bus or bus[6] or bus[5]!=1 or t-c.state["bus"][s[2],0][0]>200:continue
                gains=[floats(x) for x in s[7:]]
                if None in gains or min(max(gains[:s[3]]),max(gains[s[3]:]))<=1e-5:continue
                label=busname(bus[1]);ref[-2].add(label)
                self.touches[label]+=1
                if (floats(inp[9]) or 0)>0:
                    ref[-1].add(label)
                    key=node,src[0]
                    obs=self.instances.get(('source',node,src[0]))
                    if obs:obs[4]=max(obs[4],floats(inp[9]) or 0)
                    self.stable_inputs[label].add(key)
                    route='dsp' if label.startswith('SpchDsp_') else 'speech' if label=='Speech' else ''
                    if route:
                        self.positive[key][route]=(t,inp[10])
                        if len(self.positive[key])==2 and len(set(self.positive[key].values()))==1:self.dual.add(key)
        if k=='extra' and j==0xa00 and len(v)==8 and v[0]==0x188:
            self.pairs.append((t,i,*v[1:6],floats(v[6]),floats(v[7])))
        if k=='edge' and v[6]:
            bus=c.at('bus',i);dest=c.at('bus',v[1])
            if bus and dest:
                matrix=[floats(x) for x in v[7:]] if v[5] else []
                mode='unknown' if not matrix or None in matrix else 'nonzero' if any(matrix) else 'zero'
                self.connections[busname(bus[1]),busname(dest[1]),mode]+=1
        if k in ('extra','slot','layer','category','source','station','levels'):
            last=self.live.get((k,i,j))
            if last:
                for q,(a,b) in enumerate(zip(last,v)):
                    if a!=b:self.fields[k,q]=self.fields.get((k,q),0)+1
            self.live[k,i,j]=v
    def write(self,path,full=False):
        def table(name,cols,rows):
            with (path/(name+'.csv')).open('w',newline='',encoding='utf-8-sig') as f:
                w=csv.writer(f);w.writerow(cols.split());w.writerows(rows)
        def stem_rows():
            for (i,g),(attr,reason,bind) in sorted(self.matches.items()):
                ref=bind[0] if bind else ('','')
                yield (i,g,f'{attr[0]:08x}',*attr[1:],len(self.stemCandidates.get(attr[0],())),
                       reason,*ref,self.stems.category.get(ref,''),int(ref in self.stems.special))
        table('exact_stems','node generation stream samples rate channels stream_candidates decision kind asset category special',stem_rows())
        if full:self.frame_log.write(table)
        table('dialogue_pairs','ms slot conversation line state speaker listener speaker_distance listener_distance',self.pairs)
        table('sources','node generation bank ordinal layout stream control matches_or_candidates observed_sends positive_input',
              ((i,g,*r[:-2],sorted(r[-2]),sorted(r[-1])) for (i,g),r in self.sources.items()))
        table('gaps','ms domain first_or_from next_or_to count elapsed_ms',self.gaps)
        table('faults','domain reason count',((*k,n) for k,n in self.faults.items()))
        table('instances','type object generation first_ms last_change_ms paused_changes ring_agreements peak_input_rms',
              ((*key,*v) for key,v in self.instances.items()))
        table('track_clock','track first_ms last_ms first_position last_position advances backwards',
              ((key,*v) for key,v in self.tracks_seen.items()))
        table('edge_changes','origin destination matrix changes',((*k,v) for k,v in self.connections.items()))
        table('route_inputs','route checks instances_with_input',((k,n,len(self.stable_inputs[k]))for k,n in self.touches.items()))
        table('fault_objects','code distinct_objects common_ids',((k,len(v),v.most_common(12))for k,v in self.fault_ids.items()))
        table('tracks','native_track subtitle_asset duration_match',sorted(self.tracks))
        table('categories','id name parent last_base_db last_dynamic_db last_resolved_db flags',
              ((i,busname(v[0]),v[2],floats(v[3]),floats(v[4]),floats(v[6]),v[5]) for i,v in self.cat.items()))
        table('people','person model cop_flag voice_token last_context camera_distance_min camera_distance_max',
             ((i,v[2],v[4],v[5],v[6],*self.distances.get(i,('','')))for i,v in self.person.items()))
        table('contexts','context candidate_resources distinct_voices',((f'{i:08x}',*v)for i,v in self.voice.items()))
        table('volume','vehicle loudness on station tuned',self.levels)
        table('markers','ms kind object before after',self.timeline)
        table('changed_fields','type column changes',((k,j,n) for (k,j),n in self.fields.items()))
        table('edges','src dest flags simple_matrix',sorted(self.paths))
        with (path/'mix.dot').open('w') as f:
            print('digraph observed {',file=f)
            for i,b in self.bus.items():print(f'n{i} [label="{i} {b}"]',file=f)
            for i,j in set((a,b) for a,b,_,_ in self.paths):print(f'n{i} -> n{j}',file=f)
            print('}',file=f)
        table('variation_candidates','node generation person voice_token context take voice asset',sorted(self.variants,key=str))
        table('emitters','vehicle current previous loudness on station tuned',sorted(self.emitters,key=str))
        table('layers','instance generation node bank ordinal layout stream codec rate stream_candidates',
              ((*key,*r) for key,r in self.layers.items()))
        table('dual_input','node generation',sorted(self.dual))
        table('station_links','station hash node generation control',sorted(self.controls))
        with (path/'categories.dot').open('w') as f:
            print('digraph categories {',file=f)
            for i,v in self.cat.items():
                print(f'n{i} [label="{i} {busname(v[0])}"]',file=f)
                if v[2]!=65535:print(f'n{v[2]} -> n{i}',file=f)
            print('}',file=f)
        edges=collections.defaultdict(set)
        for a,b,_,_ in self.paths:edges[a].add(b)
        table('reachability','bus label reachable_over_session',
              ((i,name,[self.bus.get(k,k) for k in topology(edges,i)])for i,name in self.bus.items()))
        # A text digest can only nominate a duplicate for review. Do not identify sound by text.
        by_digest=collections.defaultdict(list)
        if self.db and self.screens:
            candidates={pair for r in self.sources.values() if isinstance(r[5],list) for pair in r[5]}
            for kind,asset in candidates:
                for a,b,text in self.db[0].execute('select a,b,text from cue where kind=? and id=?',(kind,asset)):
                    h=14695981039346656037
                    for byte in text.replace('\r','').encode():h=((h^byte)*1099511628211)&0xffffffffffffffff
                    by_digest[h].append((kind,asset,a,b))
        table('native','handle generation digest possible_same_text',
              ((h,g,f'{d:016x}',by_digest.get(d,[])) for h,g,d in self.screens))
        routing=collections.Counter()
        for r in self.sources.values():
            labels=r[-2];dsp=any(n.startswith('SpchDsp_')for n in labels)
            routing['dual' if dsp and 'Speech'in labels else 'dsp' if dsp else 'speech' if 'Speech'in labels else 'other']+=1
        for key,r in self.sources.items():
            if not isinstance(r[5],list):continue
            kinds=sorted(set(row[0] for row in r[5]))
            if not kinds:continue
            routes=r[-1];dsp=any(n.startswith('SpchDsp_') for n in routes)
            suffix='dual_same_tick' if key in self.dual else 'both_separate' if dsp and 'Speech' in routes else 'dsp' if dsp else 'speech' if 'Speech' in routes else 'other_or_missing'
            self.evidence['+'.join(kinds)+'/'+suffix]+=1
        exact=dict(catalog_keys=len(self.stems.keys),ambiguous_keys=sum(len(x)>1 for x in self.stems.keys.values()),
                   special_assets=len(self.stems.special),decisions=collections.Counter(r[1] for r in self.matches.values()))
        return dict(exact_stems=exact,observed_values={k:sorted(v) for k,v in self.observed.items()},matched_input_evidence=self.evidence,
                    simultaneous_positive_dual_inputs=len(self.dual),node_changes=self.kinds,layer_instances_with_keys=len(self.layers),station_control_candidates=len(self.controls),
                    directory_streams_seen=sum(self.directory.values()),final_audibility='unknown',
                    sources_with_catalog_rows=sum(isinstance(r[5],list) and bool(r[5]) for r in self.sources.values()),
                    observed_sources=len(self.sources),observed_tracks=len(self.tracks),persons=len(self.person),categories=len(self.cat),
                    buses=len(self.bus),route_candidates=routing,observations=self.stats,catalog=bool(self.db))

def main(argv=None):
    parser=argparse.ArgumentParser()
    parser.add_argument('action',choices=['inspect','verify','replay','analyze','export'])
    parser.add_argument('session',type=Path)
    for opt in ['instance','resource','person','bus','category','start','end','at']:
        parser.add_argument('--'+opt,type=lambda x:int(x,0))
    parser.add_argument('--kind',choices=TYPES[1:])
    parser.add_argument('--no-library',action='store_true')
    parser.add_argument('--out',type=Path)
    args=parser.parse_args(argv)
    c=Capture(args.session);out=args.out or args.session/'analysis'
    audit=Analysis(None if args.no_library else library()) if args.action in ('analyze','export') else None
    db=None
    samples=[];pauses=[];last_complete={}
    coverage=collections.defaultdict(collections.Counter)
    if audit or args.action=='export':out.mkdir(parents=True,exist_ok=True)
    if args.action=='export':
        db=sqlite3.connect(out/'events.sqlite')
        db.execute('create table if not exists events(ms integer,kind text,object integer,sub integer,fields text)')
        db.execute('delete from events')
    totals=collections.Counter();worst=collections.Counter();reasons=collections.Counter()
    if args.at is not None and args.action!='replay':parser.error('--at requires replay')
    full=audit is not None and all(getattr(args,n) is None for n in ('kind','instance','resource','person','bus','category','start','end','at'))
    prev_tick=None
    for t,k,i,j,v in c.events():
        if full and k=='clock':
            if prev_tick is not None:audit.frame_log.record(c,prev_tick)
            prev_tick=t
        if args.at is not None:
            if t>args.at:break
            continue
        if k=='coverage':
            cv=coverage[DOMAINS[i]]
            cv.update(rounds=v[5],partial=int(not v[5]),visited=max(0,v[4]-v[3]))
            cv['max_table_size']=max(cv['max_table_size'],v[2])
            worst[DOMAINS[i]]=max(worst[DOMAINS[i]],v[-1])
        if k=='fault':reasons[str(v[1])]+=1
        if k=='clock':
            samples.append(v[1])
            if v[0]:pauses.append(v[0])
            if db and totals['ticks']%100==0 and shutil.disk_usage(out).free<5<<30:
                db.rollback();db.close();raise ValueError('export aborted to keep 5 GiB free')
            for d,name in enumerate(DOMAINS):
                if v[5]&(1<<d):
                    item=coverage[name]
                    item['completions']+=1
                    item['longest_ms']=max(item['longest_ms'],t-last_complete.get(name,0))
                    last_complete[name]=t
            totals.update(ticks=1,cpu_us=v[2],wall_us=v[1],miss=v[6],drops=v[7])
            totals['max_us']=max(totals['max_us'],v[1]);totals['gap_ms']=max(totals['gap_ms'],v[0])
        if k=='ring' and v:
            dec=c.at('decoder',i,v[1])
            if not dec or dec[0]!=v[0]:c.unresolved['decoder']+=1
        if k=='slot' and v:
            parent=c.at('layer',i)
            if not parent or parent[0]!=v[0]:c.unresolved['parent']+=1
        if k=='directory' and v:
            bank=c.at('bank',i)
            if not bank or bank[1]!=v[0] or v[2]!=j or v[3]!=len(v)-4 or j+v[3]>bank[3]:c.unresolved['bank']+=1
        if k=='edge' and v and not v[6]:c.unresolved['bus']+=1
        if args.action in ('inspect','verify'):continue
        if args.end is not None and t>args.end:break
        if audit:
            if (args.start is None or t>=args.start) and match(args,c,k,i,j,v):audit.process(c,t,k,i,j,v)
            if not db:continue
        if args.start is not None and t<args.start or not match(args,c,k,i,j,v):continue
        fields=labels(k,v) if v else None
        if db:
            db.execute('insert into events values(?,?,?,?,?)',(t,k,i,j,json.dumps(fields,separators=(',',':'))))
        else:print(json.dumps([t,k,i,j,fields],separators=(',',':')))
    if args.at is not None:
        for k,objects in c.state.items():
            for (i,j),(t,v) in sorted(objects.items()):
                if match(args,c,k,i,j,v):print(json.dumps([t,k,i,j,labels(k,v)],separators=(',',':')))
    if args.action=='verify' or audit and args.end is None:
        if totals['drops'] or totals['miss']:c.warnings.append('capture lost data; see clock rows')
        if c.meta.get('closed') and totals['drops']!=c.meta['dropped_ticks']:c.warnings.append('tail drops or ledger mismatch')
        if c.meta.get('closed') and totals['miss']!=c.meta['skipped_rows']:c.warnings.append('row count mismatch')
        if c.meta.get('closed') and c.meta['bytes']!=(args.session/'capture.lcad').stat().st_size:c.warnings.append('byte count mismatch')
        try:
            with (args.session/'capture.index').open() as index:
                reader=csv.reader(index);next(reader,None)
                if [tuple(map(int,row)) for row in reader]!=c.ledger:c.warnings.append('index disagrees with blocks')
        except (ValueError,OSError):c.warnings.append('unreadable index')
    for name in DOMAINS:
        coverage[name]['tail_ms']=c.time-last_complete.get(name,0)
    for values,key in [(samples,'cost_us'),(pauses,'interval_ms')]:
        if values:
            values.sort()
            totals['median_'+key]=values[len(values)//2]
            totals['p95_'+key]=values[math.ceil(len(values)*.95)-1]
    totals['over_8ms']=sum(v>8000 for v in samples)
    totals['over_16ms']=sum(v>16000 for v in samples)
    totals['raw_bytes']=sum(b[4] for b in c.ledger)
    totals['stored_bytes']=sum(H.size+b[5] for b in c.ledger)
    if args.end is None and args.at is None:
        try:
            with (args.session/'performance.csv').open() as f:
                for row in csv.DictReader(f):
                    totals['writer_cpu_us']+=int(row['writer_cpu_us'])
                    for key in ['private_bytes','working_set','peak_working_set','queue','level']:
                        totals['max_'+key]=max(totals['max_'+key],int(row[key]))
        except (TypeError,KeyError,ValueError,OSError):c.warnings.append('missing or partial performance data')
    if c.time:
        totals['avg_callback_hz']=round(1000*len(pauses)/c.time,2)
        totals['diagnostic_cores']=round((totals['cpu_us']+totals['writer_cpu_us'])/(1000*c.time),4)
    report=dict(session=c.meta,coverage=coverage,blocks=c.blocks,duration_ms=c.time,changes=c.counts,perf=totals,worst_sweep_ms=worst,
                missing_refs=c.unresolved,faults=reasons,warnings=c.warnings)
    if full and prev_tick is not None:audit.frame_log.record(c,prev_tick)
    if audit:report.update(audit.write(out,full))
    if full and audit.db:
        from broadcast_filter import classify
        report['selection']=classify(out,audit.db[3])
    if db:db.commit();db.close()
    text=json.dumps(report,ensure_ascii=False,indent=2)
    if audit or db:
        (out/'report.json').write_text(text,encoding='utf8')
        (out/'report.md').write_text('# Leonida Cue 0.7.3 offline analysis of 0.7.2\n\nObserved routing only. Final audibility is unverified. Graph combines observations over time.\n\n~~~json\n'+text+'\n~~~\n',encoding='utf8')
    if args.action!='replay':print(text)
    return int(bool((args.action=='verify' or args.action=='analyze' and args.end is None) and (c.warnings or not c.blocks or c.unresolved)))
if __name__=='__main__':
    try:sys.exit(main())
    except (ValueError,struct.error,OSError) as e:sys.exit(str(e))
