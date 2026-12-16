"""Report confirmed presentation separately from cue selection. Can read a live file."""
import csv,sys,io
from pathlib import Path
from collections import Counter
from statistics import median
ROOT=Path('E:/Game/vodka-win64-070-1816/app/leonida-diagnostics')
def inspect(path):
    raw=path.read_bytes()
    rows=list(csv.DictReader(io.StringIO(raw[:raw.rfind(b'\n')+1].decode('utf8')),delimiter='\t'))
    print(path)
    if not rows:print('Waiting for first complete event');return
    print('elapsed ms',rows[-1]['ms'],'events',dict(Counter(r['event'] for r in rows)))
    for kind,label in enumerate(('警务库','路人','电台节目','歌词')):
        events=[r for r in rows if int(r['kind'])==kind and int(r['token'])]
        def ids(event):return {r['token'] for r in events if r['event']==event}
        candidates=ids('candidate')
        shown=ids('visible');sent=ids('submitted');blocked=ids('native_priority')
        print(label,'候选',len(candidates),'原生优先且未显示',len(blocked-shown),'已提交',len(sent),
              '确认显示',len(shown),'提交后未确认',len(sent-shown),'其他未提交',len(candidates-sent-blocked))
    confirmed=Counter(r['token'] for r in rows if r['event']=='visible')
    by_handle=Counter(r['handle'] for r in rows if r['event']=='visible')
    print('确认过的不同候选',len(confirmed),'跨显示编号的候选',sum(n>1 for n in confirmed.values()),
          '多行确认组',sum(n>1 for n in by_handle.values()),'最多同时确认',max(by_handle.values(),default=0))
    pending={};delay=[];late=[];wrong=[]
    for r in rows:
        key=r['token'],r['handle']
        if r['event']=='submitted':
            pending[key]=r
            if int(r['end'])-int(r['pos'])!=int(r['value']):wrong.append(key)
        if r['event']=='visible':
            x=pending.pop(key,None)
            if x is None:wrong.append(key);continue
            d=int(r['ms'])-int(x['ms'])
            delay.append(d)
            if d>=int(x['value']):late.append(key)
        if r['event'] in ('retired','replaced','not_confirmed','reset','text_mismatch'):pending.pop(key,None)
    print('提交到确认中位 ms',median(delay) if delay else 'n/a','确认时已过期',len(late),'时长或编号异常',len(wrong),'待确认',len(pending))
    samples=sum(int(r['handle']) for r in rows if r['event']=='scans_us')
    if samples:
        print('平均扫描耗时 ms',round(sum(int(r['value']) for r in rows if r['event']=='scans_us')/samples/1000,3),
              '峰值 ms',max([int(r['value']) for r in rows if r['event']=='peak_us'] or [0])/1000)
    print('仅统计游戏显示列表及文本匹配，不代表玩家目视确认或全游戏覆盖率。')
if __name__=='__main__':
    f=Path(sys.argv[1]) if len(sys.argv)>1 else max(ROOT.glob('LC08[012]-*.tsv'),key=lambda p:p.stat().st_mtime_ns,default=None)
    if not f:raise SystemExit('No 0.8.x session yet')
    inspect(f)
