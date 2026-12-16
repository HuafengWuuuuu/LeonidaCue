"""Offline tests of the game's mixer, with synthetic audio objects only."""
import unittest
from test_control_logic import AudioMachine, Game


class RouteNative083(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.g = Game()

    def setUp(self):
        m = self.m = AudioMachine(self.g, [
            0x13d540, 0x7bbe0, 0x7c7c0, 0x4dccaf0, 0x6d8da0, 0x6d9000,
            0x5267350, 0x5267720, 0x4e38a20, 0x4ef17a0, 0x279eb0, 0x5148d00, 0x4e38150, 0x43a91f0, 0x55cbef0, 0x4dcee00, 0x4dcf200])
        self.mix, self.bus, self.node = 0x20000, 0x62000, 0x82000
        m.cpu.mem_map(m.base+0xa924000, 4096)
        m.put(m.base+0xa924088, 'Q', self.mix)
        m.put(self.mix+0x14, 'IQ', 2, self.bus)

    def test_command_and_selector(self):
        m, g, node = self.m, self.g, self.node
        self.assertEqual(g.u(g.offset(0x65f4d30+104), 'Q'), m.base+0x7bbe0)
        control, mask = 0x90000, 0x91000
        m.put(control+0x21c, 'H', 119)
        m.put(mask, 'Q', 5)
        m.call(0x13d5ab, end=0x13d5d6, RSI=control, RDI=mask, RBX=1)
        packet = m.reg('R8')
        self.assertEqual((m.reg('RCX'), m.reg('EDX'), m.get(packet)), (119, 0x90544c90, 0x06000030))
        # Supply the opcode separately, skip thread-local checks.
        m.put(packet+4, 'I', m.reg('EDX'))
        m.call(0x7bbe0, node, packet, end=0x7bbf4)
        m.call(0x7bc10, node, packet, end=0x7c7c0)
        self.assertEqual((m.reg('RCX'), m.reg('RDX'), m.get(m.reg('R8'), 'Q')), (node, 1, 5))
        m.put(node+0x248, 'i', -1)
        for stage, expected in [(2, 2), (1, 2), (4, 4)]:
            m.put(self.bus+0x820+0x7e4, 'i', stage)
            m.call(0x7c7c0, node, 1, R8=mask, end=0x7c7f2)
            self.assertEqual(m.get(node+0x248), expected)
        # Isolate scalar stores around the FP16 instruction.
        self.assertEqual(g.u(g.offset(0x7c816+0x5f4a6c2), 'f'), 1.)
        m.call(0x7c816, end=0x7c837, RSI=node, RBX=mask, RDI=1)
        m.call(0x7c842, 0x3c00, m.reg('RDX'), end=0x7c848, RSI=node, RDI=m.reg('RDI'))
        self.assertEqual((m.get(node+0x240), m.get(node+0x40, 'Q'), m.get(node+0x48)), (1, 5, 0x13c00))

    def test_schedule(self):
        m = self.m
        for kind, last, stage in [(0, 3, 0), (3, 3, 4), (3, 1, 2)]:
            m.put(self.node+0x36, 'B', kind)
            m.put(self.node+0x248, 'I', last)
            m.call(0x6d8f6e, end=0x6d8fa2, RAX=self.node, RSI=self.mix, R14=17, RBP=64)
            self.assertEqual(m.get(self.mix+0x1230+stage, 'B'), 1)
            self.assertEqual(m.get(self.mix+0x240+stage*64, 'B'), 17)
        m.call(0x6d8fc5, end=0x6d8fcb)
        for state in range(6):
            m.put(0x92000+0x5b0, 'I', state)
            m.call(0x6d900c, 0x92000, R8=0, end=0x6d9032 if state in (0,3,4) else 0x6d9020)

    def test_mask_and_missing_channel(self):
        m, b, row = self.m, self.bus, 0x90000
        m.put(b+0x7d0, 'I', 2)
        m.put(b+0x802, 'B', 1)
        m.put(b+0x678, 'Q', 0x75000)
        for mask in [0, 1, 2, 3, 4]:
            m.put(row, 'QHH', mask, 0x3c00, 0)
            m.call(0x4dcee68, end=0x4dceed3 if mask & 2 else 0x4dcf200, RSI=row)
            if mask & 2:
                self.assertEqual(m.reg('RDX'), 0x75000)

    def test_peak_is_type_specific(self):
        m, g = self.m, self.g
        for vt, entry, off in [(0x65f4e20, 0x43a91f0, 0xaa), (0x65f4ad0, 0x55cbef0, 0x1f8)]:
            self.assertEqual(g.u(g.offset(vt+216), 'Q'), m.base+entry)
            m.put(self.node+off, 'H', 871)
            self.assertEqual(m.call(entry, self.node), 871)
        self.assertEqual(g.u(g.offset(0x65f4d30+216), 'Q'), m.base+0x4e38150)
        self.assertEqual(g.u(g.offset(0x4e381f1+0x118ece7), 'f'), 1.)
        self.assertEqual(g.u(g.offset(0x4e3820d+0x132487f), 'f'), 65535.)
        self.assertIn('0x2d0', next(g.instructions(0x4e381c3, 10))[3])

    def test_standalone_result_is_position_lookup(self):
        m, n, table = self.m, self.node, 0x93000
        m.put(n+0x78, 'H', 2)
        m.put(n+0x98, 'QI', table, 2)
        m.put(n+0xa8, 'H', 17)
        m.put(table, 'HH', 500, 900)
        for pos, expected in [(4095,17), (4096,500), (8191,500), (8192,900), (50000,900)]:
            m.put(n+0xac, 'I', 2*pos)
            for downstream in (0, 1):
                m.put(self.mix+0x3cdfb, 'B', downstream)
                m.put(self.bus+0x2d0, 'f', float(downstream))
                m.call(0x4e38a20, n)
                self.assertEqual(m.call(0x43a91f0, n), expected)
        m.put(n+0x98, 'Q', 0)
        m.call(0x4e38a20, n)
        self.assertEqual(m.get(n+0xaa, 'H'), 17)

    def test_layer_table_and_max(self):
        m, n, asset, table = self.m, self.node, 0x93000, 0x94000
        m.put(asset+0x30,'Q',0x95000)
        m.put(0x95000+0x1a,'H',31)
        m.put(asset+0x48,'Q',table)
        m.put(asset+0x68,'I',2)
        m.put(table,'HH',500,900)
        m.put(n+0xd0,'Q',asset)
        m.put(n+0xc3,'B',1)
        for pos, expected in [(4095,31), (4096,500), (8192,900), (50000,900)]:
            m.put(n+0x30+0x18,'II',pos-15,15)
            self.assertEqual(m.call(0x4ef17e0,n),expected)
        for prior, child in [(40,900),(1500,80)]:
            m.call(0x4ef13bc, RSI=n, RBP=prior, RAX=child, end=0x4ef13cb)
            self.assertEqual(m.call(0x55cbef0,n),max(prior,child))

    def test_post_mix_branch(self):
        m, g = self.m, self.g
        vt = 0x5810846 + 0xde406a
        self.assertEqual(vt, 0x65f48b0)
        self.assertEqual(g.u(g.offset(vt+0x80), 'Q'), m.base+0x5267350)
        self.assertEqual(g.u(g.offset(vt+0xa8), 'Q'), m.base+0x279eb0)
        for a, b, c in [(0,0,1), (1,0,0), (0,1,0), (0,0,0)]:
            m.put(self.mix+0x3ceba, 'BB', a, b)
            m.put(self.mix+0x3cdfa, 'B', c)
            m.call(0x526735d, RSI=self.mix, end=0x52673af if a or b or c else 0x52673aa)
        arg=m.reg('RDX')
        self.assertEqual((m.reg('RCX'), m.get(arg), m.get(arg+4), m.get(arg+8,'Q')),
                         (self.mix+0x3ced0, 2, 1, self.bus))
        for count in (0,1):
            m.put(self.mix+0x3d3fc, 'I', count)
            m.call(0x5267740, RDI=self.mix+0x3ced0, end=0x526774d if count else 0x5267cfb)
        m.put(0x10f008+0x48,'Q',arg)
        m.put(self.bus+0x7d0,'I',2)
        for second in (0xffff, 8):
            m.put(self.bus+0x628, 'HH', 1, second)
            m.call(0x5267807, RBX=0, end=0x5267c9d if second==0xffff else 0x5267849)

    def test_conditional_output(self):
        m, mix, vt, sink = self.m, self.mix, 0x90000, 0x91000
        m.put(vt+0xa8, 'Q', m.base+0x279eb0)
        m.put(self.bus+0x670, 'Q', 0x75000)
        m.put(self.bus+0x820+0x670, 'Q', 0x76000)
        for a, b, dest in [(0,0,0), (0,1,sink), (1,1,sink), (0,0,sink)]:
            m.put(mix, 'QQ', vt, dest)
            m.put(mix+0x3cdfa, 'BB', a, b)
            if not dest or (b and not a):
                m.call(0x5148d00, mix)
            else:
                m.call(0x5148d00, mix, end=0x43a8440)
                self.assertEqual(m.reg('RCX'), 0x75000)
        m.put(sink, 'Q', vt)
        m.call(0x279ede, RSI=sink, end=0x279efb)
        self.assertEqual((m.reg('RCX'), m.reg('R8'), m.reg('R9')), (sink, 512, 2))
        self.assertEqual(m.reg('RDX'), m.base+0x43a8460+0x5741620)


class RouteEvidence083(unittest.TestCase):
    def test_selector_and_phase(self):
        from mix083 import selectors, dispatch, post_branch
        from route083 import structural
        class Cap:
            def at(self, kind, i, sub=0):
                if kind=='bus':
                    return (i, 0x1234, 1, 0, 0, 1)
                return self.state[kind][i,sub][1]
        cap=Cap()
        extra=cap.state={'extra':{}}
        extra=extra['extra']
        extra[0,0x400]=(10,(0x3cdfa,400,400,0x279eb0,0,1,1,6,0x5267350,0,0,1))
        self.assertEqual(dispatch(cap,10,400), ('skip',6))
        self.assertEqual(post_branch(cap,10,400),'bus0_candidate')
        self.assertEqual(dispatch(cap,10,401),('',None))
        extra[1,0x500]=(10,(0x240,5,1,17,0,3))
        extra[1,0x600]=(10,(0x40,5,122,1,0,0x3c00))
        extra[122,0x700]=(10,(0x7e4,400,0x1234,1,3,1,1))
        v=(5,119,17,0,1,12,1,0,0,0,400)
        links=selectors(cap,1,10,v,6)
        self.assertEqual(links,'[[122,1,1.0,3,4]]')
        source=['10','400']+['']*23+['122','3','skip','1','']
        target=source[:25]+['79','4','skip','1',links]
        self.assertTrue(structural(source,target))
        for i,bad in [(0,'11'),(1,'401'),(26,'3'),(27,'cross_tick'),(28,'0'),(29,'')]:
            item=target.copy()
            item[i]=bad
            self.assertFalse(structural(source,item))
        self.assertEqual(selectors(cap,1,10,v,3),'')
        for stage,tick,ptr in [(4,400,1),(3,401,1),(3,400,0)]:
            extra[122,0x700]=(10,(0x7e4,tick,0x1234,1,stage,ptr,1))
            self.assertEqual(selectors(cap,1,10,v,6),'[]')
        extra[0,0x400]=(10,(0x3cdfa,400,401,0x279eb0,0,0,1,6))
        self.assertEqual(dispatch(cap,10,400),('cross_tick',None))

    def test_coincidence_never_invents_link(self):
        from route083 import evaluate
        def row(t,node,kind,bus):
            return [t,'12','1',node,'41',kind,bus,'1','12','0','0','1','0','.4','','12','1']
        a=row('10','10','police','SpchDsp_1')
        b=row('10','11','return3','ScannerFE')
        c=row('11','11','return3','ScannerFE')
        counts,_=evaluate([a,b,a,c])
        self.assertEqual(counts['overlap'],1)
        self.assertEqual(counts['scheduled_links'],0)
        self.assertEqual(counts['scanner_without_selected_police'],1)
        self.assertEqual(counts['extra_return_after'],1)
        unpaired=c.copy()
        unpaired[4]='42'
        counts,_=evaluate([a,b,unpaired])
        self.assertEqual(counts['extra_return_unpaired'],1)


if __name__ == '__main__':
    unittest.main()
