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
                                      0x4f5f2f0,0x65f4730,0x4ef17e0,0x4da9610,0x4dccaf0,0x4eef150,0x4fc21d0,0x65b23b0,0x4eee340,0x4dcbb80,0x4dcd540,0x7aa4e,0x4e627f0,0x43aa230,0x67671c0,0x4ee95f0,0x78560,0x4eef280,0x65f5010,0x4e4c9d0)}:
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
    # Invoke original edge table, mixer index and name conversion routines.
    put(base+0xa924088,'Q',0x80000)
    put(0x80014,'IQ',18,0x90000)
    for i in range(18):
        addr=call(0x4dccaf0,i)
        assert addr==0x90000+i*0x820 and call(0x4eef150,0x90000,addr)==i
    assert call(0x4dccaf0,18)==0
    for i in [0,1,37,4095]:
        call(0x4dccae0,i)
        link=em.reg_read(UC_X86_REG_RAX)
        assert link==base+0x9ac81c0+i*32 and call(0x4eee340,link)==i
    assert call(0x4dccae0,4096)==0
    assert call(0x4dcbb80,0x60000,0x60000+0x600*25)==25
    def raw(rva):
        return next(o+rva-v for _,_,v,n,o in sections if v<=rva<v+n)
    # Check original 7aa4e buffer binding with one selected channel.
    put(0x30000+0x5fa,'H',1)
    put(0x40000+8,'HH',13,37)
    call(0x7aa4e,0,stop=0x7aa64,RSI=0x30000,RBX=0x40000)
    assert get(0x30000+0x5f4)==37
    # Engine ring offsets, including a boundary crossing and missing delay.
    for cursor in range(0,4608,256):
        assert call(0x4dcd540,0x50000,cursor,R8=256)==0x50000+2*((cursor-256)%4608)
    assert call(0x4dcd540,0x50000,0,R8=65535)==0
    def f32(rva):
        return struct.unpack_from('<f',image,raw(rva))[0]
    assert f32(0x4dcd4d1+0x138e483)==32767.
    assert f32(0x4e5e6ae+0x12fb84a)==1/256
    assert abs(f32(0x4dce037+0x11f8edd)-1e-5)<1e-11
    print('PASS native channel selection, delay ring arithmetic and mixer constants')
    for name,lea,store,slot in [
        ('ScannerPos',0x5cb2848,0x5cb288f,0xaa36930),
        ('ScannerFE',0x5cb2994,0x5cb29cb,0xaa3692e)]:
        assert image[raw(lea):raw(lea)+3]==bytes.fromhex('488d15')
        off=raw(lea+7+struct.unpack_from('<i',image,raw(lea)+3)[0])
        assert image[off:off+len(name)+1]==name.encode()+b'\0'
        assert image[raw(store):raw(store)+3]==bytes.fromhex('668905')
        assert store+7+struct.unpack_from('<i',image,raw(store)+3)[0]==slot
    for name in ('ScannerPos','ScannerFE','Speech','Radio','Spatial_Reverb','SFX Mix','Filtered Bandpass'):
        em.mem_write(0x80080,name.encode()+b'\0')
        print(name,hex(call(0x4fc21d0,0x80080)),hex(call(0x4fc2270,0x80080)))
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
    put(0x1e030,'QQQQQQ',0,0,3,0xffff,0x41100,0x41108)
    call(0x4eef1e0,0x41200,17,R8=12,R9=2)
    assert get(0x41214,'H')==3 and get(0x41218,'I')==17+(12<<16)+(1<<24)
    call(0x4e4c9d0,3)
    assert em.reg_read(UC_X86_REG_RAX)==base+0x9ab81c0+3*64
    print('PASS native downstream bus link and gain table index')
    # Node table branches and two additional decoder families.
    tab=0x67671c0
    assert [tab+i for i in struct.unpack_from('<5i',image,raw(tab))]==[
        0x4eef335,0x4eef2a1,0x4eef31f,0x4eef2c9,0x4eef34b]
    for table,entry in [(0x65f4fc0,0x4e627f0),(0x65f4f30,0x43aa230)]:
        assert get(base+table+0x50,'Q')==base+entry
        put(d,'Q',base+table)
        put(d+0x1c,'I',4096)
        put(d+0x44,'IQ',1,ring)
        put(ring,'IIII',0,2000,2000,0)
        call(entry,d,900)
        assert (get(ring),get(ring+8))==(1800,200)
    print('PASS node switch and two small decoder read paths')
    put(v,'Q',0)
    put(c+0x30,'Q',0x41000)
    put(0x41008,'H',48000)
    put(0x4101c,'B',5)
    call(0x78560,v,c,stop=0x78591)
    assert [em.reg_read(reg) for reg in (UC_X86_REG_ECX,UC_X86_REG_EDX,UC_X86_REG_R8D)]==[5,1,48000]
    from survey import single,stem,directory
    b=0x114d74000
    em.mem_write(adat,m[b:b+u(m,b+12)])
    put(r+0x40,'Q',adat+32)
    put(c+0x50,'HH',1,1)
    assert call(0x4ee8580,c)==stem(b)[0]
    left,right=0x66475e000,0x667124000
    assert directory(left)==directory(right)
    assert [a for a in (left,right) for key,_ in single(a)
            if key[1:]==(99,271643758,92493,48000,16384)]==[left]
    print('PASS factory arguments, native 0x25 stream lookup and colliding directory keys')
if __name__=='__main__':
    run()
