using System;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Collections.Generic;
using System.Globalization;

internal sealed partial class Catalog {
    MemoryMappedFile map;
    MemoryMappedViewAccessor view;
    long start,capacity;
    // Limit the working set while walking large, sparse audio banks.
    long At(long p,int n) {
        Check(n>=0 && p>=0 && p<=capacity-n,"Invalid audio offset");
        if(view==null || p<start || p+n>start+view.Capacity) {
            if(view!=null)view.Dispose();
            start=p & ~65535L;
            view=map.CreateViewAccessor(start,Math.Min(32L<<20,capacity-start),MemoryMappedFileAccess.Read);
        }
        return p-start;
    }
    uint U(long p) {long o=At(p,4);return view.ReadUInt32(o);}
    ushort H(long p) {long o=At(p,2);return view.ReadUInt16(o);}
    ulong Q(long p) {long o=At(p,8);return view.ReadUInt64(o);}
    byte B(long p) {long o=At(p,1);return view.ReadByte(o);}
    int Read(long p,byte[] r,int i,int n) {long o=At(p,n);return view.ReadArray(o,r,i,n);}
    byte[] Bytes(long p,int n) {
        var r=new byte[n];Check(Read(p,r,0,n)==n,"Incomplete audio directory");return r;
    }
    static void Put(byte[] r,int i,uint x) {
        r[i]=(byte)x;r[i+1]=(byte)(x>>8);r[i+2]=(byte)(x>>16);r[i+3]=(byte)(x>>24);
    }
    readonly int[] counts=new int[4];
    void Link(Span s,byte[] header,uint index,uint wave,uint samples,uint rate,uint extent,uint layout,uint track) {
        var r=new byte[80];
        if(header!=null)Buffer.BlockCopy(header,0,r,0,40);
        Put(r,40,index);Put(r,44,wave);Put(r,48,samples);Put(r,52,rate);Put(r,56,extent);Put(r,60,layout);
        Put(r,64,(uint)s.first);Put(r,68,(uint)s.count);Put(r,72,(uint)s.kind);Put(r,76,track);
        counts[s.kind]++;links.Add(r);
    }

    // Only consider exact duplicates in the small banks containing repeated variants.
    // Compare complete local packets, never classify by duration or a partial prefix.
    class Seen {public Span target; public long data; public uint size;}
    readonly Dictionary<ulong,List<Seen>> duplicates=new Dictionary<ulong,List<Seen>>();
    Span Alias(long bank,long data,uint size,Span target) {
        if(bank!=0x3ffccc000L &&
           !(size==2048 && (bank==0x953f8000L || bank==0x108d3f000L)) &&
           !(size==4096 && (bank==0x9af64000L || bank==0xacffa000L)))return target;
        if(size<8 || size>1048576)return target;
        ulong p=Q(data);
        List<Seen> group;
        if(!duplicates.TryGetValue(p,out group))duplicates.Add(p,group=new List<Seen>());
        foreach(Seen v in group) {
            if(v.size!=size)continue;
            var a=Bytes(data,(int)size);
            var b=Bytes(v.data,(int)size);
            int i=0;
            while(i<a.Length && a[i]==b[i])i++;
            if(i==size)return v.target;
        }
        if(target!=null)group.Add(new Seen{target=target,data=data,size=size});
        return target;
    }

