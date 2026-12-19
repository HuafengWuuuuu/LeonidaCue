using System;
using System.Drawing;
using System.Collections.Generic;
using System.Drawing.Drawing2D;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using System.Threading.Tasks;

internal sealed class InstallerForm:Form {
    static readonly Color Ink=Color.FromArgb(255,246,239), Muted=Color.FromArgb(195,193,217),
        Mint=Color.FromArgb(101,229,213), Red=Color.FromArgb(255,145,145), Line=Color.FromArgb(68,64,91),
        Base=Color.FromArgb(17,17,31), Surface=Color.FromArgb(33,32,52), Field=Color.FromArgb(47,45,69),
        Pink=Color.FromArgb(255,121,157);
    [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr window,int attribute,ref int value,int size);
    protected override void OnHandleCreated(EventArgs e){
        base.OnHandleCreated(e);
        int dark=1;DwmSetWindowAttribute(Handle,20,ref dark,sizeof(int));
    }
    protected override void OnPaintBackground(PaintEventArgs e){
        base.OnPaintBackground(e);
        // A sunset above a low skyline, painted at the window's current DPI.
        var g=e.Graphics;var saved=g.Save();
        float scale=ClientSize.Width/750f;g.ScaleTransform(scale,scale);
        g.SmoothingMode=SmoothingMode.AntiAlias;
        using(var sky=new LinearGradientBrush(new Rectangle(0,0,750,88),Color.FromArgb(47,31,64),Base,90f))
            g.FillRectangle(sky,0,0,750,88);
        var sun=new Rectangle(477,13,84,84);
        using(var glow=new LinearGradientBrush(sun,Color.FromArgb(255,183,114),Color.FromArgb(239,65,155),90f)){
            g.SetClip(new Rectangle(470,0,110,82));g.FillEllipse(glow,sun);
            using(var shade=new SolidBrush(Color.FromArgb(31,23,49)))
                for(int y=45;y<83;y+=7)g.FillRectangle(shade,472,y,92,1+(y-45)/10);
            g.ResetClip();
        }
        int[] heights={9,16,24,11,8,32,44,18,25,14,7,12,17,9,24,19,13,33,49,27,12,23,9,5};
        using(var brush=new SolidBrush(Base)){
            for(int i=0;i<heights.Length;i++){
                int h=heights[i],x=357+i*10;
                g.FillRectangle(brush,x,88-h,11,h);
                if(h>=32)g.FillRectangle(brush,x+3,81-h,2,10);
            }
        }
        g.Restore(saved);
    }
    readonly List<Runner> runners=new List<Runner>();
    readonly Button select;
    readonly ContextMenuStrip choices=new ContextMenuStrip{ShowImageMargin=false,BackColor=Field,ForeColor=Ink};
    sealed class MenuStyle:ToolStripProfessionalRenderer {
        protected override void OnRenderMenuItemBackground(ToolStripItemRenderEventArgs e){
            using(var brush=new SolidBrush(e.Item.Selected?Color.FromArgb(88,51,86):Field))
                e.Graphics.FillRectangle(brush,new Rectangle(Point.Empty,e.Item.Size));
        }
        protected override void OnRenderToolStripBorder(ToolStripRenderEventArgs e){
            using(var pen=new Pen(Line))e.Graphics.DrawRectangle(pen,0,0,e.ToolStrip.Width-1,e.ToolStrip.Height-1);
        }
    }
    readonly string last=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"LeonidaCue","runner.txt");
    readonly Label status,packInfo,gameInfo,indexInfo,badge;
    readonly Button go,undo,remove,zip;
    readonly ProgressBar progress;
    readonly ToolTip hints=new ToolTip();
    Runner Target;
    bool busy;
    string pack;

    internal InstallerForm(){
        Text="Leonida Cue Native  ·  安装管理";
        Font=new Font("Microsoft YaHei UI",10);
        AutoScaleDimensions=new SizeF(96,96);
        AutoScaleMode=AutoScaleMode.Dpi;
        DoubleBuffered=true;ClientSize=new Size(750,508);BackColor=Base;ForeColor=Ink;
        FormBorderStyle=FormBorderStyle.FixedDialog;MaximizeBox=false;StartPosition=FormStartPosition.CenterScreen;
        var logo=Caption(this,"LC",26,20,48,46,Base,15,true);
        logo.BackColor=Pink;logo.TextAlign=ContentAlignment.MiddleCenter;
        Caption(this,"Leonida Cue Native",88,15,267,33,Ink,16,true);
        Caption(this,"简体中文字幕  /  安装管理",90,46,240,23,Muted,9);
        badge=Caption(this,"正在查找",606,28,118,30,Mint,10,true);
        badge.TextAlign=ContentAlignment.MiddleCenter;
        badge.BackColor=Color.FromArgb(28,55,61);

        var top=Card(88,132);
        Caption(top,"启动器",18,10,150,30,Ink,11,true);
        Caption(top,"拖入启动程序、快捷方式、目录或 vise_core.dll",190,10,485,30,Muted,9).TextAlign=ContentAlignment.MiddleRight;
        choices.Renderer=new MenuStyle();
        select=ButtonAt(top,"请选择启动器",20,44,450,ShowChoices);
        select.TextAlign=ContentAlignment.MiddleLeft;
        select.Padding=new Padding(8,0,32,0);select.AutoEllipsis=true;select.UseMnemonic=false;
        select.Paint+=delegate(object s,PaintEventArgs e){
            int x=select.Width-21,y=select.Height/2;
            using(var pen=new Pen(Muted,2))e.Graphics.DrawLines(pen,new[]{new Point(x-5,y-2),new Point(x,y+3),new Point(x+5,y-2)});
        };
        ButtonAt(top,"选择 EXE",482,44,90,ChooseExe);
        ButtonAt(top,"选择目录",580,44,96,ChooseFolder);
        gameInfo=Caption(top,"正在查找 VISE 安装目录…",20,88,651,30,Muted,9);
        var resources=Card(232,116);
        Caption(resources,"中文字幕包",19,12,125,38,Ink,10,true);
        packInfo=Caption(resources,"自动下载或复用本地字幕包",151,12,395,38,Muted,10);
        zip=ButtonAt(resources,"离线 ZIP",566,12,110,ChooseZip);
        Put(resources,new Panel{BackColor=Line},20,58,656,1);
        Caption(resources,"音频映射表",19,65,125,38,Ink,10,true);
        indexInfo=Caption(resources,"安装时自动生成，已有有效映射时直接复用",151,65,524,38,Muted,10);
        status=Caption(this,"正在查找启动器…",28,355,693,58,Muted,10);
        progress=new ProgressBar{Style=ProgressBarStyle.Marquee,MarqueeAnimationSpeed=30,Visible=false};
        Put(this,progress,27,418,696,5);
        remove=ButtonAt(this,"卸载",26,443,90,()=>Run(3));
        remove.ForeColor=Red;
        undo=ButtonAt(this,"回滚",126,443,90,()=>Run(1));
        ButtonAt(this,"重新检查",423,443,110,()=>Run(0));
        go=ButtonAt(this,"安装或更新",543,443,181,()=>Run(2));
        go.FlatAppearance.BorderSize=0;go.BackColor=Pink;go.ForeColor=Base;
        go.FlatAppearance.MouseOverBackColor=Color.FromArgb(255,156,178);
        go.FlatAppearance.MouseDownBackColor=Color.FromArgb(251,100,151);
        go.Font=new Font(Font,FontStyle.Bold);
        go.Enabled=undo.Enabled=remove.Enabled=false;
        go.EnabledChanged+=delegate{
            go.BackColor=go.Enabled?Pink:Field;
        };
        go.BackColor=Field;
        FormClosing+=delegate(object sender,FormClosingEventArgs e){e.Cancel=busy;};
        FormClosed+=delegate{hints.Dispose();choices.Dispose();};
        AllowDrop=true;
        DragEnter+=delegate(object s,DragEventArgs e){
            if(!busy&&e.Data.GetDataPresent(DataFormats.FileDrop))e.Effect=DragDropEffects.Copy;
        };
        DragDrop+=delegate(object s,DragEventArgs e){
            var paths=e.Data.GetData(DataFormats.FileDrop) as string[];
            if(!busy&&paths!=null&&paths.Length==1)SelectPath(paths[0]);
        };
        Shown+=async delegate{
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
                    badge.Text="待选择";
                    gameInfo.Text=items.Count>0?"找到多套启动器，请选择平时使用的一套。":"未找到启动器，请选择启动程序或目录。";
                    Note("安装前请关闭游戏和启动器，并确认已安装 VISE 及 Luau 插件。");
                }
            }catch(Exception e){Note(e.Message,true);}
            finally{Busy(false);}
            if(pick>=0)Choose(runners[pick]);
        };
    }
    static bool Same(string a,string b){return String.Equals(a,b,StringComparison.OrdinalIgnoreCase);}
    static void Put(Control parent,Control c,int left,int top,int width,int height){
        c.SetBounds(left,top,width,height);parent.Controls.Add(c);
    }
    Panel Card(int y,int height){
        var card=new Panel{BackColor=Surface};
        card.Paint+=delegate(object s,PaintEventArgs e){
            using(var pen=new Pen(Line))e.Graphics.DrawRectangle(pen,0,0,card.Width-1,card.Height-1);
        };
        Put(this,card,26,y,698,height);return card;
    }
    static Label Caption(Control parent,string text,int x,int y,int w,int h,Color color,int size,bool bold=false){
        var c=new Label{Text=text,BackColor=Color.Transparent,TextAlign=ContentAlignment.MiddleLeft,ForeColor=color,AutoEllipsis=true,
            UseMnemonic=false,Font=new Font("Microsoft YaHei UI",size,bold?FontStyle.Bold:FontStyle.Regular)};
        Put(parent,c,x,y,w,h);return c;
    }
    static Button ButtonAt(Control parent,string text,int x,int y,int w,Action click){
        var b=new Button{Text=text,FlatStyle=FlatStyle.Flat,BackColor=Field,ForeColor=Ink,Cursor=Cursors.Hand};
        b.FlatAppearance.BorderColor=Line;
        b.FlatAppearance.MouseOverBackColor=Color.FromArgb(68,61,90);
        b.FlatAppearance.MouseDownBackColor=Color.FromArgb(86,68,98);
        Put(parent,b,x,y,w,38);b.Click+=delegate{click();};return b;
    }
    void Note(string text,bool error=false){
        status.ForeColor=error?Red:Muted;status.Text=text;hints.SetToolTip(status,text);
    }
    void Busy(bool value){
        busy=value;progress.Visible=value;
        foreach(Control c in Controls)if(c is Panel||c is Button)c.Enabled=!value;
        if(!value){
            go.Enabled=false;
            undo.Enabled=Setup.CanRestore(Target);
            remove.Enabled=Target!=null&&(Target.Installed||File.Exists(Target.At(Setup.Files[0])));
        }
    }
    void ChooseZip(){
        if(pack!=null){pack=null;zip.Text="离线 ZIP";packInfo.Text="自动获取";if(Target!=null)Run(0);return;}
        using(var picker=new OpenFileDialog{Filter="简体中文字幕包 |*.zip"})
            if(picker.ShowDialog(this)==DialogResult.OK){pack=picker.FileName;zip.Text="自动获取";packInfo.Text=Path.GetFileName(pack);if(Target!=null)Run(0);}
    }
    void ChooseExe(){
        using(var picker=new OpenFileDialog{Title="选择启动程序或 VISE 核心文件",Filter="启动程序、快捷方式或 VISE|*.exe;*.lnk;vise_core.dll"})
            if(picker.ShowDialog(this)==DialogResult.OK)SelectPath(picker.FileName);
    }
    void ChooseFolder(){
        using(var picker=new FolderBrowserDialog{Description="选择启动器目录或包含 vise_core.dll 的目录",ShowNewFolderButton=false}){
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
        Target=runner;
        select.Text=runner==null?"请选择启动器":runner.ToString();
        hints.SetToolTip(select,runner==null?"":runner.Root);
        if(runner!=null)Run(0);
    }
    void ShowChoices(){ShowChoices(runners);}
    void ShowChoices(List<Runner> options){
        if(options.Count==0){ChooseExe();return;}
        choices.Items.Clear();
        foreach(var candidate in options){
            var item=choices.Items.Add(candidate.ToString(),null,delegate{Choose(candidate);});
            item.Font=Font;item.ForeColor=Target==candidate?Mint:Ink;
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
        gameInfo.Text="正在查找 vise_core.dll…";indexInfo.Text="待检查";badge.Text="正在查找";
        Note("正在检查所选目录及子目录中的 VISE 组件…");
        List<Runner> entries;
        try{
            if(File.Exists(path)&&Same(Path.GetExtension(path),".lnk"))path=LinkTarget(path);
            if(String.IsNullOrWhiteSpace(path)||(!File.Exists(path)&&!Directory.Exists(path)))
                throw new IOException("路径无效，请选择本机启动程序或文件夹。");
            entries=await Task.Run(()=>Runner.Discover(path).ToList());
            if(entries.Count==0)throw new IOException("未找到 VISE，请选择含 vise_core.dll 的目录或直接拖入该文件。");
            foreach(var r in entries)Add(r);
        }catch(Exception e){
            badge.Text="待选择";gameInfo.Text="请重新选择启动程序。";indexInfo.Text="待检查";
            Note(e.GetBaseException().Message,true);return;
        }finally{Busy(false);}
        if(entries.Count>1){
            badge.Text="待选择";gameInfo.Text="找到多处安装位置，请核对完整路径。";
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
        if(runner==null){Note("请先选择启动器。");return;}
        string prompt=op==1?"恢复上一次操作前的文件？":
            op==3?"卸载插件、字幕包和映射表？\n个人设置、录音和其他 Mod 均保留。可通过回滚恢复。":null;
        if(prompt!=null&&MessageBox.Show(this,prompt+"\n\n"+runner.Root,Text,
            MessageBoxButtons.OKCancel,MessageBoxIcon.Question,MessageBoxDefaultButton.Button2)!=DialogResult.OK)return;
        Busy(true);
        bool ready=false;
        try{
            badge.Text=runner.Installed?"已安装":"未安装";
            go.Text=runner.Installed?"更新或修复":"安装";
            hints.SetToolTip(select,runner.Root);
            Action<string> report=msg=>BeginInvoke(new Action(()=>Note(msg)));
            if(op==0){
                gameInfo.Text="正在检查 VISE 和游戏文件…";
                packInfo.Text=pack==null?"检查本地字幕资源…":Path.GetFileName(pack);
                indexInfo.Text="正在校验本地映射表…";
                Note("正在检查安装条件…");
            }else{
                Note(op==1?"正在恢复文件…":op==3?"正在检查卸载条件…":"正在检查安装文件…");
                await Task.Run(delegate{
                    if(op==3)Setup.Uninstall(runner,report);
                    else Setup.Change(runner,pack,op==1,report);
                });
                Remember(runner);
                select.Text=runner.ToString();
                badge.Text=runner.Installed?"已安装":"未安装";
                go.Text=runner.Installed?"更新或修复":"安装";
                if(op!=2){pack=null;zip.Text="离线 ZIP";}
                if(op==3){
                    packInfo.Text="已移除";indexInfo.Text="已移除";
                    Note("卸载完成。保留个人设置和回滚备份，可随时重新安装。");
                    ready=true;return;
                }
            }
            var game=await Task.Run(()=>runner.CheckHost());
            gameInfo.Text="VISE 已就绪    ·    "+game;hints.SetToolTip(gameInfo,game);
            bool download=false,indexed=false;
            await Task.Run(delegate{
                Setup.CheckState(runner);
                indexed=runner.Indexed();
                download=runner.NeedsDownload(pack);
            });
            packInfo.Text=pack!=null?Path.GetFileName(pack):download?"安装时从 GitHub 下载，约 127 MiB":
                File.Exists(runner.At(Setup.Files[7]))?"简体中文 v1.2.0   ·   本地可用":"使用现有映射表，无需下载";
            hints.SetToolTip(packInfo,pack??packInfo.Text);
            indexInfo.Text=indexed?"已校验，可直接使用":"安装时自动生成，无需进入游戏等待";
            if(op==2&&!indexed)throw new IOException("映射表未通过校验，请回滚后重试。");
            ready=true;
            Note(op==1?"已恢复上一次操作前的文件。":op==2?"安装完成，字幕已就绪。进入游戏后按 F11 打开设置。":
                 "检查通过。请确认已退出游戏和启动器。");
        }catch(Exception e){
            badge.Text="请检查";
            if(op==0){gameInfo.Text="检查未完成";packInfo.Text=pack==null?"自动获取":Path.GetFileName(pack);indexInfo.Text="待检查";}
            Note(e.GetBaseException().Message,true);
        }finally{
            Busy(false);go.Enabled=ready;
        }
    }
}
