using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Linq;
using System.Text;
using System.Windows.Forms;
using System.Threading.Tasks;

internal sealed class Editor:Form {
    readonly ComboBox runners=new ComboBox{DropDownStyle=ComboBoxStyle.DropDownList};
    readonly TextBox zip=new TextBox{ReadOnly=true};
    readonly Label status=new Label{ForeColor=Color.FromArgb(56,73,100)};
    readonly RadioButton[] categories=new RadioButton[4];
    readonly CheckBox[] custom=new CheckBox[4];
    readonly Canvas canvas=new Canvas();
    readonly NumericUpDown x=new NumericUpDown(),y=new NumericUpDown();
    readonly string[] keys={"Police","NPC","Radio","Music"};
    readonly string[] labels={"警务语音","路人对白","电台节目","音乐歌词"};
    int selected;
    bool loading,dirty,busy;
    string original;
    Runner Target {get{return runners.SelectedItem as Runner;}}
    internal Editor(){
        Text="Leonida Cue Native   /   安装与字幕布局";
        Font=new Font("Microsoft YaHei UI",10);
        AutoScaleMode=AutoScaleMode.Dpi;
        ClientSize=new Size(910,630);BackColor=Color.FromArgb(246,248,251);
        FormBorderStyle=FormBorderStyle.FixedDialog;MaximizeBox=false;StartPosition=FormStartPosition.CenterScreen;
        Put(new Label{Text="启动器",TextAlign=ContentAlignment.MiddleLeft},24,18,85,31);
        Put(runners,112,19,643,32);
        ButtonAt("选择目录",766,16,120,delegate{
            using(var picker=new FolderBrowserDialog{Description="选择启动器目录、VODKA 的 app 或 LARP 的 bin"}){
                if(picker.ShowDialog()!=DialogResult.OK)return;
                try{
                    var entries=Runner.Discover(picker.SelectedPath).ToList();
                    if(entries.Count==0)throw new IOException("该目录未找到 vodka.exe 或 larp.exe。");
                    foreach(var r in entries)Add(r);
                    runners.SelectedItem=runners.Items.Cast<Runner>().First(r=>r.Root==entries[0].Root);
                }catch(Exception e){status.Text=e.Message;}
            }
        });
        Put(new Label{Text="字幕包",TextAlign=ContentAlignment.MiddleLeft},24,62,85,31);
        Put(zip,112,64,643,32);
        ButtonAt("离线 ZIP",766,60,120,delegate{
            using(var picker=new OpenFileDialog{Filter="简体中文字幕 |*.zip"}){
                if(picker.ShowDialog()==DialogResult.OK)zip.Text=picker.FileName;
            }
        });
        Put(new Label{Text="字幕布局",Font=new Font(Font,FontStyle.Bold)},24,119,130,28);
        Put(new Label{Text="勾选后可拖动预览中的字幕。未勾选的类别使用游戏原生位置。"},244,119,652,28);
        Put(canvas,244,153,640,360);
        for(int i=0;i<4;i++){
            int k=i;
            categories[i]=new RadioButton{Text=labels[i]};
            custom[i]=new CheckBox{Text="自定义"};
            Put(categories[i],24,160+i*45,108,34);Put(custom[i],135,160+i*45,92,34);
            categories[i].CheckedChanged+=delegate{if(categories[k].Checked)SelectRow(k);};
            custom[i].CheckedChanged+=delegate{
                if(loading)return;
                dirty=true;canvas.enabled[k]=custom[k].Checked;SelectRow(k);
            };
        }
        Put(new Label{Text="水平 %"},24,362,80,27);Put(new Label{Text="垂直 %"},135,362,80,27);
        Put(x,24,390,87,32);Put(y,135,390,87,32);
        foreach(var n in new[]{x,y}){
            n.Minimum=1;n.Maximum=99;
            n.ValueChanged+=delegate{
                if(loading)return;
                dirty=true;canvas.points[selected]=new Point((int)x.Value,(int)y.Value);canvas.Invalidate();
            };
        }
        ButtonAt("重置本类位置",24,444,198,delegate{
            canvas.points[selected]=Canvas.Defaults[selected];dirty=true;SelectRow(selected);
        });
        canvas.Moved=delegate(int k){dirty=true;SelectRow(k);};
        Put(status,24,535,512,85);
        ButtonAt("检查",540,554,90,delegate{Run(0);});
        ButtonAt("回滚",638,554,90,delegate{Run(1);});
        var go=ButtonAt("安装 / 保存布局",736,554,148,delegate{Run(2);});
        go.FlatStyle=FlatStyle.Flat;go.BackColor=Color.FromArgb(23,90,181);go.ForeColor=Color.White;
        runners.SelectedIndexChanged+=delegate{LoadRunner();};
        FormClosing+=delegate(object sender,FormClosingEventArgs e){e.Cancel=busy;};
        SelectRow(0);
        status.Text="正在查找启动器…";
        Shown+=async delegate{
            busy=true;Enabled=false;
            try{
                var items=await Task.Run(()=>Runner.Discover(null).ToArray());
                foreach(var item in items)Add(item);
                if(items.Length==1)runners.SelectedIndex=0;
                else status.Text=items.Length>1?"检测到多套启动器，请选择要安装的目录。":"请手动选择启动器目录。";
            }catch(Exception e){status.Text=e.Message;}
            finally{Enabled=true;busy=false;}
        };
    }
    void Add(Runner r){
        if(!runners.Items.Cast<Runner>().Any(v=>String.Equals(v.Root,r.Root,StringComparison.OrdinalIgnoreCase)))runners.Items.Add(r);
    }
    void Put(Control c,int left,int top,int width,int height){
        c.SetBounds(left,top,width,height);Controls.Add(c);
    }
    Button ButtonAt(string label,int left,int top,int width,Action action){
        var b=new Button{Text=label,BackColor=Color.White,FlatStyle=FlatStyle.Flat};
        b.FlatAppearance.BorderColor=Color.LightSteelBlue;
        Put(b,left,top,width,36);b.Click+=delegate{action();};return b;
    }
    void SelectRow(int index){
        selected=index;canvas.active=index;categories[index].Checked=true;
        loading=true;x.Value=canvas.points[index].X;y.Value=canvas.points[index].Y;loading=false;
        x.Enabled=y.Enabled=canvas.enabled[index];canvas.Invalidate();
    }
    void LoadRunner(){
        if(Target==null)return;
        loading=true;dirty=false;zip.Text="自动复用本地资源，缺失或校验失败时从 GitHub 下载 v1.2.0";
        try{
            string path=Target.At(Setup.Files[6]);Setup.Safe(path);
            original=File.Exists(path)?File.ReadAllText(path):"";
            for(int i=0;i<4;i++){
                canvas.points[i]=Canvas.Defaults[i];canvas.enabled[i]=false;
                foreach(string line in original.Split('\n')){
                    string[] pair=line.Trim().Split('=');
                    if(pair.Length!=2)continue;
                    if(pair[0]==keys[i])canvas.enabled[i]=pair[1]=="Custom";
                    int val;
                    if(!int.TryParse(pair[1],out val)||val<1||val>99)continue;
                    if(pair[0]==keys[i]+"X")canvas.points[i].X=val;
                    if(pair[0]==keys[i]+"Y")canvas.points[i].Y=val;
                }
                custom[i].Checked=canvas.enabled[i];
            }
            status.Text=(File.Exists(Target.At(Setup.Files[5]))?"已找到字幕包。":"首次安装将自动下载约 127 MiB，已有有效索引可离线使用。")+
                "\r\n更改布局后，请点击安装 / 保存布局，下次启动游戏生效。";
        }catch(Exception e){status.Text=e.Message;}
        finally{loading=false;SelectRow(0);}
    }
    string SerializeLayout(){
        if(!dirty)return null;
        var sb=new StringBuilder("[Display]\r\n");
        for(int i=0;i<4;i++){
            sb.AppendLine(keys[i]+"="+(canvas.enabled[i]?"Custom":"Native"));
            sb.AppendLine(keys[i]+"X="+canvas.points[i].X);
            sb.AppendLine(keys[i]+"Y="+canvas.points[i].Y);
        }
        return sb.ToString();
    }
    async void Run(int op){
        var runner=Target;
        if(runner==null){status.Text="请先选择启动器。";return;}
        if(op==1 && MessageBox.Show("恢复上一次安装或保存布局前的文件？\n"+runner.Root,Text,
            MessageBoxButtons.OKCancel,MessageBoxIcon.Question)!=DialogResult.OK)return;
        string pack=Path.IsPathRooted(zip.Text)?zip.Text:null, layout=SerializeLayout();
        Enabled=false;busy=true;status.Text="正在检查文件…";
        try{
            string result=await Task.Run(delegate{
                if(op==0)return "检查通过。游戏目录为 "+runner.Check(pack);
                if(op==2 && layout!=null){
                    string path=runner.At(Setup.Files[6]);Setup.Safe(path);
                    if((File.Exists(path)?File.ReadAllText(path):"")!=original)throw new IOException("布局已在外部修改，请重新打开。");
                }
                Setup.Change(runner,pack,layout,op==1,msg=>BeginInvoke(new Action(()=>status.Text=msg)));
                return op==1?"已回滚。":"安装与布局已就绪。下次启动游戏生效。";
            });
            if(op!=0){LoadRunner();runners.Refresh();}
            status.Text=result;
        }catch(Exception e){status.Text=e.Message;}
        finally{Enabled=true;busy=false;}
    }
}

