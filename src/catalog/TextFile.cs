using System;
using System.IO;
using System.Text;

internal static class TextFile {
    static readonly Encoding Utf8=new UTF8Encoding(false,true);
    static readonly Encoding Utf16LE=new UnicodeEncoding(false,false,true);
    static readonly Encoding Utf16BE=new UnicodeEncoding(true,false,true);

    internal static Encoding Detect(byte[] data,out int start,bool preserveLegacyBytes=false){
        start=0;
        if(data.Length>=3&&data[0]==0xef&&data[1]==0xbb&&data[2]==0xbf){
            start=3;
            return Utf8;
        }
        if(data.Length>=2){
            if(data[0]==0xff&&data[1]==0xfe){start=2;return Utf16LE;}
            if(data[0]==0xfe&&data[1]==0xff){start=2;return Utf16BE;}
        }
        if((data.Length&1)==0){
            // BOM-less INI, JSON and Windows paths contain ASCII paired with NUL.
            int little=0,big=0;
            for(int i=0;i<data.Length;i+=2){
                if(data[i]>0&&data[i]<128&&data[i+1]==0)little++;
                if(data[i]==0&&data[i+1]>0&&data[i+1]<128)big++;
            }
            if(little>=2&&big==0)return Utf16LE;
            if(big>=2&&little==0)return Utf16BE;
        }
        try{Utf8.GetCharCount(data);return Utf8;}
        catch(DecoderFallbackException){}
        if(preserveLegacyBytes)return Encoding.GetEncoding(28591);
        Encoding ansi=Encoding.Default;
        if(ansi.CodePage==936)return ansi;
        try{
            var gbk=Encoding.GetEncoding(936,EncoderFallback.ExceptionFallback,DecoderFallback.ExceptionFallback);
            gbk.GetCharCount(data);
            return gbk;
        }catch(DecoderFallbackException){return ansi;}
    }

    internal static string Read(string path){
        byte[] data=File.ReadAllBytes(path);
        int start;
        Encoding codec=Detect(data,out start);
        return codec.GetString(data,start,data.Length-start);
    }

    internal static string ReadLine(string path){
        using(var reader=new StringReader(Read(path)))return reader.ReadLine();
    }
}
