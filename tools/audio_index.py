"""Local 1.0.2.1 audio evidence. Only references to known audio anchors are exported.
Function bounds use PE runtime function ranges. Missing ranges, indirect dispatch and
jump tables mean the graph is a lower bound, never proof that a path is absent.
"""
import lc_paths as lc
from pathlib import Path
import bisect, collections, csv, hashlib, mmap, re, struct, sys
if (lc.BUILD / 'emulator').is_dir():
    sys.path.insert(0, str(lc.BUILD / 'emulator'))
from capstone import Cs, CS_ARCH_X86, CS_MODE_64

GAME = lc.GAME_EXE
SHA = 'e95020b2fa4a721db3df59fdecf75621730ac559d8835252f6c3b658d5a08993'
FUNCTIONS = {
    0x1dff060:'station list setup',0x1984310:'enumerate station list',
    0x1984410:'initialize station descriptor',0x1984660:'clear station owner',
    0x11b1900:'program class 2 initialization',0x2459cc0:'program voice override or station fallback',
    0x2459d50:'program context choice',0x2459e10:'program variation checks',
    0x149dbd0:'station voice descriptor',0x12df150:'station reference resolution',
    0x1cb460:'select conditional member',0x1cb630:'evaluate members',
    0x1cbb70:'enumerate conditional records',0x1cbc20:'conditional record size',
    0x4dd3460:'descriptor kind',0x4dd33e0:'check descriptor kind',0x4dd3550:'typed lookup',
    0x51a7560:'voice and context lookup',
    0x2a9c100:'speech processor list',0x2a9c2e0:'speech processor cache',
    0x180e440:'register processor bus',0x840aa0:'retain keyed processor bus',
    0x8440c0:'increment processor use',0x5513000:'processor reference count',
    0x8417c0:'configure processor bus',
    0x5cb2830:'scanner bus setup',0x5cb2ce0:'speech DSP loop',0x5cb1b50:'speech bus setup',
    0x5cb1ab0:'SFX mix setup',0x5cb2140:'reflection setup',0x5cb1c70:'spatial reverb setup',
    0x180e380:'create named bus',0x180e2b0:'queue output route',0x5271650:'encode bus command',
    0x4eef150:'bus index',0x7ee40:'wire bus pair',0x1633970:'make bus link',0x20cdde0:'append incoming',
    0x7b360:'write link coefficients',0xb99f80:'scanner request branches',
    0xb99f40:'scanner selector A',0xc034e0:'scanner selector B',0x4da28f0:'lookup mode 2',
    0x506c6b0:'related mode',0x4ea5f40:'nearest point across groups',
    0x4ea6020:'listener group slot',0x4daf1a0:'nearest point in group',0x4daf250:'squared XYZ',
    0x4a75b0:'request from selector',
    0x4f2a750:'layer group synchronization',0x96370:'group render',
    0x4f4f9c0:'voice dispatch',0x4f5f2f0:'voice readiness',0x524a00:'compressed voice',
    0x43aba50:'alternate voice',0x78fe0:'rotate voice slots',0x4e626e0:'advance without mix',
    0x4ee89c0:'codec adjustment',0x4ee79d0:'layer post pass',0x20cdc50:'layer without buffer',
    0x55cbed0:'layer round position',0x55cbee0:'layer flag',0x43aba00:'set layer flag',
    0x12deb60:'station request fallback',0x12dec30:'station group choice',
    0x12df1a0:'lookup track in station lists',0x12df000:'alternate group search',
    0x242ecb0:'station group setup',0x5086440:'typed descriptor',
    0x4dccae0:'resolve link',0x4dccaf0:'bus by index',0x4dccb20:'link slot',
    0x4dccb50:'alternate filter branch',0x4dcd240:'index equality',0x4dccc10:'input bus gate',
    0x4dcced0:'input bus prepare',0x4e59680:'bus by stage',0x4e597a0:'idle predicate',
    0x4e598d0:'pull incoming links',0x4e59ee0:'bus pair',0x4e59a10:'bus processors',
    0x4e5a2e0:'link coefficients',0x4e4c8a0:'bus reset',0x4e4c970:'roll coefficients',
    0x4e4c9d0:'gain by index',0x4e94fd0:'input release pass',
    0x13f3a0:'request node',0x4ed8b00:'take node',0x4fffa50:'request wrapper',
    0x4fffa40:'parameter wrapper',0x4fffa60:'node parameter',0x4e52f40:'enqueue',
    0x4dcbb90:'queue by thread',0x4dcbbd0:'queue append',0x4eef370:'publish node',
    0x4eef3a0:'standalone defaults',0x4eef9a0:'standalone parameter',0x7ab50:'replace resource',
    0x4deca10:'store row pair',0x4f12bf0:'load format',0x4f13600:'alternate format check',
    0x7fc70:'standalone decoder',0x78560:'layer decoder',0x4da9610:'node by index',
    0x4da9630:'live node test',0x4fb9a80:'retain node by reference',0x4fb9ae0:'retain node',
    0x4de13c0:'release reference',0x5026b60:'return node',0x5026720:'cleanup',
    0x4dad110:'ring copy',0x4dad1c0:'split read',0x4d9fb20:'commit cursor',
    0x4d9fb90:'cursor lookup',0x4d9fae0:'codec 11 commit',0x4e627f0:'codec 5 commit',
    0x43aa230:'direct commit',0x4e37f70:'node result',0x4dcc370:'input execution',
    0x4dcc4b0:'input node status',0x4dcc4d0:'node status',0x4eefc40:'input binding',
    0x7aa00:'assign input buffer',0x43a9e60:'request channels',0x55cbe20:'channel eligibility',
    0x4e59e00:'take buffer',0x4dcc500:'input filter',
    0x43d24f0:'speech initialization',0x43d2860:'speech resource dispatch',
    0x43d29d0:'speech directory bind',0x51ab740:'package state by kind',
    0x51ab760:'alternate package check',0x4ed29a0:'single key package state',
    0x7c640:'slot to directory',0x4fffa90:'set slot and stream row',
    0x4fffb00:'narrow stream key',0x4fffb50:'29 bit stream search',
    0x4ee8620:'stream key from row',0x4ee8690:'header magic',
    0x4f131b0:'resource slot lookup',0x4f13100:'chunk tag lookup',
    0x4f13090:'stream format lookup',0x4f13260:'chunk range',0x4f13310:'chunk tag index',
    0x4f133f0:'chunk table start',0x4f135a0:'offset index flag',0x4f135d0:'stream count',
    0x1107c0:'initialize stream directory',0x4f13680:'extra header flag',
    0x1f8b8d0:'secondary row table flag',0x4f13210:'adjusted chunk pointer',
    0x55abf30:'station ID search',0x5335960:'station index lookup',0x9c9040:'resolve station',
    0x2199c0:'station program requests',0x245e150:'insert entry',0x11741b0:'program factory',
    0x11b0a90:'entry station link',0x11b0bc0:'monotone state setter',0x4fd4020:'program pass',
    0x1276e0:'entry prepare',0x127220:'entry schedule check',
    0x80ebb0:'kind 1 pair',0x80eac0:'kind 1 schedule',0x51d3b90:'kind 1 clock',
    0x245ba80:'program sound creation',0x1149cf0:'kind 2 schedule',0x1149d60:'kind 2 speech',
    0x1275f0:'kind 2 clock',0x2a94220:'speech schedule',0x2a942f0:'speech request on schedule',
    0x5216f80:'inner sound',0xa7b480:'kind 3 sound',0xa7b340:'kind 3 schedule',
    0x2458070:'kind 4 sound',0x24581b0:'kind 4 schedule',0x24584b0:'kind 4 clock',
    0x4dd3330:'second reference word',0x4e66270:'first reference word',0x4e66290:'descriptor directory',
    0x4e662d0:'descriptor row',0x149e6e0:'create from reference',0x8404b0:'sound package path',
    0x4c07e40:'current speech context',0x5e8ff40:'previous speech context',
    0x51dc3c0:'choose speech request',0x51dc740:'speech request predicate',
    0x2a9b810:'outer speech setup',0x2a9bbc0:'speech initialization',0x2a9bd50:'request to sound handle',
    0x43d2b80:'speech key selection',0x25ac8b0:'variant validity',0x25ac840:'variant rewrite',
    0x4fc21d0:'continue hash',0x43d2dc0:'effective key',0x43d2d60:'companion key',
    0x25acfa0:'use paired keys',0x2eabb0:'pair lookup',
    0x2a90df0:'dialogue subtitle preparation',0x1419460:'issue handle',0x14194c0:'queue request',
    0x1419560:'subtitle text pointer',0x1419580:'copy subtitle',0x116f130:'queue cancellation',
    0x35f310:'pending processing',0x5211fd0:'subtitle manager pass',0x360250:'later subtitle stage',
    0x4da31b0:'resolve pooled audio handle',0x245c0a0:'receiver two handle sum',
    0x21a180:'station receiver sum',0x126e10:'station maximum priority',
    0x50e5900:'station aggregate gates',0x5103080:'select station entry',
    0x51cca70:'entry schedule check',0x245c9d0:'kind 2 virtual 68',
    0x2603d0:'entity property gate',0x16bcfe0:'kind 2 constructor',
    0x14e4b50:'radio receiver base constructor',0x2248b0:'kind 6 constructor',
    0x224c20:'kind 6 owner pair',0x245c960:'kind 1 owner',
    0x6d8da0:'mix pass',0x43a6b40:'command drain',0x43a71a0:'node scheduler',
    0x4e37e50:'node branch',0x4e38230:'standalone without first buffer',
    0x4e38540:'effective rate',0x4e38ea0:'control pause',0x4e385d0:'control lookup',
    0x4da42e0:'control sweep',0x4da4380:'control clock',0x4da4540:'schedule gate',
    0x4da4560:'schedule lookup',0x17e1b60:'allocate control handle',
    0x17e1b90:'take free control',0x17e1c50:'configure control',0x4ecea30:'reclaim controls',
    0x6ffe0:'reset control',0x7abd0:'control integer parameter',0x51d3c80:'slot from index',
    0x4eee430:'standalone command 7',0x4eee370:'standalone command 8',
    0x4f13050:'repeat eligibility',0x4eef480:'common node defaults',
    0x245d970:'station table pass',0x50e55f0:'per station',0x219b80:'station control init',
    0x392ca0:'radio object update',0x9c8b50:'embedded receiver update',
    0x245d6a0:'mapped receiver pass',0xad7be0:'receiver list pass',
    0x4eed290:'mixer dispatch',0x4eed300:'input command',0x4eee490:'bus command',
    0x7a980:'control command',0x4eedab0:'node command',0x4eef280:'node init',
    0x4eedd80:'node reference',0x34eb0:'standalone process',0x4e38600:'source progress',
    0x4f2a520:'layer process',0x4ee8a10:'layer init',0x4ee95f0:'decoder creation',
    0x4ee8580:'directory stream',0x4dcc8f0:'input send',0x4dcd260:'history',
    0x4eef1e0:'bus link',0x4c07ee0:'player station',0x4c07f20:'player start',
    0x4fd4560:'station owner lookup',0x4fd45c0:'entity type 2 lookup',
    0x58cbd30:'entity on',0x4c08f20:'track name',0x5103030:'track object',
    0xdcd060:'radio manager gate',0xad8590:'radio update',0x2432340:'radio switch candidate',
    0x2433b00:'station admission',0x262b70:'detach station candidate',
}
# These leaf bodies have no PE unwind record. Bounds are exclusive.
LEAF = {0x1cbc20:0x1cbc50,0x4dd3460:0x4dd347b,
        0x8440c0:0x8440c5,0x5513000:0x5513004,
        0x4da28f0:0x4da2914,0x4dc3790:0x4dc37b4,0x4ea6020:0x4ea603f,
        0x4daf250:0x4daf26f,0x5271650:0x527166e,0x4eef150:0x4eef169,
        0x4ee89c0:0x4ee89d2,0x55cbed0:0x55cbed7,0x55cbee0:0x55cbee8,0x43aba00:0x43aba08,
        0x4dcc4b0:0x4dcc4c7,0x4dcc4d0:0x4dcc4f8,0x4dccae0:0x4dccae5,
        0x4dccaf0:0x4dccb11,0x4dccb20:0x4dccb41,0x4dcd240:0x4dcd251,0x4e4c9d0:0x4e4c9e2,
        0x4fffa40:0x4fffa45,0x4fffa50:0x4fffa55,0x4eef9a0:0x4eefc10,
        0x4d9fb90:0x4d9fba6,0x43aa230:0x43aa23e,0x4deca10:0x4deca13,
        0x51ab740:0x51ab752,0x4ed29a0:0x4ed29fc,0x7c640:0x7c661,
        0x4ee8690:0x4ee86ad,0x4f131b0:0x4f131cc,0x4f13210:0x4f1325d,
        0x11b0bc0:0x11b0bc9,0x5216f80:0x5216f8c,0x55abf30:0x55abf76,0x5335960:0x5335973,
        0x43d2dc0:0x43d2def,0x1419560:0x141957f,0x116f130:0x116f159,
        0x4da31b0:0x4da323a,0x4eed290:0x4eed2fe, 0x7a980:0x7a9e4, 0x7abd0:0x7abf6,
        0x4eedd80:0x4eedd8f,0x4da4540:0x4da455e,0x4da4590:0x4da459d,
        0x4da9610:0x4da9621,0x4eef370:0x4eef394,0x51d3c80:0x51d3ca7}
