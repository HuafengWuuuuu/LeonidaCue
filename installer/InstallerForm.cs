using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using System.Threading.Tasks;

internal sealed partial class InstallerForm:Form {
    static readonly Color Base=Color.FromArgb(15,15,18), Surface=Color.FromArgb(19,19,23),
        Field=Color.FromArgb(26,26,31), Hover=Color.FromArgb(35,35,42), Line=Color.FromArgb(39,39,46),
        Ink=Color.FromArgb(250,250,250), Muted=Color.FromArgb(161,161,170), Disabled=Color.FromArgb(113,113,122),
        BlackInk=Color.FromArgb(17,17,20), Green=Color.FromArgb(74,222,128),
        Yellow=Color.FromArgb(250,204,21), Red=Color.FromArgb(248,113,113);

    [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr window,int attribute,ref int value,int size);
    protected override void OnHandleCreated(EventArgs e){
        base.OnHandleCreated(e);
        int dark=1;
        DwmSetWindowAttribute(Handle,20,ref dark,sizeof(int));
    }

    sealed class MenuStyle:ToolStripProfessionalRenderer {
        protected override void OnRenderMenuItemBackground(ToolStripItemRenderEventArgs e){
            using(var brush=new SolidBrush(e.Item.Selected?Hover:Field))
                e.Graphics.FillRectangle(brush,new Rectangle(Point.Empty,e.Item.Size));
        }
        protected override void OnRenderToolStripBorder(ToolStripRenderEventArgs e){
            using(var pen=new Pen(Line))e.Graphics.DrawRectangle(pen,0,0,e.ToolStrip.Width-1,e.ToolStrip.Height-1);
        }
    }

