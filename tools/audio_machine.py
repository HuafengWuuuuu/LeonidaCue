"""Selected unmodified audio instructions against synthetic slots, no running game."""
import struct
from audio_index import Game
from unicorn import Uc, UC_ARCH_X86, UC_MODE_64
from unicorn import x86_const

class AudioMachine:
    # Simulated memory is disjoint from the read-only PE mapping.
    def __init__(self, image, pages):
        self.cpu=Uc(UC_ARCH_X86,UC_MODE_64)
        self.base=image.base
        self.cpu.mem_map(0x10000,0x100000)
        for page in {r&~4095 for r in pages}:
            self.cpu.mem_map(self.base+page,4096)
            pos=image.offset(page)
            self.cpu.mem_write(self.base+page,image.m[pos:pos+4096])

    def put(self,address,fmt,*values):
        self.cpu.mem_write(address,struct.pack('<'+fmt,*values))

    def get(self,address,fmt='I'):
        return struct.unpack('<'+fmt,self.cpu.mem_read(address,struct.calcsize('<'+fmt)))[0]

    def reg(self,name):
        return self.cpu.reg_read(getattr(x86_const,'UC_X86_REG_'+name))

    def call(self,start,rcx=0,rdx=0,end=None,*,limit=500,**args):
        stop=self.base+end if end is not None else 0x10100
        self.put(0x10f008,'Q',stop)
        for name,value in dict(RSP=0x10f008,RCX=rcx,RDX=rdx,**args).items():
            self.cpu.reg_write(getattr(x86_const,'UC_X86_REG_'+name),value)
        self.cpu.emu_start(self.base+start,stop,count=limit)
        if self.reg('RIP')!=stop:raise AssertionError((hex(start),hex(self.reg('RIP'))))
        return self.reg('RAX')
