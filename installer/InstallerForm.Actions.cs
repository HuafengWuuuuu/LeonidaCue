using System;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

internal sealed partial class InstallerForm {
    string localCatalog;
    bool catalogReady;

    void CatalogStatus(){
        localCatalogButton.Text=localCatalog==null?"本地包…":"已选本地";
        hints.SetToolTip(localCatalogButton,localCatalog??"选择字幕库 ZIP 或 catalog.bin");
        if(catalogReady)IndexStatus("字幕库已就绪 · 直接复用",Green);
        else if(localCatalog!=null)IndexStatus("已选本地字幕库 · 安装时写入",Green);
        else IndexStatus("需获取字幕库 · 自动下载",Yellow);
    }
    void ShowCatalogChoices(){
        if(localCatalog==null){PickCatalog();return;}
        ClearMenu();
        choices.Items.Add("重新选择本地包…",null,delegate{PickCatalog();});
        choices.Items.Add("清除本地包选择",null,delegate{localCatalog=null;CatalogStatus();});
        choices.Show(localCatalogButton,0,localCatalogButton.Height);
    }
    async void PickCatalog(){
        string path;
        using(var picker=new OpenFileDialog{Title="选择本地字幕库",Filter="字幕库 ZIP 或 catalog.bin|*.zip;catalog.bin"}){
            if(picker.ShowDialog(this)!=DialogResult.OK)return;
            path=picker.FileName;
        }
        Busy(true);
        try{
            Note("正在校验本地字幕库…");
            await Task.Run(()=>{using(CatalogPackage.Import(path)){}});
            localCatalog=path;
            CatalogStatus();
            Note("本地字幕库校验通过。",Green);
        }catch(Exception e){Note(e.Message,true);}
        finally{Busy(false);}
    }
    void EndCatalogDownload(){
        if(download==null)return;
        download=null;
        updateButton.Text="检查更新";
        updateButton.Enabled=false;
        progress.Style=ProgressBarStyle.Marquee;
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
        if(op==0)ready=false;
        Busy(true);
        try{
            Badge("正在检查",Yellow);
            go.Text=runner.Installed?"更新 / 修复":"立即安装";
            hints.SetToolTip(select,runner.Root);
            if(op==0){
                HostStatus("正在检查 VISE 核心",Muted);
                IndexStatus("正在校验字幕库",Muted);
                Note("正在检查安装条件…");
            }else{
                Note(op==1?"正在恢复文件…":op==3?"正在检查卸载条件…":"正在检查安装文件…");
                using(var cancel=new CancellationTokenSource()){
                    Action<string> report=msg=>BeginInvoke(new Action(()=>{
                        EndCatalogDownload();
                        Note(msg);
                    }));
                    Action<int> percent=value=>BeginInvoke(new Action(()=>{
                        if(cancel.IsCancellationRequested)return;
                        download=cancel;
                        updateButton.Text="取消下载";
                        updateButton.Enabled=true;
                        progress.Style=ProgressBarStyle.Continuous;
                        progress.Value=value;
                        Note("正在下载字幕库 "+value+"%…");
                    }));
                    try{
                        await Task.Run(delegate{
                            if(op==3)Setup.Uninstall(runner,report);
                            else Setup.Change(runner,op==1,report,fonts,pendingKey,localCatalog,percent,cancel.Token);
                        });
                    }finally{EndCatalogDownload();}
                }
                pendingKey=null;
                if(op==2)pendingFonts.Remove(runner.Root);
                Remember(runner);
                go.Text=runner.Installed?"更新 / 修复":"立即安装";
                if(op==3){
                    ReloadInstalledFonts(runner);
                    Badge("就绪",Green);
                    catalogReady=false;
                    CatalogStatus();
                    Note("卸载完成。保留个人设置和回滚备份，可随时重新安装。",Green);
                    ready=true;return;
                }
            }
            string warning=await Task.Run(()=>runner.CheckHost());
            currentKey=PanelHotkey.Read(runner);
            HostStatus(warning==""?"VISE 核心已识别":"VISE 核心已识别 · 核对组件",
                warning==""?Green:Yellow,runner.Root+(warning==""?"":"\n"+warning));
            await Task.Run(delegate{
                Setup.CheckState(runner);
                catalogReady=runner.Indexed();
            });
            ReloadInstalledFonts(runner);
            CatalogStatus();
            if(op==2&&!catalogReady)throw new IOException("字幕库未通过校验，请回滚后重试。");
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
        }catch(OperationCanceledException){
            Badge(runner.Installed?"已安装":"就绪",Green);
            Note("已取消字幕库下载，可重试安装或选择本地包。");
        }catch(Exception e){
            Badge("请检查",Red);
            if(op==0){
                HostStatus("VISE 检查未完成",Muted);
                IndexStatus("待检查",Muted);
            }
            Note(e.Message,true);
        }finally{
            Busy(false);
        }
    }

}