    void Voices(long b) {
        Check(U(b)==0x54414441 && B(b+6)==2,"Unsupported voice directory");
        uint n=U(b+8);long end=b+U(b+12),cursor=b+16+4L*n;
        Check(n>0 && n<=32768 && cursor+16<=end && end<=capacity,"Bad voice index");
        var h=new byte[40];Read(b,h,0,20);Read(cursor-4,h,20,20);
        string prefix="audio_"+b.ToString("x")+"_";
        for(uint i=0;i<n;i++) {
            uint code=U(b+16+4L*i),wave=code&0x1fffffff;
            long data=0,fmt=0;uint size=0;
            for(uint j=0;j<(code>>29);j++,cursor+=8) {
                ulong v=Q(cursor);
                long loc=b+(long)(v&0xfffffff);
                uint len=(uint)((v>>28)&0xfffffff);
                if(v>>56==0x55){data=loc;size=len;}
                if(v>>56==0x76&&len==32)fmt=loc;
            }
            if(data==0||fmt==0||B(fmt+28)!=11)continue;
            string id=prefix+wave.ToString("x8");
            for(int k=0;k<3;k++) {
                Span s;
                ids[k].TryGetValue(id,out s);
                if(k==0) {
                    if(s==null)ids[0].TryGetValue(id+"_s"+i.ToString("D5",CultureInfo.InvariantCulture),out s);
                    s=Alias(b,data,size,s);
                }
                if(s!=null)Link(s,h,i,wave,U(fmt),H(fmt+8),size,2,0);
            }
        }
        Check(cursor==end,"Voice table length mismatch");
    }
    class Stem {
        public uint wave,samples,rate,channels;
        public long next;
    }
    Stem ReadStem(long b) {
        if(Q(b)!=0xff25000154414441UL || U(b+8)!=2 || U(b+16)!=0x30000 || U(b+32)!=0x60000000)return null;
        uint child=U(b+36),end=U(b+12);
        if(child>>29>1 || end!=64+8*(child>>29))return null;
        long fmt=0,next=0;
        for(int i=40;i<end;i+=8) {
            ulong v=Q(b+i);
            long loc=b+(long)(v&0xfffffff),size=(long)((v>>28)&0xfffffff);
            if(loc<b+end||loc+size>capacity)return null;
            if(v>>56==0x48 && size==28)fmt=loc;
            if(v>>56==0x55 && size>0)next=(loc+size+4095)&~4095L;
        }
        child&=0x1fffffff;
        if(fmt==0||next==0||U(fmt+8)!=1||U(fmt+12)!=child||B(fmt+24)!=11)return null;
        uint rate=H(fmt+22),ch=B(fmt+25);
        if(rate==0||ch<1||ch>2)return null;
        return new Stem{wave=child,samples=U(fmt+16),rate=rate,channels=ch,next=next};
    }
    void Bind(string archive) {
        using(var file=new FileStream(archive,FileMode.Open,FileAccess.Read,FileShare.ReadWrite))
        using(map=MemoryMappedFile.CreateFromFile(file,null,0,MemoryMappedFileAccess.Read,HandleInheritability.None,false))
        {
            capacity=file.Length;
            try {VoicesAndBroadcasts();} finally {if(view!=null)view.Dispose();}
        }
    }
    void VoicesAndBroadcasts() {
        foreach(long bank in banks)Voices(bank);
        Log("Voice keys "+counts[0]+" / "+counts[1]+" / "+counts[2]);
        var tracks=TrackTable();
        var music=new Dictionary<uint,List<Track>>();
        foreach(var list in tracks.Values)foreach(var record in list) {
            Span s;
            if(!ids[3].TryGetValue(record.id.ToString("x8"),out s))continue;
            record.asset=s;
            List<Track> found;
            if(!music.TryGetValue(record.wave,out found))music.Add(record.wave,found=new List<Track>());
            found.Add(record);
            Link(s,null,0,record.id,0,0,0,255,record.id);
        }
        foreach(var item in ids[2]) {
            var s=item.Value;
            if(s.bank==0||item.Key.Length!=33)continue;
            var stem=ReadStem(s.bank);
            Check(stem!=null&&stem.wave==s.wave,"Radio stem mismatch");
            List<Track> candidates;
            uint track=0;
            if(!News(s.bank) && tracks.TryGetValue(s.wave,out candidates) && candidates.Count==1 && Matches(candidates[0],stem)) {
                track=candidates[0].id;
                Link(s,null,0,track,0,0,0,255,track);
            }
            Link(s,null,1,s.wave,stem.samples,stem.rate,stem.channels,37,track);
        }
        // The local music region is page aligned. Skip the encoded payloads.
        var foundSongs=new Dictionary<uint,Stem>();
        for(long b=0x113d76000L;b<=0x2779e4000L;) {
            var stem=ReadStem(b);
            if(stem==null){b+=4096;continue;}
            b=stem.next;
            List<Track> candidates;
            if(!music.TryGetValue(stem.wave,out candidates))continue;
            foreach(var t in candidates)if(Matches(t,stem))foundSongs.Add(t.id,stem);
        }
        foreach(var list in music.Values)foreach(var t in list) {
            Stem st;
            if(foundSongs.TryGetValue(t.id,out st))Link(t.asset,null,1,t.wave,st.samples,st.rate,st.channels,37,t.id);
        }
        Log("Playback keys "+String.Join(", ",counts));
        Check(counts[0]==1114650 && counts[1]==34552 && counts[2]==6157 && counts[3]==1598,"Unrecognized playback key set");
    }
    static bool Matches(Track track,Stem stem) {
        return Math.Abs(1000.0*stem.samples/stem.rate/stem.channels-track.ms)<=1.1;
    }
}
