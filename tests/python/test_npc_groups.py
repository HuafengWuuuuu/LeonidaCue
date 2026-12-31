"""Run the local game's AI conversation membership checks with synthetic entities."""
import lc_paths as lc
import math
import struct
import unittest
from audio_machine import AudioMachine, Game

MANAGER, POOL, FLAGS, PEOPLE = 0x20000, 0x30000, 0x31000, 0x40000
TABLE, DESCRIPTORS, COMPONENTS = 0x50000, 0x60000, 0x70000
EMPTY = 0x1ffff


def slot(i):
    return MANAGER + 0x14d0 + 0x420 * i


def ped(i):
    return PEOPLE + i * 0x200


def handle(i):
    return 0x40000 | i


class ConversationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.image = Game()

    def setUp(self):
        m = self.m = AudioMachine(self.image, (
            0x1ee510, 0x50add80, 0xf19b10, 0x51c4110, 0x31ff90,
            0x4c07e40, 0x5009180, 0x4dd30b0, 0x4dd9c70, 0x51dc3c0,
            0x5216f80, 0x4da31b0, 0x2a942f0))
        # No other threads in this test. Only replace the lock and unlock.
        for rva in (0x4b40, 0x4d9dab0):
            m.cpu.mem_map(m.base + (rva & ~4095), 4096)
            m.cpu.mem_write(m.base + rva, b'\xc3')
        for page in (0xabb6000, 0xabbe000, 0x758f000, 0x7bc8000, 0xab73000):
            m.cpu.mem_map(m.base + page, 4096)
        m.put(m.base + 0xabb6918, 'Q', POOL)
        m.put(POOL, 'QI', PEOPLE, 0x200)
        m.put(POOL + 0x28, 'QI', FLAGS, 1)
        for i in range(6):
            m.put(FLAGS + i*4, 'I', 0x40001)
        for i in range(16):
            self.members(i)
        self.members(0, 1, 2, 3)
        self.members(15, 4, 5)

    def members(self, i, *ids):
        for j in range(3):
            self.m.put(slot(i) + 0x70 + 12*j, 'II',
                       handle(ids[j]) if j < len(ids) else EMPTY, j)

    def lookup(self, i):
        return self.m.call(0x1ee510, MANAGER, ped(i), limit=3000)

    def together(self, a, b):
        return bool(self.m.call(0x1ee4e0, MANAGER, ped(a), R8=ped(b), limit=3000) & 255)

    def test_parties(self):
        for i in range(6):
            self.assertEqual(self.lookup(i), [0, slot(0), slot(0), slot(0), slot(15), slot(15)][i])
            for j in range(6):
                self.assertEqual(self.together(i,j), bool(i and j and (i<=3)==(j<=3)), (i,j))

    def test_handle_reuse(self):
        for flags in (0x40000, 0x60001):
            self.m.put(FLAGS + 3*4, 'I', flags)
            self.assertFalse(self.together(1,3))
            self.assertEqual(self.lookup(3), 0)
            self.assertTrue(self.together(2,1))

    def test_cached_pointer(self):
        m = self.m
        m.put(m.base+0xabbeecc, 'I', 32)
        m.put(m.base+0xabbeed8, 'Q', TABLE)
        m.put(m.base+0xabbeee8, 'Q', DESCRIPTORS)
        m.put(DESCRIPTORS+0x110, 'QQ', COMPONENTS, 256)
        m.put(ped(2)+0x9c, 'I', 0x60002)
        m.put(TABLE+2*(2*32+17), 'H', 1)
        component = COMPONENTS+256
        m.put(component+8, 'Q', ped(2)|3)
        m.call(0x31ff90, component, slot(0))
        self.assertEqual(self.lookup(2), slot(0))
        self.members(0, 1, 3)
        self.members(7, 2, 4)
        self.assertEqual(self.lookup(2), slot(7))
        self.assertFalse(self.together(2,1))
        self.members(7)
        self.assertEqual(self.lookup(2), 0)

    def test_role_order(self):
        for j, idx in enumerate((2,0,1)):
            self.m.put(slot(0)+0x74+12*j, 'I', idx)
            self.assertEqual(self.m.call(0x51c4110, slot(0)+0x70, j), ped(idx+1))

    def speech_fixture(self):
        m = self.m
        # Synthetic thread already owns the query lock.
        from unicorn.x86_const import UC_X86_REG_GS_BASE
        m.cpu.reg_write(UC_X86_REG_GS_BASE, 0x80000)
        m.put(0x80058, 'Q', 0x80100)
        m.put(0x80100, 'Q', 0x81000)
        m.put(m.base+0x7bc8568, 'Q', 0x85000)
        m.put(0x81000+0x1438, 'QB', 0x85000, 1)
        m.put(m.base+0xabbeecc, 'I', 32)
        m.put(m.base+0xabbeed8, 'Q', TABLE)
        m.put(m.base+0xabbeee8, 'Q', DESCRIPTORS)
        m.put(DESCRIPTORS+0x90, 'QQ', COMPONENTS, 256)
        m.put(m.base+0x758fc30, 'Q', 0x90000)
        m.put(0x90000, 'QI', 0x91000, 8)
        m.put(0x90028, 'QI', 0x92000, 1)
        m.put(m.base+0xab73aa0, 'Q', 0xb0000)
        m.put(m.base+0xab73a88, 'I', 0x200)
        m.put(0xb8ab8, 'Q', 0xc0000)
        for i in (1, 3, 4):
            obj = 0xa0000 + 0x2000*i
            m.put(ped(i)+0x9c, 'I', 0x60000+i)
            m.put(TABLE+2*(i*32+9), 'H', i)
            m.put(COMPONENTS+256*i+0x60, 'Q', obj)
            m.put(obj, 'Q', 0x93000)
            m.put(0x93160, 'Q', m.base+0x504c120)
            m.put(obj+0x148, 'QH', obj+0x200, 1)
            m.put(obj+0x176, 'B', 8)
            m.put(obj+0x200, 'IH', 0xe41402ca, i)
            m.put(0x92000+4*i, 'I', 1)
            m.put(0x91000+8*i, 'Q', obj+0x300)
            m.put(obj+0x378, 'QH', obj+0x400, 1)
            m.put(obj+0x400, 'Q', obj+0x500)
            m.put(obj+0x500+0x2ac, 'B', 2)
            m.put(obj+0x500+0x1c8, 'Q', obj+0x900)
            m.put(obj+0x900+0xa3c, 'I', 0x1234)
            m.put(obj+0x900+0x1c8, 'IHB', 100+i, i, 0)
            m.put(0xb6208+4*i, 'I', 100+i)
            m.put(0xc0000+0x200*i+0x126, 'H', 40+i)

    def speech_node(self, i):
        m = self.m
        component = m.call(0x5009180, m.get(ped(i)+0x9c))
        outer = m.call(0x51dc3c0, component, 1)
        request = m.get(outer+0x1c8, 'Q')
        voice = m.call(0x5216f80, request)
        if not voice:
            return None
        # Only the verified node-index load. Do not run the parameter setter.
        m.call(0x2a9433d, RAX=voice, end=0x2a94344)
        return m.reg('ECX')

    def test_equal_context_different_nodes(self):
        self.speech_fixture()
        self.assertTrue(self.together(1,3))
        self.assertFalse(self.together(1,4))
        contexts = [self.m.call(0x4c07e40, ped(i)) for i in (1,3,4)]
        self.assertTrue(contexts[0] and len(set(contexts)) == 1)
        self.assertEqual([self.speech_node(i) for i in (1,3,4)], [41,43,44])
        self.m.put(0xb6208+4*4, 'I', 105)
        self.assertIsNone(self.speech_node(4))

    def test_spatial_observer_caller_and_node(self):
        import re
        g = self.image
        code = (lc.PROJECT / 'src/ped_position.hpp').read_text(encoding='utf8')
        offsets = (lc.PROJECT / 'src/game_offsets.hpp').read_text(encoding='utf8')
        ped_offsets = re.search(r'namespace ped \{([^}]+)\}', offsets)
        self.assertIsNotNone(ped_offsets)
        rvas = dict(re.findall(r'\b(\w+) = (0x[0-9a-f]+);', ped_offsets[1]))
        target = re.search(r'\btarget=game_offsets::ped::(\w+)', code)
        self.assertIsNotNone(target)
        guards = re.findall(r'matches\((?:(target)|game_offsets::ped::(\w+)),\{([^}]+)\}', code)
        self.assertEqual(len(guards),4)
        for alias, name, text in guards:
            rva = int(rvas[target[1] if alias else name], 16)
            expected = bytes(int(v,0) for v in text.split(','))
            p = g.offset(rva)
            self.assertEqual(g.m[p:p+len(expected)], expected)
        m = AudioMachine(g, (0x147eb9b,0x14818a4,0x4dad4b0,0x4dae34b,0x4fffba0))
        bp, owner, work = 0x20000, 0x40000, 0x50000
        m.cpu.mem_map(m.base+0x9e50000,4096)
        m.put(owner+0x100,'Q',work)
        m.call(0x147eb9b, RBP=bp, RBX=owner, end=0x147eba2)
        m.call(0x14818a4, RBP=bp, end=0x14818ab)
        ctx=m.reg('R14')
        m.call(0x1481910, RBP=bp, end=0x1481917)
        m.call(0x1481920, RBP=bp, end=0x4dad4b0)
        self.assertEqual(m.get(m.reg('RSP'),'Q'),m.base+0x148193b)
        self.assertEqual((m.reg('RDX'),m.reg('R8')),(ctx,work))
        self.assertEqual(m.get(ctx+0x6d8,'Q'),owner)
        # Mixer reads three spatial components from the passed context.
        m.put(ctx+0x10,'4f',3,4,12,5)
        stop=next(g.instructions(0x4dae34b,15))[1]+0x4dae34b
        m.call(0x4dae34b, RDI=ctx, end=stop)
        self.assertEqual(struct.unpack('<4f',m.reg('XMM12').to_bytes(16,'little')),(3,4,12,5))
        m.put(owner+0x21c,'H',77)
        m.put(owner+0x232,'H',111)
        m.call(0x1481b8b,R12=owner,end=0x1481b94)
        self.assertEqual(m.reg('ECX'),77)
        m.call(0x4fffc80,RDI=owner,end=0x4fffc88)
        self.assertEqual(m.reg('R8'),111)

    def test_ungrouped_voice_position_source(self):
        # No active group for speaker 4. Resolve the voice through the
        # character alone, then run the native position-source selection.
        self.speech_fixture()
        self.members(15)
        self.assertEqual(self.lookup(4), 0)
        self.assertEqual(self.speech_node(4), 44)
        m = self.m
        voice = 0xc0000 + 4*0x200
        self.assertEqual(m.reg('RAX'), voice)
        for page in (0x147e000, 0x1482000):
            m.cpu.mem_map(m.base+page, 4096)
            off = self.image.offset(page)
            m.cpu.mem_write(m.base+page, self.image.m[off:off+4096])
        m.cpu.mem_map(m.base+0x9e2f000, 4096)
        params = 0xd0000
        m.put(m.base+0xab73a88, 'II', 0x200, 0x700)
        m.put(0xb8ac0, 'Q', params)
        m.put(voice+0x7e, 'B', 0)
        m.put(voice+0xd4, 'HH', 2, 1)
        m.put(voice+0xe0, 'H', 6)
        parent = 0xc0000 + 6*0x200
        m.put(parent+0xd4, 'H', 3)
        m.put(parent+0xe0, 'H', 0xffff)
        for i in (1, 2, 3):
            for frame in (0, 1):
                m.put(params+i*0x700+0x398+frame*0xa0, '3f', i*10+frame, 12, 7)

        def source(frame):
            m.put(m.base+0x9e2fecc, 'I', frame)
            # Stop before the emulator's three-operand AVX shuffle.
            m.call(0x147e7eb, voice, RBP=0xf0000, end=0x147e947)
            x = struct.unpack('<f', struct.pack('<I', m.reg('XMM1') & 0xffffffff))[0]
            yz = struct.unpack('<ff', struct.pack('<Q', m.reg('XMM0') & 0xffffffffffffffff))
            return x, *yz

        # The same playback node may select a parent, secondary or local
        # parameter block. Reading only the local block would be incorrect.
        for i in (3, 2, 1):
            m.put(params+i*0x700+0x63b, 'B', 4)
            for frame in (0, 1):
                self.assertEqual(source(frame), (i*10+frame, 12, 7))
        m.put(0xb6208+4*4, 'I', 105)
        self.assertIsNone(self.speech_node(4))

    def test_nearest_party_proposal(self):
        # Mod policy example, not an assertion about the game's subtitle policy.
        # Player at x=31. Group A straddles a sector boundary. Group B has
        # the closer *speaker*, but A's listener is closer than either speaker.
        self.speech_fixture()
        m = self.m
        for i, x in enumerate((31, 32, 36, 38, 34, 37)):
            sector, local = divmod(x, 32)
            m.put(ped(i)+0x70, 'fffhh', local, 0, 0, sector, 0)
        scale = struct.unpack_from('<4f',self.image.m,self.image.offset(0x6159c90))
        self.assertEqual(scale, (32.,32.,0.,0.))

        def position(i):
            x,y,z,sx,sy = struct.unpack('<fffhh',m.cpu.mem_read(ped(i)+0x70,16))
            return (x+scale[0]*sx, y+scale[1]*sy, z)

        def choose(active):
            # Input is the set of independently verified NPC playback nodes.
            speakers = {i:self.speech_node(i) for i in (1,3,4)}
            parties = {self.lookup(i) for i,node in speakers.items() if node in active}
            parties.discard(0)
            distances = {group:min(math.dist(position(0),position(j))
                                   for j in range(1,6) if self.lookup(j)==group)
                         for group in parties}
            if not distances:
                return set()
            best = min(distances.values())
            winners = [group for group in parties if distances[group]==best]
            if len(winners)!=1:
                return set()
            return {node for i,node in speakers.items()
                    if node in active and self.lookup(i)==winners[0]}

        self.assertEqual(choose({43,44}), {43})
        self.assertEqual(choose({41,43,44}), {41,43})
        self.assertEqual(choose({44}), {44})
        self.assertEqual(choose(set()), set())
        m.put(ped(0)+0x70, 'fffhh', 2,0,0,1,0)
        self.assertEqual(choose({43,44}), {44})

    def test_slot_selection(self):
        for i in range(16):
            self.assertEqual(self.m.call(0xf19b10,MANAGER), slot(i))
            self.m.put(slot(i)+8, 'I', 1)
        self.assertEqual(self.m.call(0xf19b10,MANAGER), 0)
        self.m.put(slot(3)+8, 'I', 0)
        self.m.put(slot(3)+0x1e1, 'B', 1)
        self.assertEqual(self.m.call(0xf19b10,MANAGER), 0)
        self.m.put(slot(3)+0x1e1, 'B', 0)
        self.assertEqual(self.m.call(0xf19b10,MANAGER), slot(3))


if __name__ == '__main__':
    unittest.main()
