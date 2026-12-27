using System;
using System.Drawing;
using System.Collections.Generic;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using System.Threading.Tasks;

internal sealed class InstallerForm:Form {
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
    readonly Button select,browse,go,undo,remove,rescan,addFont,deleteFont,keyButton,resetKey;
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
        indexInfo=Caption(this,"内置字幕与映射表 · 安装时写入",275,121,265,22,Muted,9);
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
        indexInfo.Text="内置字幕与映射表 · "+state;
        indexDot.ForeColor=color;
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
        undo.Visible=Setup.CanRestore(Target);
        remove.Visible=Target!=null&&(Target.Installed||File.Exists(Target.At(Setup.Files[0])));
        remove.Parent.Controls.SetChildIndex(remove,0);
        undo.Enabled=remove.Enabled=!value;
        go.Enabled=!value&&ready&&Target!=null;
        ShowKey();
        EnableFonts();
    }
    readonly Button updateButton;
    System.Threading.CancellationTokenSource download;
    async void CheckUpdate(){
        if(download!=null){
            updateButton.Enabled=false;download.Cancel();Note("正在取消下载…");return;
        }
        if(busy)return;
        bool restarting=false,owned=false;
        string exe=Application.ExecutablePath;
        string stage=exe+"."+Guid.NewGuid().ToString("N")+".tmp";
        Busy(true);
        try{
            Note("正在检查 GitHub 正式版…");
            var current=InstallerUpdate.Current();
            var update=await Task.Run(()=>InstallerUpdate.Latest(current));
            if(update==null){Note("当前安装器 v"+current+" 已是最新版本。");return;}
            string notes=update.Notes.Trim();
            if(notes.Length>500)notes=notes.Substring(0,500)+"…";
            string question="当前版本 v"+current+"    新版本 v"+update.Version+"\n\n"+
                notes+"\n\n下载并重启安装器？未应用的选择会重置。重启后仍需确认安装 Mod。";
            if(MessageBox.Show(this,question,"更新 Leonida Cue 安装器",MessageBoxButtons.OKCancel,
                MessageBoxIcon.Information,MessageBoxDefaultButton.Button2)!=DialogResult.OK){
                Note("已取消更新。");return;
            }
            bool saveAs=false;
            try{
                using(new FileStream(stage,FileMode.CreateNew,FileAccess.Write,FileShare.None,1,
                                     FileOptions.DeleteOnClose)){}
                saveAs=(File.GetAttributes(exe)&(FileAttributes.ReadOnly|FileAttributes.ReparsePoint))!=0;
            }catch(UnauthorizedAccessException){saveAs=true;}
            if(saveAs){
                using(var picker=new SaveFileDialog{Title="原位置不可写，请另存新版安装器",
                    Filter="安装器|*.exe",FileName="LeonidaInstaller-"+update.Version+".exe"}){
                    if(picker.ShowDialog(this)!=DialogResult.OK){Note("已取消更新。");return;}
                    if(File.Exists(picker.FileName))throw new IOException("请使用新的文件名，以保留已有文件。");
                    exe=picker.FileName;
                    stage=exe+"."+Guid.NewGuid().ToString("N")+".tmp";
                }
            }
            Note("正在下载安装器…");
            updateButton.Enabled=true;updateButton.Text="取消下载";
            using(var cancel=new System.Threading.CancellationTokenSource()){
                download=cancel;
                try{
                    await Task.Run(()=>update.Download(stage,p=>{
                        cancel.Token.ThrowIfCancellationRequested();
                        BeginInvoke(new Action(()=>{
                            if(download==cancel&&!cancel.IsCancellationRequested)
                                Note(p<100?"正在下载安装器  "+p+"%":"正在校验 SHA-256…");
                        }));
                    }));
                    owned=true;
                    cancel.Token.ThrowIfCancellationRequested();
                }finally{
                    download=null;updateButton.Enabled=false;updateButton.Text="检查更新";
                }
            }
            if(saveAs){
                File.Move(stage,exe);owned=false;
                Note("新版已校验，请打开 "+exe+" 继续安装。");return;
            }
            if(Target!=null)Remember(Target);
            Note("校验通过，正在重启安装器…");
            await Task.Run(()=>update.Replace(exe,stage,InstallerUpdate.Launch));
            owned=false;restarting=true;
        }catch(OperationCanceledException){Note("已取消下载，当前安装器保持不变。");}
        catch(InstallerUpdate.RecoveryRequired e){
            owned=false;
            Note("更新未完成。请按提示从备份启动原安装器。",true);
            MessageBox.Show(this,e.Message,"恢复 Leonida Cue 安装器",MessageBoxButtons.OK,MessageBoxIcon.Warning);
        }
        catch(Exception e){
            Note("更新未完成。"+e.Message+" 仍可使用本地安装功能。",true);
        }finally{
            if(owned)try{File.Delete(stage);}catch(IOException){}catch(UnauthorizedAccessException){}
            Busy(false);
            if(restarting)Close();
        }
    }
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
    async void Run(int op){
        if(busy)return;
        var runner=Target;
        if(runner==null){Note("请先选择 VISE 目录。");return;}
        string prompt=op==1?"恢复上一次操作前的文件？":
            op==3?"卸载插件、字幕资源和映射表？\n个人设置、录音和其他 Mod 均保留。可通过回滚恢复。":null;
        if(prompt!=null&&MessageBox.Show(this,prompt+"\n\n"+runner.Root,Text,
            MessageBoxButtons.OKCancel,MessageBoxIcon.Question,MessageBoxDefaultButton.Button2)!=DialogResult.OK)return;
        var fonts=PendingFonts().Select(item=>item.Path).ToArray();
        ready=false;
        Busy(true);
        try{
            Badge("正在检查",Yellow);
            go.Text=runner.Installed?"更新 / 修复":"立即安装";
            hints.SetToolTip(select,runner.Root);
            Action<string> report=msg=>BeginInvoke(new Action(()=>Note(msg)));
            if(op==0){
                HostStatus("正在检查 VISE 核心",Muted);
                IndexStatus("正在校验",Muted);
                Note("正在检查安装条件…");
            }else{
                Note(op==1?"正在恢复文件…":op==3?"正在检查卸载条件…":"正在检查安装文件…");
                await Task.Run(delegate{
                    if(op==3)Setup.Uninstall(runner,report);
                    else Setup.Change(runner,op==1,report,fonts,pendingKey);
                });
                pendingKey=null;
                if(op==2)pendingFonts.Remove(runner.Root);
                Remember(runner);
                go.Text=runner.Installed?"更新 / 修复":"立即安装";
                if(op==3){
                    ReloadInstalledFonts(runner);
                    Badge("就绪",Green);
                    IndexStatus("安装时写入",Muted);
                    Note("卸载完成。保留个人设置和回滚备份，可随时重新安装。",Green);
                    ready=true;return;
                }
            }
            string warning=await Task.Run(()=>runner.CheckHost());
            currentKey=PanelHotkey.Read(runner);
            HostStatus(warning==""?"VISE 核心已识别":"VISE 核心已识别 · 核对组件",
                warning==""?Green:Yellow,runner.Root+(warning==""?"":"\n"+warning));
            bool indexed=false;
            await Task.Run(delegate{
                Setup.CheckState(runner);
                indexed=runner.Indexed();
            });
            ReloadInstalledFonts(runner);
            IndexStatus(indexed?"已校验":"安装时写入",indexed?Green:Muted);
            if(op==2&&!indexed)throw new IOException("映射表未通过校验，请回滚后重试。");
            ready=true;
            Badge(warning==""?(runner.Installed?"已安装":"就绪"):"请检查",warning==""?Green:Yellow);
            if(currentKey==null&&pendingKey==null){
                Note("配置中的快捷键无效，将使用 =。可重新录入或恢复默认后更新。",true);return;
            }
            if(warning!=""){
                Note((op==2?"安装完成。":op==1?"已恢复文件。":"可继续安装。")+warning,Yellow);
                return;
            }
            Note(op==1?"已恢复上一次操作前的文件。":op==2?"安装完成，字幕已就绪。进入游戏后按 "+PanelHotkey.Label(currentKey)+" 打开设置。":
                 "环境检查通过，请关闭游戏后继续。",Green);
        }catch(Exception e){
            Badge("请检查",Red);
            if(op==0){
                HostStatus("VISE 检查未完成",Muted);
                IndexStatus("待检查",Muted);
            }
            Note(e.GetBaseException().Message,true);
        }finally{
            Busy(false);
        }
    }

    sealed class FontPreview:Control {
        const string Sample="罪城之声：今夜海风吹过棕榈大道 · Leonida 0123";
        const int MaxFontBytes=24*1024*1024;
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
                if(path!=null)Setup.Safe(path);
                using(var input=path==null?Assembly.GetExecutingAssembly().GetManifestResourceStream("file9"):File.OpenRead(path)){
                    if(input==null||input.Length<12||input.Length>MaxFontBytes)return false;
                    bytes=new byte[(int)input.Length];
                    int offset=0;
                    while(offset<bytes.Length){
                        int read=input.Read(bytes,offset,bytes.Length-offset);
                        if(read==0)return false;
                        offset+=read;
                    }
                }
                // An sfnt header identifies TrueType, OpenType or a font collection.
                uint signature=((uint)bytes[0]<<24)|((uint)bytes[1]<<16)|((uint)bytes[2]<<8)|bytes[3];
                if(signature!=0x00010000&&signature!=0x4F54544F&&signature!=0x74746366&&
                   signature!=0x74727565&&signature!=0x74797031)return false;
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
