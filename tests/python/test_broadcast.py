import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from collections import defaultdict
from types import SimpleNamespace
from broadcast import FrameLog,StemIndex,radio_frame
from broadcast_filter import candidate, classify, read, write
import struct
import json
import os
import subprocess
import zlib


class TestRadio(unittest.TestCase):
    def test_four_fields(self):
        ix=StemIndex()
        ref=('radio','banter')
        key=(0x10a360f5,462336,48000,1)
        ix.add(key,ref,'banter',True)
        ix.add((key[0],630168,48000,1),('radio','other'),'news')
        ix.add((key[0],key[1],32000,1),('radio','slow'),'news')
        ix.add((key[0],key[1],48000,2),('music','stereo'),'music')
        entry=(407,1,33,37,key[0],0,2,64,326844)
        src=(326844,407,1,11,1,48000,462336,8192)+15*(0,)+(11,1,48000,462336)
        self.assertEqual(ix.resolve(entry,src),(key,'exact',[ref]))
        self.assertEqual(ix.resolve(entry,src[:-1]+(7,))[1],'format_mismatch')
        self.assertEqual(ix.resolve(entry[:-1]+(2,),src)[1],'stale_reference')
        ix.add(key,('music','collision'),'music')
        self.assertEqual(ix.resolve(entry,src)[1:], ('ambiguous',[]))

    def test_state(self):
        g=(0,0,0,1,2,0,0,13,14,0,0,0,1)
        state={'game':{(0,0):(100,g)},'radio':{(0,0):(100,(141,23,1,1,1))},
               'vehicle':{(2,0):(100,(1,1,0,1,13,13))},'station':{(7,0):(100,(23,13,20))}}
        def decision():return radio_frame(state,100)[0]
        self.assertEqual(decision(),'player_on')
        state['station'][7,0]=(100,(23,15,20))
        self.assertEqual(decision(),'station_conflict')
        state['game'][0,0]=(100,g[:-1]+(0,))
        state['vehicle'][2,0]=(100,(1,1,0,0,13,13))
        state['radio'][0,0]=(100,(141,23,1,1,0))
        self.assertEqual(decision(),'radio_off')
        state['game'][0,0]=(100,g[:4]+(0,)+g[5:])
        self.assertEqual(decision(),'no_player_car')
        self.assertEqual(radio_frame(state,500)[0],'missing_game')

    def test_wrong_control_and_track(self):
        def bits(v):return str(struct.unpack('<I',struct.pack('<f',v))[0])
        frame=dict(station='12',track='14',state='player_on',control='20',position_bits=bits(8),duration_bits=bits(90))
        sample=dict(owner_station='12',control='20',paused='0')
        def check():return candidate(frame,sample,('music','song'),{'0000000e':('song',90000)})
        self.assertEqual(check(),'player_link')
        sample['control']='21'
        self.assertEqual(check(),'other_control')
        sample['control']='20'
        frame['track']='2'
        self.assertEqual(check(),'different_track')


    def test_repeated_station_and_effects(self):
        with TemporaryDirectory() as tmp:
            root=Path(tmp)
            frames=FrameLog()
            def bits(v):return struct.unpack('<I',struct.pack('<f',v))[0]
            for t in range(0,450,50):
                state=defaultdict(dict)
                on=int(t not in (100,350))
                state['game'][0,0]=(t,(0,0,0,1,2,0,0,13,14,bits(t/1000),bits(90),0,on))
                state['radio'][0,0]=(t,(141,23,1,1,on))
                state['vehicle'][2,0]=(t,(1,1,0,on,13,13))
                state['station'][7,0]=(t,(23,13,20))
                state['emitter'][1,0]=(t,(0,0,0,1,13,13))
                if t==250:state['station'][8,0]=(t,(24,15,20))
                if t!=100:
                    for node,ctrl in [(1,20),(2,19)]:
                        src=(2,407,1,11,1,48000,462336,8192,t*48)+6*(0,)+(ctrl,255,0)+5*(0,)+(11,1,48000,462336)
                        state['source'][node,0]=(t,src)
                        state['entry'][node,0]=(t,(407,1,33,37,111,0,2,64,2))
                frames.record(SimpleNamespace(state=state),t)
            frames.write(lambda *args:write(root,*args))
            write(root,'sources','node generation layout stream matches_or_candidates positive_input',
                  [(1,2,37,111,[('music','song')],[]),(2,2,37,111,[('radio','other')],['RadioDjSc_1']),
                   (3,2,97,222,'',['SFX Mix']),(4,2,2,333,[('npc','n')],['Speech']),
                   (5,2,37,112,'',['RadioDjSc_3'])])
            write(root,'exact_stems','node generation stream samples rate channels decision',
                  [(n,2,'0000006f',462336,48000,1,'exact') for n in [1,2]])
            summary=classify(root,{'0000000e':('song',90000)})
            self.assertEqual(summary['candidates'],2)
            self.assertEqual(summary['all_sources']['sfx_route_only'],1)
            self.assertEqual(summary['all_sources']['unmapped_target_route'],1)
            self.assertEqual([r['first_ms'] for r in read(root,'player_windows')],['50','200'])
            self.assertEqual({r['node'] for r in read(root,'subtitle_candidates')},{'1','4'})
            self.assertEqual(next(read(root,'radio_origin'))['matching_car_frames'],'7')
            states={r['ms']:r['decision']for r in read(root,'player_evidence')if r['node']=='1'}
            self.assertEqual(states['150'],'waiting_progress')
            self.assertEqual(states['250'],'unverified_owner')
            self.assertEqual(states['350'],'radio_off')


