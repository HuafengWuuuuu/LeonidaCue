using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Security.Cryptography;

internal sealed partial class Catalog {
    // DeflateStream buffers input. Deliver one byte per read so Position
    // points to the zlib trailer when the last DEFLATE block finishes.
    sealed class DeflateInput:MemoryStream {
        internal DeflateInput(byte[] packed):base(packed,2,packed.Length-2,false){}
        public override int Read(byte[] buffer,int offset,int count){
            return base.Read(buffer,offset,Math.Min(count,1));
        }
    }
    static int DecodePage(byte[] packed,byte[] page,out int used){
        Check(packed.Length>=6&&packed[0]==120&&packed[1]==218,"Unsupported table boundary");
        int end;
        using(var src=new DeflateInput(packed))
        using(var inflate=new DeflateStream(src,CompressionMode.Decompress)){
            used=0;
            int n;
            while(used<page.Length&&(n=inflate.Read(page,used,page.Length-used))>0)used+=n;
            end=2+(int)src.Position;
        }
        Check(used<=65536&&used>0,"Bad compressed page");
        uint a=1,b=0;
        for(int j=0;j<used;j++){a=(a+page[j])%65521;b=(b+a)%65521;}
        Check(end<=packed.Length-4&&packed[end]==(b>>8)&&packed[end+1]==(b&255)&&
              packed[end+2]==(a>>8)&&packed[end+3]==(a&255),"Bad audio table checksum");
        return end+4;
    }
    // Game build 1.0.2.1 stores the two tables in independently compressed pages.
    void Pages(MemoryStream dest,long cursor,int pages) {
        byte[] page=new byte[65537];
        for(int i=0;i<pages;i++) {
            Check(cursor>=0&&cursor<capacity,"Invalid audio offset");
            byte[] packed=Bytes(cursor,(int)Math.Min(66000,capacity-cursor));
            int used;
            int end=DecodePage(packed,page,out used);
            dest.Write(page,0,used);
            cursor+=(end+15)&~15;
        }
    }
    class Track {public uint id,wave,ms; public Span asset;}
    static uint Read(byte[] data,int i) {return BitConverter.ToUInt32(data,i);}
    Dictionary<uint,List<Track>> TrackTable() {
        var table=new Dictionary<uint,List<Track>>();
        var sounds=new Dictionary<uint,int>();
        byte[] stations,waves;
        using(var data=new MemoryStream()) {
            Pages(data,0x74e000,169);
            stations=data.ToArray();
            data.SetLength(0);
            Pages(data,0xb02000,147);
            data.Write(Bytes(0xcf68e0,0x30000),0,0x30000);
            Pages(data,0xd268e0,88);
            waves=data.ToArray();
        }
        using(var sha=SHA256.Create()) {
            Check(Hex(sha.ComputeHash(stations))=="2400fd0e19b1638d4762c53d0869b1c071c1356586077810979b19f81862ae08" &&
                  Hex(sha.ComputeHash(waves))=="6ee6638ac7f5b1ad308a6f6971500434b1f03272a02cf14daa3efe2ebd236a7d","Unsupported radio tables");
        }
        for(int i=0;i<Read(waves,0x962057);i++) {
            int p=0x96205b+8*i;
            sounds[Read(waves,p)]=(int)Read(waves,p+4)+8;
        }
        for(int i=0;i+16<=stations.Length;i++) {
            if(stations[i]!=15||BitConverter.ToUInt64(stations,i)!=0x000000aaaaaaaa0fUL)continue;
            uint index=Read(stations,i+12);
            if(index>=Read(stations,0x77c437))continue;
            int p;
            if(!sounds.TryGetValue(Read(stations,0x77c43b+8*(int)index),out p))continue;
            if(Read(waves,p)!=0x01000b08||waves[p+4]!=2)continue;
            var t=new Track{id=Read(stations,i+8),wave=Read(waves,p+31)&0x1fffffff,ms=Read(waves,p+15)};
            List<Track> group;
            if(!table.TryGetValue(t.wave,out group))table.Add(t.wave,group=new List<Track>());
            group.Add(t);
        }
        return table;
    }

    // Version-specific bank ranges for display only. Never authorize playback from a label.
    static bool News(long b){return b>=0x1c6263000L && b<=0x1d0dc6000L;}
    static string Station(long bank) {
        int p=(int)(bank>>12);
        if(p==0)return "电台";
        if(p>=0x1141c7&&p<=0x116a32)return "非洲乐行FM";
        if(p>=0x11d837&&p<=0x11e50b)return "乡村民谣电台";
        if(p>=0x124c9d&&p<=0x126d4f)return "Circoloco Records电台";
        if(p>=0x13c801&&p<=0x13d6e9)return "高傲FM";
        if(p>=0x1450e9&&p<=0x1479ad)return "脏南经典";
        if(p>=0x162d84&&p<=0x16c4a7)return "情感98.3";
        if(p>=0x170be3&&p<=0x17edbe)return "闪电FM";
        if(p>=0x183751&&p<=0x184db9)return "葛洛丽亚纳蓝调电台";
        if(p==0x187ed1)return "珍珠区狙击手";
        if(p>=0x195463&&p<=0x1a83cf)return "大宝贝FM";
        if(p>=0x1acfdd&&p<=0x1aff20)return "万花筒FM";
        if(p>=0x1b5037&&p<=0x1bdddf)return "雷奥奈达爵士电台";
        if(News(bank))return "新闻";
        if(p>=0x1d154d&&p<=0x1d3727)return "国王饮酒游戏";
        if(p>=0x1d3cda&&p<=0x1d6118)return "终结之篇";
        if(p>=0x1d6f0c&&p<=0x1da54f)return "操、婚、杀";
        if(p>=0x1dafac&&p<=0x1dc684)return "安全陷阱";
        if(p>=0x1dd25b&&p<=0x1de03e)return "罪恶城真实故事";
        if(p>=0x1e0b4a&&p<=0x1e6718)return "热浪电台";
        if(p==0x1e81b1)return "皆您电台";
        if(p==0x1f8435)return "卸妆";
        if(p>=0x1effb1&&p<=0x1f8d54)return "广告";
        if(p>=0x1fa57e&&p<=0x202108)return "大围栏FM";
        if(p>=0x2045eb&&p<=0x204d17)return "广告";
        if(p>=0x203186&&p<=0x20b222)return "交响乐FM";
        if(p>=0x20c389&&p<=0x212d85)return "步室106.6";
        if(p==0x213135)return "藏金窟电台";
        if(p>=0x21837b&&p<=0x22256b)return "卸妆";
        if(p>=0x223f60&&p<=0x23202a)return "V摇滚";
        if(p>=0x2391a4&&p<=0x24a588)return "罪恶城说唱电台";
        if(p>=0x24de7e&&p<=0x25f80a)return "罪恶城FM";
        if(p>=0x25fd5c&&p<=0x2642d9)return "洞若观火";
        if(p==0x264d72)return "全球FM";
        return "电台";
    }
}
