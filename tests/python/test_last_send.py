"""0.8.3 last independent send. Synthetic objects only, no attachment to the game."""
import lc_paths as lc
import struct
import unittest

from audio_machine import AudioMachine, Game


class LastSend(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.g = Game()

    def setUp(self):
        self.m = AudioMachine(self.g, [
            0x148143c, 0x4daf250, 0x4de6920, 0x4dccc25, 0x4dce080,
            0x4e5a008, 0x4e59fd3,
        ])

    def ins(self, rva):
        return next(self.g.instructions(rva, 15))[2:]

    def test_producer_index_and_send_tag(self):
        m = self.m
        m.cpu.mem_map(m.base + 0x9ce1000, 4096)
        sound, pool = 0x20000, 0x30000
        m.put(m.base + 0x9ce1160, 'Q', pool)
        m.put(sound + 0x22e, 'H', 0xffff)
        m.call(0x148143c, R12=sound, end=0x14820d7)
        m.put(sound + 0x22e, 'H', 3)
        m.call(0x148143c, R12=sound, end=0x148146b)
        voice = m.reg('R15')
        self.assertEqual(voice, pool + 3*0x5c0)
        # The tag belongs to this send, not to the whole sound.
        m.put(voice + 0x3c4, 'H', 0x8000)
        m.put(0x10f008 + 0x5c, 'I', 117)
        m.call(0x4de6920, rdx=1, RDI=voice, RSI=0x50000, end=0x4de6984)
        self.assertEqual(m.get(voice + 0x3c4, 'H'), 0x8000 | 117)
        self.assertEqual(m.reg('R8'), 64)

    def test_spatial_distance_and_ramp(self):
        m = self.m
        # The fourth component is ignored. Check the scalar interpolation
        # endpoints by disassembly, not Unicorn's three-operand AVX arithmetic.
        for x, y, z, squared in [(0, 0, 0, 0), (3, 4, 0, 25), (3, 4, 12, 169)]:
            m.put(0x20000, '4f', 1, 2, 3, 10)
            m.put(0x30000, '4f', 1+x, 2+y, 3+z, -40)
            m.call(0x4daf250, 0x20000, 0x30000)
            bits = struct.unpack('<I', struct.pack('<f', squared))[0]
            self.assertEqual(m.reg('XMM0') & 0xffffffff, bits)
        self.assertEqual(self.ins(0x4dae75f), ('call', '0x4daf250'))
        self.assertEqual(self.ins(0x4dae7da), ('vsqrtss', 'xmm2, xmm0, xmm0'))
        self.assertEqual(self.ins(0x4dae7ec), ('vsubss', 'xmm4, xmm2, xmm5'))
        self.assertEqual(self.ins(0x4dae7f0), ('vsubss', 'xmm5, xmm3, xmm5'))
        self.assertEqual(self.ins(0x4dae7f4), ('vdivss', 'xmm4, xmm4, xmm5'))
        self.assertEqual(self.ins(0x4dae81c), ('vfmadd213ss', 'xmm1, xmm2, xmm0'))
        self.assertEqual(self.ins(0x4daea71), ('vfmadd231ss', 'xmm13, xmm9, xmm15'))
        self.assertEqual(self.ins(0x4daee15), ('vmovss', 'dword ptr [rsi + 0xb4], xmm0'))
        self.assertEqual(self.ins(0x4dadb81), ('vmovlps', 'qword ptr [rsi + 0xb4], xmm3'))

    def test_combined_scalar_loses_send_split(self):
        # Interpret the scalar slice using the actual operand order.
        def combine(a, b):
            data = {'xmm7': 0.5, 'dword ptr [rsi + 0x520]': a,
                    'dword ptr [rsi + 0x524]': b, 'dword ptr [rdi + 0xb4]': 0.5}
            for _, _, op, operands in self.g.instructions(0x4de6457, 0x2b):
                dest, *args = operands.split(', ')
                if op == 'mov':
                    self.assertEqual(operands, 'rcx, r14')
                elif op == 'vmovss':
                    data[dest] = data[args[0]]
                else:
                    self.assertIn(op, ('vmulss', 'vaddss'))
                    x, y = (data[arg] for arg in args)
                    data[dest] = x*y if op == 'vmulss' else x+y
            return data['dword ptr [rsi + 0x5b8]'], data['xmm7'], data['xmm6']
        self.assertEqual(combine(1, 0), (0.25, 0.5, 0))
        self.assertEqual(combine(0, 1), (0.25, 0, 0.5))
        m = self.m
        m.put(0x205b8, 'f', 0.25)
        m.call(0x1481a07, R14=0x20000, R12=0x30000, RBP=0x50000, end=0x1481a21)
        self.assertEqual(m.get(0x30200, 'f'), 0.25)
        self.assertEqual(self.ins(0x4de64c1), ('vmovaps', 'xmm1, xmm7'))
        self.assertEqual(self.ins(0x4de64c5), ('vmovaps', 'xmm2, xmm6'))

    def test_meter_guards_match_local_image(self):
        import re
        text = (lc.PROJECT / 'src/level.hpp').read_text(encoding='utf-8-sig')
        offsets = (lc.PROJECT / 'src/game_offsets.hpp').read_text(encoding='utf8')
        mixer = re.search(r'namespace mixer \{([^}]+)\}', offsets)
        self.assertIsNotNone(mixer)
        rvas = dict(re.findall(r'\b(\w+) = (0x[0-9a-f]+);', mixer[1]))
        checks = re.findall(r'matches\(game_offsets::mixer::(\w+),\{([^}]+)\}', text)
        self.assertEqual(len(checks), 4)
        for name, data in checks:
            pos = self.g.offset(int(rvas[name], 16))
            expected = bytes(int(b, 0) for b in data.split(','))
            self.assertEqual(self.g.m[pos:pos+len(expected)], expected)
        from capture import joaat
        for group in ('SpchDsp', 'RadioDjSc'):
            for i in range(8):
                self.assertIn(hex(joaat(f'{group}_{i}')), text)

    def test_filter_order(self):
        masks = []
        for a, n, op, v in self.g.instructions(0x4dcc3ef, 0x52):
            if op == 'lea' and v.startswith('r9, [rip + '):
                masks.append(a+n+int(v.split(' + ')[1][:-1], 16))
        self.assertEqual(masks, [0x9aea944, 0x9aea94c, 0x9aea948])
        self.assertEqual(self.ins(0x4dcc593), ('cmp', 'rsi, 6'))
        self.assertEqual(self.ins(0x4dcc5a5), ('cmp', 'byte ptr [r14 + rcx*8 + 0x15], 1'))

    def test_one_descriptor_before_channel_dispatch(self):
        # Run from the real entry, including the stack probe and the
        # non-delay path in 4dcced0. No samples or game objects required.
        from unicorn.x86_const import UC_X86_REG_GS_BASE
        m = AudioMachine(self.g, [0x4dccc10, 0x4dcd240, 0x5647140])
        m.cpu.reg_write(UC_X86_REG_GS_BASE, 0x70000)
        m.put(0x70010, 'Q', 0x100000)
        for page in (0xaa34000, 0xaa36000):
            m.cpu.mem_map(m.base+page, 4096)
        inp, bus, src, current, previous = 0x20000, 0x30000, 0x40000, 0x50000, 0x60000
        m.put(bus+0x7d4, 'I', 79)
        m.put(bus+0x7f8, 'I', 1)
        m.put(0x10f008+0x28, 'QQ', current, previous)
        for count in (1, 3, 16):
            m.call(0x4dccc10, inp, count, R8=src, R9=bus, end=0x4dcccc4)
            self.assertEqual((m.reg('R12'), m.reg('RDI'), m.reg('EBX')), (inp, bus, count))
            self.assertEqual(m.reg('R15'), current)
            self.assertEqual(m.get(m.reg('RBP')+0x78, 'Q'), previous)
            table = m.reg('RSI')
            self.assertEqual(m.get(m.reg('R14')+8, 'Q'), table)
            self.assertEqual([m.get(table+16*i, 'Q') for i in range(count)], [src]*count)

    def test_preconditions_and_dispatch(self):
        m, bus = self.m, 0x30000
        for source, blocked in [(0, 0), (0x40000, 1), (0x40000, 0)]:
            m.put(bus + 0x802, 'B', blocked)
            m.call(0x4dccc25, R8=source, R9=bus,
                   end=0x4dccc3f if source and not blocked else 0x4dccd29)
        for special, mode, branch in [(0, 1, 0x4dcccda), (1, 1, 0x4dccd3a),
                                      (0, 2, 0x4dccd7a)]:
            m.put(bus + 0x807, 'B', special)
            m.put(bus + 0x7f8, 'I', mode)
            m.call(0x4dcccc4, RDI=bus, end=branch)

    def test_final_per_channel_pointer_and_destination(self):
        m = self.m
        holder, table, bus, dest = 0x20000, 0x30000, 0x40000, 0x50000
        m.put(holder + 8, 'Q', table)
        m.put(table, 'QQQ', 0x60000, 0xffff, 0x70000)
        for target in (0, dest):
            m.put(bus + 0x678, 'Q', target)
            m.call(0x4dce0a9, rdx=bus, RSI=holder, R14=1,
                   end=0x4dce0c1 if target else 0x4dce7a9)
            self.assertEqual(m.reg('RAX'), target)
            self.assertEqual(m.reg('RCX'), table)
        # Skip YMM broadcasts. No input is read after addition to infer a source.
        m.call(0x4dce0cb, table, RBX=16, end=0x4dce0cf)
        self.assertEqual(m.reg('RCX'), 0x70000)
        self.assertEqual(m.reg('RAX'), dest)
        self.assertEqual(self.ins(0x4dce0f7), ('vfmadd213ps', 'ymm1, ymm0, ymm2'))
        self.assertEqual(self.ins(0x4dce805), ('vaddps', 'ymm0, ymm2, ymm1'))
        self.assertEqual(self.ins(0x4dce40a), ('vfmadd213ps', 'ymm5, ymm2, ymmword ptr [rax]'))

    def test_masked_downstream_link(self):
        m, link = self.m, 0x20000
        for src, dst in [(2, 2), (0, 2), (2, 0), (1, 1)]:
            m.put(link, 'QQ', src, dst)
            m.call(0x4e5a008, R8=link, R13=1, end=0x4e59fc0 if src & 2 else 0x4e59fd3)
            m.call(0x4e5a04e, R8=link, R12=1, end=0x4e5a058 if dst & 2 else 0x4e5a06d)


if __name__ == '__main__':
    unittest.main()
