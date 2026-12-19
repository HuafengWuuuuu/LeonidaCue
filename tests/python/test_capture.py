"""End-to-end LCAD writer, reader, recovery and evidence regressions."""
import lc_paths as lc
from pathlib import Path
from tempfile import TemporaryDirectory
import json, sqlite3, subprocess, sys
from capture import Capture, topology

def check_session(path,root):
    def cli(action,*args,ok=True):
        p=subprocess.run([sys.executable,lc.PROJECT / 'tools/capture.py',action,path,*args],capture_output=True,text=True)
        assert (p.returncode==0)==ok,(p.stdout[-900:],p.stderr)
        return p.stdout if ok else p.stderr+p.stdout
    c=Capture(path)
    assert sum(k=='clock' for _,k,*_ in c.events())==125
    assert c.time==3100 and not c.warnings and len(c.state['node'])==300
    assert not c.state['category'] and c.at('source',0)[8]==124*1200
    assert topology({1:[2,3],2:[4],4:[1]},1)==[2,3,4]
    perf=json.loads(cli('verify'))['perf']
    assert perf['ticks']==125 and perf['avg_callback_hz']==40 and perf['p95_interval_ms']==25
    index=path/'capture.index'
    contents=index.read_bytes()
    index.write_bytes(contents[:-25])
    assert 'index disagrees' in cli('verify',ok=False) or 'unreadable index' in cli('verify',ok=False)
    index.write_bytes(contents)
    assert json.loads(cli('inspect'))['blocks']>=3
    assert json.loads(cli('replay','--at','2010','--kind','source'))[-1]['sample']==80*1200
    assert not cli('replay','--at','2400','--category','1')
    assert len(cli('replay','--bus','2','--kind','bus').splitlines())==125
    report=json.loads(cli('analyze','--no-library'))
    assert report['observed_sources']==1 and report['station_control_candidates']==1
    assert report['final_audibility']=='unknown' and report['buses']==2
    cli('export','--no-library')
    pairs=(path/'analysis/dialogue_pairs.csv').read_text(encoding='utf-8-sig')
    assert ',51,1,3,10,11,5.0,' in pairs
    db=sqlite3.connect(path/'analysis/events.sqlite')
    assert db.execute("select count(*) from events where kind='marker'").fetchone()==(1,)
    db.close()
    assert len((path/'markers.jsonl').read_text().splitlines())==1
    if lc.DB.exists():
        import unittest
        from track_fixtures import require_track_tables
        try:
            require_track_tables()
        except unittest.SkipTest as error:
            print("SKIP capture archive comparison:", error)
        else:
            assert json.loads(cli('analyze'))['catalog']
    data=path/'capture.lcad'
    raw=data.read_bytes()
    data.write_bytes(raw[:-12])
    assert 'partial final block' in cli('verify',ok=False)
    c=Capture(path)
    list(c.events())
    assert 2000<=c.time<3100 and c.warnings
    data.write_bytes(raw[:-1]+bytes([raw[-1]^1]))
    assert 'CRC mismatch' in cli('verify',ok=False)
    data.write_bytes(b'?' +raw[1:])
    assert 'bad block header' in cli('verify',ok=False)
    data.write_bytes(raw)

def history():
    from read_survey import rows,combine
    path=lc.APP / 'leonida-voices.log'
    if not path.is_file():return
    windows=[];last={};active=False;pairs=agree=0
    for v in rows(path):
        if 'session' in v:active=v['session']==174294703
        if not active:continue
        if 'survey' in v:windows.append(v)
        if 'voice' not in v:continue
        prev=last.get(v['voice']);last[v['voice']]=v
        if not prev or not 0<v['ms']-prev['ms']<=100 or prev['state']!='unverified' or v['state']!='unverified':continue
        pairs+=1
        d=(v['sample']-prev['sample'])*2
        if all(prev[k]==v[k] for k in ('dir','ord','stream','origin','cap','codec','rate')) and v['tick']>prev['tick'] and 0<d<v['cap'] and (prev['head']+d)%v['cap']==v['head']:agree+=1
    if windows:
        totals=combine(windows)
        print('Historical 0.7.1 windows, eligible, pairs and source consumption agreement:',len(windows),totals['counts']['eligible'],pairs,agree)
        assert len(windows)==259 and totals['counts']['eligible']==158635 and pairs==agree==891

if __name__=='__main__':
    with TemporaryDirectory() as tmp:
        root=Path(tmp)
        subprocess.run([lc.BUILD / 'test_capture.exe',root],check=True)
        sessions=[p.parent for p in root.glob('*/session.json') if not json.loads(p.read_text())['error']]
        assert len(sessions)==2
        check_session(sessions[0],root)
        print('PASS verify, replay, inspect, export, analyze, recovery, checksums and repeated sessions')
    history()