ROOT = Path(__file__).resolve().parents[2]
PROBE = r"""
using System;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Reflection;

static class CatalogProbe {
    static int Main(string[] args){
        Console.OutputEncoding=System.Text.Encoding.UTF8;
        const BindingFlags instance=BindingFlags.Instance|BindingFlags.NonPublic;
        const BindingFlags statics=BindingFlags.Static|BindingFlags.NonPublic;
        string mode=args[0], path=args[1];
        var type=typeof(Catalog);
        try{
            if(mode=="pages"){
                var catalog=new Catalog();
                using(var file=File.OpenRead(path))
                using(var map=MemoryMappedFile.CreateFromFile(file,null,0,MemoryMappedFileAccess.Read,
                    HandleInheritability.None,true))
                using(var result=new MemoryStream()){
                    type.GetField("capacity",instance).SetValue(catalog,file.Length);
                    type.GetField("map",instance).SetValue(catalog,map);
                    try{
                        type.GetMethod("Pages",instance).Invoke(catalog,new object[]{result,0L,Int32.Parse(args[2])});
                        File.WriteAllBytes(args[3],result.ToArray());
                    }finally{
                        var view=type.GetField("view",instance).GetValue(catalog) as IDisposable;
                        if(view!=null)view.Dispose();
                    }
                }
            }else{
                type.GetField("root",statics).SetValue(null,path);
                if(mode=="ini")
                    Console.Write((string)type.GetMethod("ManualPath",statics).Invoke(null,null));
                else if(mode=="json")
                    Console.Write((string)type.GetMethod("VodkaPath",statics).Invoke(null,new object[]{path}));
                else
                    Console.Write(TextFile.ReadLine(Path.Combine(path,"game-dir.txt")));
            }
            return 0;
        }catch(TargetInvocationException e){
            if(e.InnerException is InvalidDataException)return 2;
            throw;
        }
    }
}
"""


@unittest.skipUnless(os.name == "nt", "requires Windows .NET Framework")
class TestCatalogPages(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temporary = TemporaryDirectory()
        cls.addClassCleanup(temporary.cleanup)
        cls.directory = Path(temporary.name)
        source = cls.directory / "CatalogProbe.cs"
        source.write_text(PROBE, encoding="utf-8")
        cls.exe = cls.directory / "CatalogProbe.exe"
        compiler = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
        subprocess.run([str(compiler), "/nologo", "/platform:x64", "/codepage:65001",
                        "/main:CatalogProbe", "/r:System.Web.Extensions.dll",
                        "/r:System.IO.Compression.dll", f"/out:{cls.exe}", str(source),
                        *map(str, sorted((ROOT / "src/catalog").glob("*.cs")))], check=True)

    def read_pages(self, packed, pages, expected=None):
        source = self.directory / "audio.rpf"
        output = self.directory / "pages.bin"
        source.write_bytes(packed)
        result = subprocess.run([self.exe, "pages", source, str(pages), output], capture_output=True)
        self.assertEqual(result.returncode, 2 if expected is None else 0, result.stderr)
        if expected is not None:
            self.assertEqual(output.read_bytes(), expected)

    def test_consumes_the_real_trailer_and_accepts_exact_eof(self):
        first = bytes(range(256)) * 256
        second = "尾页".encode() * 20
        frame = zlib.compress(first, 9)
        padded = frame + bytes((-len(frame)) % 16)
        self.read_pages(padded + zlib.compress(second, 9), 2, first + second)

    def test_rejects_wrong_trailer_even_with_matching_checksum_later(self):
        frame = zlib.compress(b"catalog page" * 512, 9)
        self.read_pages(frame[:-4] + b"\0" * 4 + frame[-4:] + bytes(66000), 1)
        self.read_pages(frame[:-1], 1)
        self.read_pages(zlib.compress(b"A" * 65537, 9), 1)

    def test_path_hints_accept_wide_and_legacy_chinese_text(self):
        game = r"E:\游戏目录\罪城"
        files = {
            "ini": ("LeonidaCue.ini", "[LeonidaCue]\r\n; 注释\r\nGameDir=" + game),
            "json": ("launcher-config.json", json.dumps({"paths": {"gameDir": game}}, ensure_ascii=False)),
            "txt": ("game-dir.txt", game + "\r\nignored"),
        }
        for codec, bom in (("utf-8", b""), ("utf-8-sig", b""), ("gbk", b""),
                           ("utf-16-le", b"\xff\xfe"), ("utf-16-be", b"\xfe\xff")):
            for mode, (name, content) in files.items():
                with self.subTest(mode=mode, codec=codec):
                    (self.directory / name).write_bytes(bom + content.encode(codec))
                    result = subprocess.run([self.exe, mode, self.directory], capture_output=True, check=True)
                    self.assertEqual(result.stdout.decode("utf-8-sig"), game)


if __name__=='__main__':unittest.main()
