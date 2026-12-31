using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows.Forms;

internal sealed partial class InstallerForm {
    sealed class FontItem {
        internal readonly string Path,Label,Digest;
        internal FontItem(string path,string label,string digest=null){
            Path=path;
            Label=label;
            Digest=digest;
        }
        public override string ToString(){return Label;}
    }
    List<FontItem> PendingFonts(){
        List<FontItem> pending;
        if(Target==null)return new List<FontItem>();
        if(!pendingFonts.TryGetValue(Target.Root,out pending)){
            pending=new List<FontItem>();
            pendingFonts.Add(Target.Root,pending);
        }
        return pending;
    }
    void RefreshFonts(FontItem selected=null,FontPreview prepared=null){
        bindingFonts=true;
        try{
            fontList.Items.Clear();
            fontList.Items.Add(new FontItem(null,"Noto Sans SC（自带默认）"));
            foreach(var item in installedFonts)fontList.Items.Add(item);
            var pending=PendingFonts();
            foreach(var item in pending)fontList.Items.Add(item);
            fontCount.Text="(自带 + "+(installedFonts.Count+pending.Count)+"/"+Setup.UserFontCount+")";
            int index=selected==null?-1:fontList.Items.IndexOf(selected);
            fontList.SelectedIndex=Math.Max(0,index);
        }finally{bindingFonts=false;}
        ShowFont(prepared);
    }
    void EnableFonts(){
        var item=fontList.SelectedItem as FontItem;
        fontList.Enabled=!busy;
        addFont.Enabled=!busy&&ready&&Target!=null;
        deleteFont.Enabled=!busy&&item!=null&&item.Digest!=null;
        hints.SetToolTip(deleteFont,"可移除待写入字体。已安装的字体会保留。");
    }
    void DrawFontItem(object sender,DrawItemEventArgs e){
        if(e.Index<0)return;
        bool selected=(e.State&DrawItemState.Selected)!=0;
        using(var brush=new SolidBrush(selected?Hover:Field))e.Graphics.FillRectangle(brush,e.Bounds);
        var bounds=e.Bounds;
        bounds.Inflate(-4,0);
        TextRenderer.DrawText(e.Graphics,fontList.Items[e.Index].ToString(),e.Font,bounds,
            fontList.Enabled?Ink:Muted,TextFormatFlags.VerticalCenter|TextFormatFlags.SingleLine|
            TextFormatFlags.EndEllipsis|TextFormatFlags.NoPrefix);
        e.DrawFocusRectangle();
    }
    void ShowFont(FontPreview prepared=null){
        var item=fontList.SelectedItem as FontItem;
        string path=item==null?null:item.Path;
        bool loaded=preview.LoadFont(path,prepared);
        string detail=item==null?"":item.Label;
        if(path!=null)detail+="\n"+path;
        if(!loaded)detail+="\n字体无法预览，已改用默认字体。";
        hints.SetToolTip(fontList,detail);
        hints.SetToolTip(preview,detail);
        if(!loaded&&path!=null)Note("无法预览 "+Path.GetFileName(path)+"，已改用默认字体。",Yellow);
        EnableFonts();
    }
    void ChooseFont(){
        if(!CanQueueFont())return;
        using(var picker=new OpenFileDialog{Title="选择字体（每款不超过 24 MiB）",Filter="TrueType 字体|*.ttf;*.ttc"}){
            if(picker.ShowDialog(this)==DialogResult.OK)QueueFont(picker.FileName);
        }
    }
    bool CanQueueFont(){
        if(busy||!ready||Target==null)return false;
        if(installedFonts.Count+PendingFonts().Count<Setup.UserFontCount)return true;
        Note("自定义字体已达 8 款，已保留当前列表。",Yellow);
        return false;
    }
    void QueueFont(string path){
        if(!CanQueueFont())return;
        var pending=PendingFonts();
        try{
            using(var prepared=new FontPreview()){
                byte[] bytes=null;
                if(!Setup.IsCustomFontPath(path)||!prepared.TryLoad(path,out bytes))
                    throw new IOException("请选择有效的 TTF 或 TTC 字体，每款不超过 24 MiB。");
                string digest=Setup.FontDigest(bytes);
                if(pending.Any(item=>item.Digest==digest)||installedFonts.Any(item=>Setup.CustomFontHash(item.Path)==digest)){
                    Note("列表中已有相同内容的字体。",Yellow);
                    return;
                }
                var added=new FontItem(path,"待写入 · "+Path.GetFileName(path),digest);
                pending.Add(added);
                Note("点击「"+go.Text+"」后写入所选字体。");
                RefreshFonts(added,prepared);
            }
        }catch(IOException e){Note(e.Message,true);}
         catch(UnauthorizedAccessException e){Note(e.Message,true);}
    }
    void DeleteFont(){
        var item=fontList.SelectedItem as FontItem;
        if(item==null||item.Digest==null||!PendingFonts().Remove(item))return;
        Note("已从待写入列表移除 "+Path.GetFileName(item.Path)+"。");
        RefreshFonts();
    }
    void ReloadInstalledFonts(Runner runner){
        installedFonts.Clear();
        foreach(string path in Setup.CustomFontPaths(runner))
            installedFonts.Add(new FontItem(path,"已安装 · "+Path.GetFileName(path)));
        RefreshFonts();
    }
    sealed class FontPreview:Control {
        const string Sample="罪城之声：今夜海风吹过棕榈大道 · Leonida 0123";
        PrivateFontCollection collection;
        FontFamily sampleFamily;
        Font sampleFont;
        GraphicsPath samplePath;
        RectangleF sampleBounds;
        IntPtr memory;