ROOTS = {0xaa368e8:'SpchDsp bus pool',0xaa3692e:'ScannerFE slot',0xaa36930:'ScannerPos slot',0xaa36934:'Speech slot',
         0xaa36932:'SFX Mix slot',0xaa36924:'Spatial_Reverb slot',0xaa36928:'Delay_Reflection slot',
         0xab73c10:'listener groups',0x7c331c8:'selector flags',0xab73aa0:'audio handle pools',0xab73a88:'pool stride',0x9ae9950:'command queue table',0x9ae9958:'queue count',0xa923120:'audio buffers',
         0xab5cdf8:'radio',0xab7eca0:'subtitles',0x9af29f8:'nodes',0x9aeb630:'node mask',
         0xa924088:'mixer',0xa9246e8:'banks',0x9ac81c0:'bus links',0x9ab81c0:'gain table',
         0xaa282f8:'categories',0x9f148e8:'resolved categories',0x9f15e94:'settings'}
class Game:
    def __init__(self):
        with GAME.open('rb') as f:
            self.m=mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ)
        if hashlib.sha256(self.m).hexdigest()!=SHA:
            raise ValueError('GTA VI 1.0.2.1 build mismatch')
        self.dis=Cs(CS_ARCH_X86,CS_MODE_64)
        pe=self.u(60)
        tab=pe+24+self.u(pe+20,'H')
        self.base=self.u(pe+48,'Q')
        self.sections=[struct.unpack_from('<8s4I',self.m,tab+40*i) for i in range(self.u(pe+6,'H'))]
        p,n=struct.unpack_from('<II',self.m,pe+24+112+24)
        off=self.offset(p)
        self.ranges={a:b for a,b,_ in struct.iter_unpack('<III',self.m[off:off+n]) if a and b>a}
        for start,end in LEAF.items():
            self.ranges.setdefault(start,end)
        self.starts=sorted(self.ranges)
    def u(self,p,fmt='I'):
        return struct.unpack_from('<'+fmt,self.m,p)[0]
    def offset(self,x):
        return next(raw+x-r for _,_,r,l,raw in self.sections if r<=x<r+l)
    def owner(self,x):
        i=bisect.bisect_right(self.starts,x)-1
        return self.starts[i] if i>=0 and x<self.ranges[self.starts[i]] else 0
    def instructions(self,x,n=None):
        p=self.offset(x)
        if n is None:
            n=self.ranges.get(self.owner(x),x+128)-x
        yield from self.dis.disasm_lite(self.m[p:p+n],x)
    def _edges(self,targets,rip):
        # Candidate displacements are checked against actual instructions at a decoded boundary.
        result={x:[] for x in targets}
        _,size,start,_,raw=self.sections[0]
        pat=rb'[\x05\x0d\x15\x1d\x25\x2d\x35\x3d]' if rip else rb'[\xe8\xe9]'
        hits=collections.defaultdict(dict)
        for match in re.compile(pat).finditer(self.m,raw,raw+size-4):
            p=match.start()
            x=p-raw+start
            dst=x+5+self.u(p+1,'i')
            if dst in targets:
                parent=self.owner(x)
                if parent:hits[parent][x]=dst
        for parent,found in hits.items():
            for a,z,k,v in self.instructions(parent):
                if a+z-5 not in found:continue
                dst=found[a+z-5]
                if rip:
                    ref=re.search(r'\[rip ([+-]) (0x[0-9a-f]+)\]',v)
                    valid=ref and a+z+int(ref[1]+ref[2],16)==dst
                else:
                    valid=k in ('call','jmp') and v==hex(dst)
                if valid:result[dst].append((parent,a))
        return result
    def callers(self,targets):
        return self._edges(targets,False)
    def references(self,targets):
        return self._edges(targets,True)

def export(path):
    g=Game()
    path.mkdir(parents=True,exist_ok=True)
    edges=g.callers(FUNCTIONS)
    roots=g.references(ROOTS)
    with (path/'audio_index.csv').open('w',newline='',encoding='utf-8') as f:
        w=csv.writer(f)
        w.writerow(['name','kind','target_rva','caller_range','site','instruction','grade'])
        for kind,names,rows in [('direct',FUNCTIONS,edges),('global',ROOTS,roots)]:
            for x,name in names.items():
                if not rows[x]:w.writerow([name,'no_direct_reference',hex(x),'','','','D'])
                for p,a in rows[x]:
                    _,_,k,v=next(g.instructions(a,16))
                    w.writerow([name,kind,hex(x),hex(p),hex(a),k+' '+v,'B'])
    print('Direct edges',sum(map(len,edges.values())),'global accesses',sum(map(len,roots.values())))
if __name__=='__main__':
    export(Path(sys.argv[1]))
