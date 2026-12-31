using System;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using System.Windows.Forms;

internal sealed partial class InstallerForm {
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

}
