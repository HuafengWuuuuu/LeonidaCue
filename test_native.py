"""Offline x64 micro-tests on the installed 1.0.2.1 image. No host execution of game code.
Only synthetic objects and selected code pages exist inside the emulator.
"""
from pathlib import Path
import sys, struct, mmap
sys.path.insert(0,'build/emulator')
from unicorn import Uc,UC_ARCH_X86,UC_MODE_64
from unicorn.x86_const import *
from voice_map import streams, m, u

def run():
    with open(r'E:\Game\Grand Theft Auto VI\game_scarlett_master.exe','rb') as file:
        image=mmap.mmap(file.fileno(),0,access=mmap.ACCESS_READ)
    pe=u(image,60)
    base=struct.unpack_from('<Q',image,pe+48)[0]
    assert base==0x140000000
    sections=[struct.unpack_from('<8s4I',image,pe+24+struct.unpack_from('<H',image,pe+20)[0]+40*i)
              for i in range(struct.unpack_from('<H',image,pe+6)[0])]
    em=Uc(UC_ARCH_X86,UC_MODE_64)
    for page in {x&~4095 for x in (0x4ee8580,0x4e646a0,0x4d9fae0,0x55945f0,0x524edb,
                                      0x4f5f2f0,0x65f4730,0x4ef17e0,0x4da9610)}:
        offset,=[raw+page-rva for _,_,rva,size,raw in sections if rva<=page<rva+size]
        em.mem_map(base+page,4096)
        em.mem_write(base+page,image[offset:offset+4096])
    em.mem_map(base+0xa924000,4096)
    em.mem_map(base+0x9af2000,4096)
    em.mem_map(0x10000,0x100000)
    def put(addr,kind,*args):
        em.mem_write(addr,struct.pack('<'+kind,*args))
    def get(addr,kind='I'):
        return struct.unpack('<'+kind,em.mem_read(addr,struct.calcsize('<'+kind)))[0]
    def call(start,arg,edx=0,stop=None,**regs):
        end=base+stop if stop else 0x1f000
        put(0x1e008,'Q',end)
        for name,val in dict(RSP=0x1e008,RCX=arg,RDX=edx,**regs).items():
            em.reg_write(globals()['UC_X86_REG_'+name],val)
        em.emu_start(base+start,end,count=500)
        assert em.reg_read(UC_X86_REG_RIP)==end
        return em.reg_read(UC_X86_REG_EAX)
    v,d,c,bank,r,adat=0x20000,0x30000,0x40000,0x50000,0x60000,0x70000
    put(base+0x9af29f8,'QII',v,1280,0x300)
    assert call(0x4da9610,5)==v+5*0x300
    put(base+0xa9246e8,'Q',bank)
    put(bank+0x868+8,'Q',r)
    put(r+0x30,'QQQ',adat,0,adat+16)
    for b in (0xf2ee000,0x30ed72000,0x306966000):
        em.mem_write(adat,m[b:b+u(m,b+12)])
        seen=0
        for i,h,*_ in streams(b):
            put(c+0x50,'HH',1,i)
            assert call(0x4ee8580,c)==h
            seen+=1
        print('native stream keys',hex(b),seen)
    put(v,'Q',d)
    put(v+0xd0,'Q',c)
    put(v+0x18,'II',4096,0)
    put(v+0xc8,'BB',1,1)
    put(v+0x113,'B',1)
    put(v+0x26,'HB',32000,1)
    put(d,'Q',base+0x65f4730)
    put(d+0x10c,'I',11520)
    ring=d+0x140
    put(d+0x134,'IQ',1,ring)
    put(c+0x48,'Q',c+0x100)
    put(c+0x68,'I',3)
    put(c+0x100,'HHH',21,22,23)
    assert call(0x4ef17e0,v)==21
    # Run the real prefill branch to its virtual fill call, then supply the
    # decoded-byte count directly to the native writer (no XApu device).
    call(0x4f5f2f0,v,stop=0x4f5f357)
    assert em.reg_read(UC_X86_REG_RCX)==d and get(get(d,'Q')+0x28,'Q')==base+0x4e641f0
    call(0x4e646a0,d+0x100,1920)
    assert get(ring)==get(v+0x1c)==0 and get(ring+4)==get(ring+8)==1920
    assert call(0x55945f0,d)==960
    print('prefill: write 1920, read 0, relative 0')
    put(v+0xc9,'B',0)
    put(0x18068,'Q',d)
    def mix(target):
        available=call(0x55945f0,d)
        call(0x524edb,0,stop=0x524f16,RBX=0x18000,R13=v,R12=target,RAX=available)
        return get(v+0x1c),get(ring),get(ring+8)
    assert mix(960)==(960,1920,0)
    print('consume: read 1920, relative 960')
    call(0x4e646a0,d+0x100,320)
    assert mix(1920)==(1920,2240,0)
    print('starved: read delta 320, relative delta 960')
    call(0x4e646a0,d+0x100,9600)
    assert mix(6720)==(6720,320,0)
    assert call(0x4ef17e0,v)==22
    print('wrap: read 320, position includes origin')
if __name__=='__main__':
    run()
