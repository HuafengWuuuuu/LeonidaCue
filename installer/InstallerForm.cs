using System;
using System.Drawing;

using System.IO;
using System.Linq;

using System.Windows.Forms;
using System.Threading.Tasks;

internal sealed class InstallerForm:Form {
    readonly ComboBox runners=new ComboBox{DropDownStyle=ComboBoxStyle.DropDownList};
    readonly TextBox zip=new TextBox{ReadOnly=true};
    readonly Label status=new Label{ForeColor=Color.FromArgb(56,73,100)};
    Runner Target {get{return runners.SelectedItem as Runner;}}
    internal InstallerForm(){
        Text="Leonida Cue Native   /   安装与更新";
        Font=new Font("Microsoft YaHei UI",10);
        AutoScaleMode=AutoScaleMode.Dpi;
        ClientSize=new Size(910,265);BackColor=Color.FromArgb(246,248,251);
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
        Put(status,24,106,860,82);
        ButtonAt("检查",540,202,90,delegate{Run(0);});
        ButtonAt("回滚",638,202,90,delegate{Run(1);});
        var go=ButtonAt("安装或更新",736,202,148,delegate{Run(2);});
        go.FlatStyle=FlatStyle.Flat;go.BackColor=Color.FromArgb(23,90,181);go.ForeColor=Color.White;
        runners.SelectedIndexChanged+=delegate{LoadRunner();};
        FormClosing+=delegate(object sender,FormClosingEventArgs e){e.Cancel=busy;};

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
    bool busy;
    void LoadRunner(){
        if(Target==null)return;
        zip.Text="自动复用本地资源，缺失或校验失败时从 GitHub 下载 v1.2.0";
        status.Text=(File.Exists(Target.At(Setup.Files[Setup.PackIndex]))?"已找到字幕包，安装前将校验。":"首次安装将自动下载约 127 MiB，已有有效索引可离线使用。")+
            "\r\n进游戏按 F11 打开面板，点击「编辑字幕布局」调整各类字幕的位置、大小和对齐方式。";
    }
    async void Run(int op){
        var runner=Target;
        if(runner==null){status.Text="请先选择启动器。";return;}
        if(op==1 && MessageBox.Show("恢复上一次安装或更新前的文件？\n"+runner.Root,Text,
            MessageBoxButtons.OKCancel,MessageBoxIcon.Question)!=DialogResult.OK)return;
        string pack=Path.IsPathRooted(zip.Text)?zip.Text:null;
        Enabled=false;busy=true;status.Text="正在检查文件…";
        try{
            string result=await Task.Run(delegate{
                if(op==0)return "检查通过。游戏目录为 "+runner.Check(pack);
                Setup.Change(runner,pack,op==1,msg=>BeginInvoke(new Action(()=>status.Text=msg)));
                return op==1?"已回滚。":"安装完成。进游戏按 F11，点击「编辑字幕布局」。";
            });
            if(op!=0){LoadRunner();runners.Refresh();}
            status.Text=result;
        }catch(Exception e){status.Text=e.Message;}
        finally{Enabled=true;busy=false;}
    }
}