internal sealed class Canvas:Panel {
    internal static readonly Point[] Defaults={new Point(50,28),new Point(50,45),new Point(50,61),new Point(50,74)};
    internal Point[] points=(Point[])Defaults.Clone();
    internal bool[] enabled=new bool[4];
    internal int active;
    internal Action<int> Moved;
    readonly string[] samples={"调度  |  请留意附近车辆","路人  |  晚上一起去海边吗？","电台  |  接下来请欣赏","♪  沿着海岸一路向南  ♪"};
    readonly Rectangle[] hit=new Rectangle[4];
    int dragged=-1;
    Point offset;
    internal Canvas(){DoubleBuffered=true;}
    protected override void OnPaint(PaintEventArgs e){
        var g=e.Graphics;
        using(var bg=new LinearGradientBrush(ClientRectangle,Color.FromArgb(35,58,85),Color.FromArgb(13,23,41),90f))g.FillRectangle(bg,ClientRectangle);
        using(var grid=new Pen(Color.FromArgb(24,255,255,255))){
            for(int i=1;i<4;i++){g.DrawLine(grid,i*Width/4,0,i*Width/4,Height);g.DrawLine(grid,0,i*Height/4,Width,i*Height/4);}
        }
        var format=TextFormatFlags.HorizontalCenter|TextFormatFlags.VerticalCenter|TextFormatFlags.NoPrefix;
        TextRenderer.DrawText(g,"游戏原生字幕区域",Font,new Rectangle(0,Height*86/100,Width,Height/10),Color.LightSteelBlue,format);
        foreach(int i in Enumerable.Range(0,4).OrderBy(k=>k==active?1:0)){
            if(!enabled[i]){hit[i]=Rectangle.Empty;continue;}
            int w=Math.Min(Width,TextRenderer.MeasureText(samples[i],Font).Width+24),h=Font.Height+14;
            var r=hit[i]=new Rectangle(Math.Max(0,Math.Min(Width-w,points[i].X*Width/100-w/2)),
                Math.Max(0,Math.Min(Height-h,points[i].Y*Height/100-h/2)),w,h);
            g.FillRectangle(i==active?Brushes.RoyalBlue:Brushes.Black,r);
            TextRenderer.DrawText(g,samples[i],Font,r,Color.White,format);
        }
    }
    protected override void OnMouseDown(MouseEventArgs e){
        if(e.Button!=MouseButtons.Left)return;
        foreach(int i in Enumerable.Range(0,4).OrderByDescending(k=>k==active)){
            if(!hit[i].Contains(e.Location))continue;
            dragged=i;offset=new Point(points[i].X*Width/100-e.X,points[i].Y*Height/100-e.Y);
            Capture=true;Moved(i);return;
        }
    }
    protected override void OnMouseMove(MouseEventArgs e){
        Cursor=hit.Any(r=>r.Contains(e.Location))?Cursors.SizeAll:Cursors.Default;
        if(dragged<0||!Capture)return;
        points[dragged]=new Point(Math.Max(1,Math.Min(99,(e.X+offset.X)*100/Width)),Math.Max(1,Math.Min(99,(e.Y+offset.Y)*100/Height)));
        Moved(dragged);
    }
    protected override void OnMouseUp(MouseEventArgs e){dragged=-1;Capture=false;}
}