    readonly List<Runner> runners=new List<Runner>();
    readonly ContextMenuStrip choices=new ContextMenuStrip{
        ShowImageMargin=false,ShowItemToolTips=true,BackColor=Field,ForeColor=Ink,Renderer=new MenuStyle()
    };
    readonly string last=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"LeonidaCue","runner.txt");
    readonly List<FontItem> installedFonts=new List<FontItem>();
    readonly Dictionary<string,List<FontItem>> pendingFonts=new Dictionary<string,List<FontItem>>(StringComparer.OrdinalIgnoreCase);
    readonly List<Font> uiFonts=new List<Font>();
    readonly Label status,gameInfo,indexInfo,badge,fontCount;
    readonly Panel gameDot,indexDot,statusDot;
    readonly Button select,browse,go,undo,remove,rescan,addFont,deleteFont,keyButton,resetKey,localCatalogButton;
    readonly ComboBox fontList;
    readonly FontPreview preview;
    readonly ProgressBar progress;
    readonly ToolTip hints=new ToolTip();
    readonly Font keyFont,keyCompactFont,keySmallFont;
    Runner Target;
    bool busy,ready,listening,bindingFonts;
    string currentKey=PanelHotkey.Default,pendingKey;

    internal InstallerForm(){
        SuspendLayout();
        Text="Leonida Cue  ·  安装管理";
        Font=UiFont("Microsoft YaHei UI",9);
        AutoScaleDimensions=new SizeF(96,96);
        AutoScaleMode=AutoScaleMode.Dpi;
        DoubleBuffered=true;
        ClientSize=new Size(560,356);
        BackColor=Base;
        ForeColor=Ink;
        FormBorderStyle=FormBorderStyle.FixedDialog;
        MaximizeBox=false;
        ShowIcon=false;
        StartPosition=FormStartPosition.CenterScreen;

        var header=new Panel{BackColor=Surface};
        Put(this,header,0,0,560,44);
        Divider(header,0,43,560);
        Caption(header,"LEONIDA CUE",20,0,132,43,Ink,11,true);
        Caption(header,"v"+InstallerUpdate.Current(),155,0,92,43,Muted,9);
        var badgeSlot=new Panel();
        Put(header,badgeSlot,365,10,74,24);
        badge=Caption(badgeSlot,"",0,0,74,24,Yellow,9,true);
        badge.Dock=DockStyle.Fill;
        badge.TextAlign=ContentAlignment.MiddleCenter;
        Badge("正在查找",Yellow);
        updateButton=ButtonAt(header,"检查更新",447,8,93,28,CheckUpdate);

        Caption(this,"VISE 目录",20,54,110,22,Ink,10,true);
        Caption(this,"拖入 vise_core.dll 或所在目录",275,54,265,22,Muted,9)
            .TextAlign=ContentAlignment.MiddleRight;
        select=ButtonAt(this,"请选择 VISE 目录",20,82,428,32,ShowChoices);
        select.TextAlign=ContentAlignment.MiddleLeft;
        select.Padding=new Padding(8,0,28,0);
        select.AutoEllipsis=true;
        select.UseMnemonic=false;
        select.Paint+=delegate(object sender,PaintEventArgs e){
            float scale=e.Graphics.DpiX/96f;
            float x=select.Width-16*scale,y=select.Height/2f;
            using(var pen=new Pen(select.Enabled?Muted:Disabled,scale))
                e.Graphics.DrawLines(pen,new[]{new PointF(x-4*scale,y-2*scale),
                    new PointF(x,y+2*scale),new PointF(x+4*scale,y-2*scale)});
        };
        browse=ButtonAt(this,"选择…",456,82,84,32,ShowBrowse);
        gameDot=Dot(20,129);
        gameInfo=Caption(this,"正在查找 VISE 核心",32,121,223,22,Muted,9);
        indexDot=Dot(263,129);
        indexInfo=Caption(this,"字幕库待检查",275,121,190,22,Muted,9);
        indexInfo.AutoEllipsis=true;
        localCatalogButton=TextButton(this,"本地包…",472,121,68,22,ShowCatalogChoices);
        Divider(this,20,155,520);

        Caption(this,"字体",20,165,40,24,Ink,10,true);
        fontCount=Caption(this,"",65,165,130,24,Muted,9);
        fontList=new ComboBox{
            DropDownStyle=ComboBoxStyle.DropDownList,DrawMode=DrawMode.OwnerDrawFixed,
            FlatStyle=FlatStyle.Flat,BackColor=Field,ForeColor=Ink,IntegralHeight=true
        };
        fontList.DrawItem+=DrawFontItem;
        fontList.SelectedIndexChanged+=delegate{if(!bindingFonts)ShowFont();};
        Put(this,fontList,20,196,230,32);
        addFont=ButtonAt(this,"新增",257,196,51,32,ChooseFont);
        deleteFont=ButtonAt(this,"删除",315,196,51,32,DeleteFont);
        preview=new FontPreview{AccessibleName="字体预览",ForeColor=Ink,BackColor=Base};
        Put(this,preview,20,232,346,29);

        Caption(this,"面板快捷键",384,165,105,24,Ink,10,true);
        resetKey=TextButton(this,"默认",491,166,49,22,()=>SetKey(PanelHotkey.Default));
        keyButton=ButtonAt(this,"=",384,196,156,32,Listen);
        keyFont=UiFont("Consolas",11,FontStyle.Bold);
        keyCompactFont=UiFont("Consolas",8.5f,FontStyle.Bold);
        keySmallFont=UiFont("Consolas",6.5f,FontStyle.Bold);
        keyButton.Font=keyFont;
        keyButton.LostFocus+=delegate{StopListening();};
        Deactivate+=delegate{StopListening();};
        Caption(this,"点击后按下新按键",384,234,156,22,Muted,9);

        statusDot=Dot(20,274);
        status=Caption(this,"正在查找 VISE…",32,262,508,32,Muted,9);
        progress=new ProgressBar{Style=ProgressBarStyle.Marquee,MarqueeAnimationSpeed=30,Visible=false};
        Put(this,progress,20,295,520,4);

        var footer=new Panel{BackColor=Surface};
        Put(this,footer,0,304,560,52);
        Divider(footer,0,0,560);
        var actions=new FlowLayoutPanel{WrapContents=false,Padding=Padding.Empty};
        Put(footer,actions,16,10,342,32);
        remove=TextButton(actions,"卸载",0,0,55,32,()=>Run(3));
        remove.ForeColor=Red;
        undo=TextButton(actions,"回滚备份",0,0,81,32,()=>Run(1));
        rescan=TextButton(actions,"重新检测",0,0,81,32,()=>Run(0));
        foreach(Control action in actions.Controls)action.Margin=new Padding(0,0,5,0);
        go=ButtonAt(footer,"立即安装",418,10,122,32,()=>Run(2));
        go.FlatAppearance.BorderSize=0;
        go.FlatAppearance.MouseOverBackColor=Color.FromArgb(228,228,231);
        go.FlatAppearance.MouseDownBackColor=Color.FromArgb(212,212,216);
        go.Font=UiFont("Microsoft YaHei UI",9,FontStyle.Bold);
        go.EnabledChanged+=delegate{StylePrimary();};
        go.Paint+=delegate(object sender,PaintEventArgs e){
            if(go.Enabled)return;
            e.Graphics.Clear(Line);
            TextRenderer.DrawText(e.Graphics,go.Text,go.Font,go.ClientRectangle,Disabled,
                TextFormatFlags.HorizontalCenter|TextFormatFlags.VerticalCenter|TextFormatFlags.NoPrefix);
        };
        StylePrimary();
        RefreshFonts();
        Busy(false);
        ResumeLayout(true);

        FormClosing+=delegate(object sender,FormClosingEventArgs e){e.Cancel=busy;};
        AllowDrop=true;
        DragEnter+=delegate(object s,DragEventArgs e){
            if(!busy&&e.Data.GetDataPresent(DataFormats.FileDrop))e.Effect=DragDropEffects.Copy;
        };
        DragDrop+=delegate(object s,DragEventArgs e){
            var paths=e.Data.GetData(DataFormats.FileDrop) as string[];
            if(!busy&&paths!=null&&paths.Length==1)SelectPath(paths[0]);
        };
        Shown+=async delegate{
            System.Threading.ThreadPool.QueueUserWorkItem(delegate{InstallerUpdate.CleanPrevious();});
            Busy(true);
            int pick=-1;
            try{
                string[] saved=new string[0];
                try{if(File.Exists(last))saved=File.ReadAllLines(last);}catch(IOException){}catch(UnauthorizedAccessException){}
                var items=await Task.Run(delegate{
                    var list=Runner.Discover(null).ToList();
                    if(saved.Length>0&&!String.IsNullOrWhiteSpace(saved[0])){
                        string hint=saved.Length>1&&!String.IsNullOrWhiteSpace(saved[1])?saved[1]:saved[0];
                        try{list.AddRange(Runner.Discover(hint).Where(r=>Same(r.Root,saved[0])));}
                        catch(IOException){}catch(UnauthorizedAccessException){}catch(InvalidOperationException){}
                    }
                    return list;
                });
                foreach(var item in items)Add(item);
                pick=runners.Count==1?0:runners.FindIndex(r=>Same(r.Root,saved.FirstOrDefault()));
                if(pick<0){
                    Badge("待选择",Yellow);
                    HostStatus(items.Count>0?"找到多个 VISE 目录":"未找到 VISE 核心",Muted);
                    Note(items.Count>0?"请从下拉列表选择要安装的 VISE 目录。":
                        "选择包含 vise_core.dll 的目录。安装前请关闭游戏。",Yellow);
                }
            }catch(Exception e){Badge("请检查",Red);Note(e.Message,true);}
            finally{Busy(false);}
            if(pick>=0)Choose(runners[pick]);
        };
    }
    static bool Same(string a,string b){return String.Equals(a,b,StringComparison.OrdinalIgnoreCase);}
    static void Put(Control parent,Control c,int left,int top,int width,int height){
        c.SetBounds(left,top,width,height);parent.Controls.Add(c);
    }
    protected override void Dispose(bool disposing){
        base.Dispose(disposing);
        if(disposing){
            hints.Dispose();
            choices.Dispose();
            foreach(var font in uiFonts)font.Dispose();
            uiFonts.Clear();
        }
    }
    protected override void OnLayout(LayoutEventArgs e){
        base.OnLayout(e);
        if(fontList!=null)
            fontList.ItemHeight=Math.Max(fontList.Font.Height,select.Height-6*select.Height/32);
    }
    Font UiFont(string family,float size,FontStyle style=FontStyle.Regular){
        var font=new Font(family,size,style);
        uiFonts.Add(font);
        return font;
    }
    static void Divider(Control parent,int x,int y,int width){
        Put(parent,new Panel{BackColor=Line},x,y,width,1);
    }
    Panel Dot(int x,int y){
        var dot=new Panel{ForeColor=Muted};
        dot.Paint+=delegate(object sender,PaintEventArgs e){
            e.Graphics.SmoothingMode=SmoothingMode.AntiAlias;
            using(var brush=new SolidBrush(dot.ForeColor))e.Graphics.FillEllipse(brush,dot.ClientRectangle);
        };
        Put(this,dot,x,y,6,6);
        return dot;
    }
    Label Caption(Control parent,string text,int x,int y,int w,int h,Color color,int size,bool bold=false){
        var c=new Label{Text=text,BackColor=Color.Transparent,TextAlign=ContentAlignment.MiddleLeft,ForeColor=color,
            AutoEllipsis=true,UseMnemonic=false,Font=UiFont("Microsoft YaHei UI",size,bold?FontStyle.Bold:FontStyle.Regular)};
        Put(parent,c,x,y,w,h);
        return c;
    }
    static Button ButtonAt(Control parent,string text,int x,int y,int w,int h,Action click){
        var b=new Button{Text=text,FlatStyle=FlatStyle.Flat,BackColor=Field,ForeColor=Ink,Cursor=Cursors.Hand};
        b.FlatAppearance.BorderColor=Line;
        b.FlatAppearance.MouseOverBackColor=Hover;
        b.FlatAppearance.MouseDownBackColor=Line;
        Put(parent,b,x,y,w,h);
        b.Click+=delegate{click();};
        return b;
    }
    static Button TextButton(Control parent,string text,int x,int y,int w,int h,Action click){
        var b=ButtonAt(parent,text,x,y,w,h,click);
        b.FlatAppearance.BorderSize=0;
        b.BackColor=parent.BackColor;
        return b;
    }
    void StylePrimary(){
        go.BackColor=go.Enabled?Ink:Line;
        go.ForeColor=go.Enabled?BlackInk:Disabled;
    }
    void Badge(string text,Color color){
        badge.Text=text;
        badge.ForeColor=color;
        badge.BackColor=Color.FromArgb((color.R+3*Surface.R)/4,(color.G+3*Surface.G)/4,(color.B+3*Surface.B)/4);
    }
    void HostStatus(string text,Color color,string detail=null){
        gameInfo.Text=text;
        gameDot.ForeColor=color;
        hints.SetToolTip(gameInfo,detail??text);
    }
    void IndexStatus(string state,Color color){
        indexInfo.Text=state;
        indexDot.ForeColor=color;
        hints.SetToolTip(indexInfo,state);
    }
    void Note(string text,bool error=false){Note(text,error?Red:Muted);}
    void Note(string text,Color color){
        status.Text=text;
        statusDot.ForeColor=color;
        hints.SetToolTip(status,text);
    }
    void Listen(){
        if(listening){StopListening();return;}
        listening=true;keyButton.Font=Font;keyButton.Text="请按键";
        Note("支持单键或 Ctrl、Alt、Shift 组合。按 Esc 取消。");
    }
    void StopListening(){
        if(!listening)return;
        listening=false;ShowKey();
        Note("已取消快捷键录入。");
    }
    void ShowKey(){
        keyButton.Text=PanelHotkey.Label(pendingKey??currentKey??PanelHotkey.Default);
        int length=keyButton.Text.Length;
        keyButton.Font=length<=15?keyFont:length<=22?keyCompactFont:keySmallFont;
        hints.SetToolTip(keyButton,keyButton.Text);
        keyButton.Enabled=resetKey.Enabled=!busy&&Target!=null;
    }
    void SetKey(string key){
        listening=false;pendingKey=key;ShowKey();
        Note("面板快捷键为 "+keyButton.Text+"，点击「"+go.Text+"」后生效。");
    }
    protected override bool ProcessCmdKey(ref Message message,Keys keys){
        if(!listening)return base.ProcessCmdKey(ref message,keys);
        Keys key=keys&Keys.KeyCode;
        if(key==Keys.Escape){StopListening();return true;}
        if(key==Keys.ControlKey||key==Keys.Menu||key==Keys.ShiftKey)return true;
        string value=PanelHotkey.FromKeys(keys);
        if(value==null)Note("此按键不可用，请换一个快捷键或按 Esc 取消。",true);
        else SetKey(value);
        return true;
    }
    void Busy(bool value){
        busy=value;
        progress.Visible=value;
        select.Enabled=browse.Enabled=rescan.Enabled=updateButton.Enabled=!value;
        localCatalogButton.Enabled=!value;
        undo.Visible=Setup.CanRestore(Target);
        remove.Visible=Target!=null&&(Target.Installed||File.Exists(Target.At(Setup.Files[0])));
        remove.Parent.Controls.SetChildIndex(remove,0);
        undo.Enabled=remove.Enabled=!value;
        go.Enabled=!value&&ready&&Target!=null;
        ShowKey();
        EnableFonts();
    }
    void ShowBrowse(){
        ClearMenu();
        choices.Items.Add("选择 vise_core.dll",null,delegate{ChooseExe();});
        choices.Items.Add("选择目录",null,delegate{ChooseFolder();});
        choices.MinimumSize=Size.Empty;
        choices.Show(browse,0,browse.Height);
    }
    void ClearMenu(){
        while(choices.Items.Count>0){
            var item=choices.Items[0];
            choices.Items.RemoveAt(0);
            item.Dispose();
        }
    }
    void ChooseExe(){
        using(var picker=new OpenFileDialog{Title="选择 vise_core.dll",Filter="VISE 核心文件|vise_core.dll"})
            if(picker.ShowDialog(this)==DialogResult.OK)SelectPath(picker.FileName);
    }
    void ChooseFolder(){
        using(var picker=new FolderBrowserDialog{Description="选择 VISE 目录或包含 vise_core.dll 的目录",ShowNewFolderButton=false}){
            if(Target!=null)picker.SelectedPath=Target.Root;
            if(picker.ShowDialog(this)==DialogResult.OK)SelectPath(picker.SelectedPath);
        }
    }
    static string LinkTarget(string path){
        // Only read the shortcut destination. Never execute its target or arguments.
        Type t=Type.GetTypeFromProgID("WScript.Shell",true);
        object shell=Activator.CreateInstance(t),link=null;
        try{
            link=t.InvokeMember("CreateShortcut",BindingFlags.InvokeMethod,null,shell,new object[]{path});
            return (string)link.GetType().InvokeMember("TargetPath",BindingFlags.GetProperty,null,link,null);
        }finally{
            if(link!=null)Marshal.ReleaseComObject(link);
            Marshal.ReleaseComObject(shell);
        }
    }
    void Choose(Runner runner){
        pendingKey=null;currentKey=PanelHotkey.Default;
        Target=runner;
        catalogReady=false;
        ready=false;
        installedFonts.Clear();
        RefreshFonts();
        select.Text=runner==null?"请选择 VISE 目录":runner.Root;
        hints.SetToolTip(select,runner==null?"":runner.Root);
        if(runner!=null)Run(0);
    }
    void ShowChoices(){ShowChoices(runners);}
    void ShowChoices(List<Runner> options){
        if(options.Count==0){ShowBrowse();return;}
        ClearMenu();
        foreach(var candidate in options){
            var item=choices.Items.Add(candidate.ToString(),null,delegate{Choose(candidate);});
            item.Font=Font;
            item.ForeColor=Ink;
            item.ToolTipText=candidate.Root;
            item.Padding=new Padding(10,7,10,7);
        }
        choices.MinimumSize=new Size(select.Width,0);
        choices.Show(select,0,select.Height);
    }
    void Add(Runner r){
        int i=runners.FindIndex(v=>Same(v.Root,r.Root));
        if(i<0)runners.Add(r);else runners[i]=r;
    }
    async void SelectPath(string path){
        if(busy)return;
        Busy(true);Choose(null);
        HostStatus("正在查找 VISE 核心",Muted);
        IndexStatus("待检查",Muted);
        Badge("正在查找",Yellow);
        Note("正在检查所选目录及子目录中的 VISE 组件…");
        List<Runner> entries;
        try{
            if(File.Exists(path)&&Same(Path.GetExtension(path),".lnk"))path=LinkTarget(path);
            if(String.IsNullOrWhiteSpace(path)||(!File.Exists(path)&&!Directory.Exists(path)))
                throw new IOException("路径无效，请选择包含 vise_core.dll 的文件或文件夹。");
            entries=await Task.Run(()=>Runner.Discover(path).ToList());
            if(entries.Count==0)throw new IOException("未找到 VISE，请选择含 vise_core.dll 的目录或直接拖入该文件。");
            foreach(var r in entries)Add(r);
        }catch(Runner.ScanLimitException e){
            Badge("待选择",Yellow);
            HostStatus("请选择子目录或 VISE 核心文件",Muted);
            Note(e.Message,true);return;
        }catch(Exception e){
            Badge("待选择",Yellow);
            HostStatus("请重新选择 VISE 目录",Muted);
            Note(e.GetBaseException().Message,true);return;
        }finally{Busy(false);}
        if(entries.Count>1){
            Badge("待选择",Yellow);
            HostStatus("找到多个 VISE 目录",Muted);
            Note("选择要安装到的 VISE 目录，或单独拖入对应的 vise_core.dll。");
            ShowChoices(entries);return;
        }
        Choose(entries[0]);
    }
    void Remember(Runner r){
        try{Directory.CreateDirectory(Path.GetDirectoryName(last));File.WriteAllLines(last,new[]{r.Root,r.SelectedExe??r.Scope});}
        catch(IOException){}catch(UnauthorizedAccessException){}
    }
}
