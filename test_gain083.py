"""RVA tests on synthetic objects. No live game or captured waveform."""
import math
import re
import unittest

from capture import joaat
from gain083 import unity_bed_route, EFFECTS, bed_stereo, contribution, estimate, mode1
from test_control_logic import AudioMachine, Game


class NativeGain(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.g=Game()

    def test_names_from_game(self):
        g=self.g
        def string(x):
            _,length,op,args=next(g.instructions(x,12))
            self.assertEqual(op,'lea')
            pos=g.offset(x+length+int(args.split(' + ')[1][:-1],16))
            return g.m[pos:pos+32].split(b'\0')[0].decode()
        for prefix,parts in [(0x5cb1d49,[0x5cb1d71,0x5cb1d86,0x5cb1d9b]),
                             (0x5cb1f8b,[0x5cb1fa8,0x5cb2071])]:
            for part in parts:
                name=string(prefix)+string(part)
                self.assertEqual(EFFECTS[f'{joaat(name):08x}'],name)

    def test_alternate_history_and_bus_choice(self):
        m=AudioMachine(self.g,[0x4dcc370,0x4dcd240])
        for page in (0xaa34000,0xaa36000):
            m.cpu.mem_map(m.base+page,4096)
        # Bind the known static globals to this test's bus IDs.
        m.put(m.base+0xaa3468c,'5H',6,7,8,10,9)
        m.put(m.base+0xaa36924,'H',5)
        m.put(m.base+0xaa36928,'H',11)
        alt=m.base+0x9aead80
        main=0x70000
        for enabled in [0,1]:
            m.call(0x4dcc447,end=0x4dcc451,RBX=enabled,RDI=main,RSI=0x24000)
            meter=m.reg('RDX')
            self.assertEqual(meter,alt if enabled else main)
            for bus in (0,3,5,6,7,8,9,10,11,79,117):
                m.put(0x40000+0x7d4,'I',bus)
                m.put(0x10f008+0x37,'BQ',enabled,main)
                m.call(0x4dcc9b1,end=0x4dcca0d,R14=0x40000,R15=0x30000,RDI=0x24000)
                self.assertEqual(m.reg('R8'),alt if enabled and 5<=bus<=11 else main)
                if enabled and bus==3:
                    self.assertNotEqual(m.reg('R8'),meter)

    def test_channel_ramp_vectors(self):
        g=self.g
        vectors=[]
        for a,z,op,v in g.instructions(0x4dce040,0x29):
            off=g.offset(a+z+int(v.split(' + ')[1][:-1],16))
            if op=='vmovaps':
                vectors.extend(g.u(off+4*i,'f') for i in range(8))
            else:
                self.assertEqual(op,'vbroadcastss')
                step=g.u(off,'f')
        self.assertEqual([x+n*step for n in range(8) for x in vectors],
                         [(i+1)/256 for i in range(256)])

    def test_bus_processor_gets_shared_planes(self):
        m=AudioMachine(self.g,[0x4e59a10])
        bus,fx=0x40000,0x50000
        m.put(bus+0x7d0,'I',2)
        m.put(bus+0x670,'QQ',0x60000,0x70000)
        m.put(bus+0x628,'HH',12,21)
        m.put(bus+0x508+35*8,'Q',fx)
        m.call(0x4e59a10,bus,end=0x4e59adc)
        block=m.reg('RDX')
        self.assertEqual(m.reg('RCX'),fx)
        self.assertEqual([m.get(block+i*8,'Q') for i in range(2)],[0x60000,0x70000])
        self.assertEqual([m.get(block+0x120+i*2,'H') for i in range(2)],[12,21])
        self.assertEqual(m.get(block+0x168),2)

    def test_stereo_matrix_from_original_instructions(self):
        # Scalar interpretation of one lane of the known vector loop,
        # checked on all 16 basis vectors. No execution of external code.
        g=self.g
        for lane in range(16):
            regs={}
            dest={}
            def slot(arg):
                return (int(re.search(r'0x[0-9a-f]+',arg)[0],16)-16)//1024
            def read(arg):
                return regs[arg] if arg in regs else float(slot(arg)==lane)
            for a,z,k,v in g.instructions(0x43a8440,0xd6):
                ops=v.split(', ')
                out=ops[0]
                if k=='vbroadcastss':
                    regs[out]=g.u(g.offset(a+z+int(v.split(' + ')[1][:-1],16)),'f')
                elif k in ('mov','lea'):
                    continue
                elif k=='vmovaps' and 'rdx' in out:
                    dest[slot(out)]=read(ops[1])
                elif k=='vmovaps':
                    regs[out]=read(ops[1])
                elif k=='vmulps':
                    regs[out]=read(ops[1])*read(ops[2])
                elif k=='vaddps':
                    regs[out]=read(ops[1])+read(ops[2])
                elif k=='vfmadd132ps':
                    regs[out]=regs[out]*read(ops[2])+read(ops[1])
                elif k=='vfmadd231ps':
                    regs[out]+=read(ops[1])*read(ops[2])
                else:
                    self.fail((a,k,v))
            self.assertEqual((dest[0],dest[1]),bed_stereo([int(lane==i) for i in range(16)]))


class GainMath(unittest.TestCase):
    def test_unity_requires_corresponding_bus_and_processor_state(self):
        class Cap:
            def at(self,k,i):
                return (i,10+i,16,1,2,1)
        cap=Cap()
        data={(0,0x400):(5,(0x3cdfa,2,2,0x279eb0,0,0,1,4))}
        cap.state={'extra':data,'edge':{(3,0):(5,(88,0,0,65535,65535,0,1))}}
        for i,stage in [(3,1),(0,3)]:
            data[i,0x700]=(5,(0x7e4,2,i+10,16,stage,65535,1))
            data[i,0x801]=(5,(0x508,2,0,0,0,0,0,0,0))
            data[i,0x300]=(5,(0x802,0,0,stage,2,0,0,65535,65535))
        data[3,0x900]=(5,(0x4e8,2,88,0,65535,0,65535,0))
        self.assertTrue(unity_bed_route(cap,5,2,3))
        self.assertFalse(unity_bed_route(cap,6,2,3))
        for key,idx in [((0,0x801),2),((3,0x801),4),((3,0x900),6),((3,0x300),5)]:
            saved=data[key]
            v=list(saved[1])
            v[idx]^=1
            data[key]=(5,tuple(v))
            self.assertFalse(unity_bed_route(cap,5,2,3))
            data[key]=saved

    def test_ramp_and_moments(self):
        for data in [[1]+[0]*255,[0]*255+[1],[math.sin(i/5) for i in range(256)]]:
            power=sum(x*x for x in data)
            rms=math.sqrt(power/256)
            moments=[sum(x*x*((i+1)/256)**n for i,x in enumerate(data))/power for n in (1,2)]
            for cur,prev in [(1,0),(.2,.8),(.7,.7),(-1,1)]:
                pair=next(mode1([cur,prev]))
                expected=math.sqrt(sum((x*(prev+(cur-prev)*(i+1)/256))**2
                                       for i,x in enumerate(data))/256)
                self.assertAlmostEqual(contribution(pair,rms,moments)[0],expected)
                low,high=contribution(pair,rms)
                self.assertLessEqual(low,expected+1e-10)
                self.assertGreaterEqual(high,expected-1e-10)

    def test_unknown_before_threshold(self):
        row=dict(state='1',mode='1',channels='1',inverted='0',bus='Speech',
                 alternate_mask='8',peak='.5',rms='.25',gains='[0.5,0.5]')
        self.assertEqual(estimate(row),('branch_unknown',None))
        self.assertEqual(estimate(dict(row,bus='dad89c8f')),('steady',[(.125,.125)]))
        self.assertEqual(estimate(dict(row,bus='de1e017c')),('special_path',None))
        self.assertEqual(estimate(dict(row,gains='[0,0]'))[0],'coefficients_off')
        self.assertEqual(estimate(dict(row,alternate_mask='0',peak='1'))[0],'possible_clip')
        self.assertEqual(list(mode1([1.,1.],True)),[(0.,0.)])

    def test_equal_input_stats_different_output(self):
        # Two correlated lanes for a single source: all scalar energy
        # moments and gain coefficients agree for either polarity.
        a=[.25,-.25]*128
        rms=lambda v:math.sqrt(sum(x*x for x in v)/len(v))
        def output(b):
            return rms([bed_stereo([x,y]+[0]*14)[0] for x,y in zip(a,b)])
        b=[-x for x in a]
        self.assertEqual(rms(a),rms(b))
        self.assertEqual(output(a),.375)
        self.assertEqual(output(b),.125)


if __name__=='__main__':
    unittest.main()
