using System;
using System.IO;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

internal sealed partial class InstallerForm {
    readonly Button updateButton;
    CancellationTokenSource download;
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
            using(var cancel=new CancellationTokenSource()){
                download=cancel;
                try{
                    await Task.Run(()=>update.Download(stage,p=>{
                        BeginInvoke(new Action(()=>{
                            if(download==cancel&&!cancel.IsCancellationRequested)
                                Note(p<100?"正在下载安装器  "+p+"%":"正在校验 SHA-256…");
                        }));
                    },cancel.Token));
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
            if(owned)Setup.Cleanup(()=>File.Delete(stage));
            Busy(false);
            if(restarting)Close();
        }
    }
}
