"""Offline checks of bounded radio branches in the local 1.0.2.1 image.
Synthetic operands only. Stop before indirect calls. Never launch the game.
"""
from pathlib import Path
import hashlib
import mmap
import struct
import sys

sys.path.insert(0, 'build/emulator')
from unicorn import Uc, UC_ARCH_X86, UC_MODE_64
from unicorn.x86_const import (UC_X86_REG_RSP, UC_X86_REG_RIP, UC_X86_REG_RAX,
                               UC_X86_REG_RCX, UC_X86_REG_RBX, UC_X86_REG_RSI,
                               UC_X86_REG_RDI)

GAME = Path(r'E:\Game\Grand Theft Auto VI\game_scarlett_master.exe')
SHA = 'e95020b2fa4a721db3df59fdeCF75621730ac559d8835252f6c3b658d5a08993'.lower()


def run():
    cpu = Uc(UC_ARCH_X86, UC_MODE_64)
    with GAME.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as img:
        if hashlib.sha256(img).hexdigest() != SHA:
            raise RuntimeError('Unverified image. Check version and offsets first.')
        def num(pos, fmt='I'):
            return struct.unpack_from('<' + fmt, img, pos)[0]
        pe = num(60)
        base = num(pe+48, 'Q')
        table = pe + 24 + num(pe+20, 'H')
        for page in (0x4c07000, 0x58cb000, 0xdcd000, 0x4fd4000, 0x2432000):
            raw, = [num(p+20) + page - num(p+12)
                    for p in range(table, table + num(pe+6, 'H') * 40, 40)
                    if num(p+12) <= page < num(p+12) + num(p+16)]
            cpu.mem_map(base+page, 4096)
            cpu.mem_write(base+page, img[raw:raw+4096])

    manager, obj, station, asset, output = 0x11000, 0x14000, 0x15000, 0x16000, 0x17000
    cpu.mem_map(0x10000, 0x10000)
    def put(p, v, size=8):
        cpu.mem_write(p, v.to_bytes(size, 'little'))
    def branch(begin, end, result=obj, arg=0, saved=manager):
        for reg, v in ((UC_X86_REG_RSP, 0x1e000), (UC_X86_REG_RAX, result),
                       (UC_X86_REG_RCX, 0), (UC_X86_REG_RBX, arg),
                       (UC_X86_REG_RSI, saved), (UC_X86_REG_RDI, 0)):
            cpu.reg_write(reg, v)
        cpu.emu_start(base+begin, base+end, count=48)
        assert cpu.reg_read(UC_X86_REG_RIP) == base+end, hex(begin)
        return cpu.reg_read(UC_X86_REG_RAX) & 255

    put(obj+0x1c0, station)
    put(station+0x360, asset)
    put(asset+8, 0x89290e4e, 4)
    for enabled in (0, 1):
        put(obj+0x3d7, enabled, 1)
        # First lookup resolved. Zero selects the fallback lookup via the manager.
        branch(0x4fd457a, 0x4fd4599 if enabled else 0x4fd4594)
        # Once resolved, station hash can be returned even with the flag cleared.
        branch(0x4c07ef4, 0x4c07f18, saved=output)
        assert int.from_bytes(cpu.mem_read(output, 4), 'little') == 0x89290e4e
        # false argument: control reaches the virtual call only with enabled=1.
        if enabled:
            branch(0x4c07f33, 0x4c07f56)
            branch(0x58cbd8f, 0x58cbda3)
        else:
            assert branch(0x4c07f33, 0x4c07f5c) == 0
            assert branch(0x58cbd8f, 0x58cbd88) == 0
        assert branch(0x4c07f33, 0x4c07f5c, arg=1) == enabled
        assert branch(0x58cbd8f, 0x58cbd88, arg=1) == enabled

    # Candidate writer. The branch behavior alone does not identify its runtime receiver.
    for previous in (0, 1):
        for command, expected in ((0, previous), (1, 1), (2, 0), (3, previous)):
            put(obj+0x200, command, 4)
            put(obj+0x3d7, previous, 1)
            branch(0x24323a8, 0x24323cb, saved=obj)
            assert cpu.mem_read(obj+0x3d7, 1)[0] == expected
    put(obj+0x1d0, 0x18000)
    branch(0x24324ba, 0x24324cb, saved=obj)
    assert int.from_bytes(cpu.mem_read(obj+0x1c0, 8), 'little') == 0x18000

    # Isolate one retention path. Other branches can independently change the result.
    put(manager+0x1003, 1, 1)
    for previous in (0, 1):
        put(manager+0x1000, previous, 1)
        assert branch(0xdcd0c1, 0xdcd0ce) == previous
    print('PASS station lookup, hash, player/entity gates and conditional retention')


if __name__ == '__main__':
    run()