        internal bool LoadFont(string path,FontPreview prepared){
            ReleaseFont();
            byte[] unused;
            bool loaded=prepared!=null||TryLoad(path,out unused);
            if(prepared!=null)TakePreview(prepared);
            if(!loaded&&path!=null)TryLoad(null,out unused);
            if(sampleFont==null){
                sampleFont=new Font("Microsoft YaHei UI",10.5f);
                BuildOutline(sampleFont.FontFamily);
            }
            Invalidate();
            return loaded;
        }
        void TakePreview(FontPreview prepared){
            // Keep the prepared collection and its memory buffer alive together.
            collection=prepared.collection;prepared.collection=null;
            sampleFamily=prepared.sampleFamily;prepared.sampleFamily=null;
            sampleFont=prepared.sampleFont;prepared.sampleFont=null;
            samplePath=prepared.samplePath;prepared.samplePath=null;
            sampleBounds=prepared.sampleBounds;
            memory=prepared.memory;prepared.memory=IntPtr.Zero;
        }
        void BuildOutline(FontFamily family){
            // Build the glyph outlines while the selected private family is alive.
            // Drawing the outlines avoids GDI+ reusing a cached font realization after a switch.
            samplePath=new GraphicsPath();
            using(var format=new StringFormat(StringFormat.GenericTypographic)){
                format.FormatFlags|=StringFormatFlags.NoWrap;
                samplePath.AddString(Sample,family,(int)sampleFont.Style,
                    sampleFont.SizeInPoints*96f/72f,PointF.Empty,format);
            }
            sampleBounds=samplePath.GetBounds();
        }
        internal bool TryLoad(string path,out byte[] bytes){
            bytes=null;
            try{
                bytes=Setup.ReadFont(path);
                if(bytes==null)return false;
                // GDI+ uses this buffer for the lifetime of the private collection.
                memory=Marshal.AllocHGlobal(bytes.Length);
                Marshal.Copy(bytes,0,memory,bytes.Length);
                collection=new PrivateFontCollection();
                collection.AddMemoryFont(memory,bytes.Length);
                var families=collection.Families;
                try{
                    foreach(var family in families){
                        foreach(var style in new[]{FontStyle.Regular,FontStyle.Bold,FontStyle.Italic,FontStyle.Bold|FontStyle.Italic}){
                            if(!family.IsStyleAvailable(style))continue;
                            sampleFont=new Font(family,10.5f,style);
                            sampleFamily=family;
                            BuildOutline(family);
                            return true;
                        }
                    }
                }finally{foreach(var family in families)if(family!=sampleFamily)family.Dispose();}
            }catch(IOException){}catch(UnauthorizedAccessException){}catch(ArgumentException){}
             catch(ExternalException){}catch(OutOfMemoryException){} // GDI+ also uses this for unreadable fonts.
            ReleaseFont();
            return false;
        }
        protected override void OnPaint(PaintEventArgs e){
            base.OnPaint(e);
            if(samplePath==null||sampleBounds.IsEmpty||ClientSize.Width<=0||ClientSize.Height<=0)return;
            var state=e.Graphics.Save();
            e.Graphics.SmoothingMode=SmoothingMode.AntiAlias;
            float scale=Math.Min(e.Graphics.DpiX/96f,
                Math.Min(ClientSize.Width/sampleBounds.Width,ClientSize.Height/sampleBounds.Height));
            e.Graphics.TranslateTransform(0,(ClientSize.Height-sampleBounds.Height*scale)/2);
            e.Graphics.ScaleTransform(scale,scale);
            e.Graphics.TranslateTransform(-sampleBounds.X,-sampleBounds.Y);
            using(var brush=new SolidBrush(ForeColor))e.Graphics.FillPath(brush,samplePath);
            e.Graphics.Restore(state);
        }
        void ReleaseFont(){
            if(samplePath!=null){samplePath.Dispose();samplePath=null;}
            if(sampleFont!=null){sampleFont.Dispose();sampleFont=null;}
            if(sampleFamily!=null){sampleFamily.Dispose();sampleFamily=null;}
            if(collection!=null){collection.Dispose();collection=null;}
            if(memory!=IntPtr.Zero){Marshal.FreeHGlobal(memory);memory=IntPtr.Zero;}
        }
        protected override void Dispose(bool disposing){
            if(disposing)ReleaseFont();
            base.Dispose(disposing);
        }
    }
}
