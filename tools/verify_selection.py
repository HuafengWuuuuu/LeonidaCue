"""Read-only independent integrity and eligibility checks for a complete offline analysis."""
from collections import Counter
import json
from pathlib import Path
from broadcast_filter import identity,read


def check(path):
    def require(test,issue):
        if not test:
            raise ValueError(issue)

    report=json.loads((path/'report.json').read_text(encoding='utf8'))
    summary=json.loads((path/'selection.json').read_text(encoding='utf8'))
    require(not report['missing_refs'] and set(report['warnings'])<={'no clean shutdown'},'integrity warning')
    require(report['selection']==summary,'selection out of sync with analysis')
    selected={identity(r):r for r in read(path,'subtitle_candidates')}
    frames={int(r['ms']):r for r in read(path,'radio_frames')}
    require(len(frames)==summary['frames']==report['perf']['ticks'],'missing frames')
    raw={identity(r) for r in read(path,'sources')}
    require(len(raw)==report['observed_sources'],'duplicate object identity')
    exact={identity(r):r for r in read(path,'exact_stems')}
    require(set(exact)=={identity(r) for r in read(path,'sources') if r['layout']=='37'},'stem coverage')
    require(all(int(r['observations'])>0 and r['changes_or_conflicts']=='0' for r in read(path,'stem_audit')),
            'unstable or missing stem metadata')
    decisions=Counter()
    for row in read(path,'source_selection'):
        k=identity(row)
        require(k in raw,'duplicate or unexpected selection row')
        raw.remove(k)
        decisions[row['decision']]+=1
        require((k in selected)==(row['decision'] in {'player_candidate','dialogue_candidate'}),'selection leak')
        if k in selected:
            require(row['asset'] and row['kind'],'no catalog asset')
            if k in exact:require(exact[k]['decision']=='exact' and exact[k]['asset']==row['asset'],'stem conflict')
    require(not raw and decisions==summary['all_sources'],'incomplete exclusion ledger')
    linked=Counter()
    for row in read(path,'player_evidence'):
        if row['decision']!='player_link':continue
        k=identity(row)
        frame=frames[int(row['ms'])]
        require(k in selected and selected[k]['decision']=='player_candidate','unexpected player link')
        require(frame['state']=='player_on' and frame['car']!='0' and
                frame['station']==frame['current'] and frame['manager_on']==frame['started']==frame['car_on']=='1',
                'background or off frame accepted')
        require(all(row[f]==frame[f] for f in ('car','control','station','track')),'player state mismatch')
        if selected[k]['kind']=='music':
            require(selected[k]['asset']==f"{int(frame['track']):08x}",'other song')
        linked[k]+=1
    windows=Counter()
    for row in read(path,'player_windows'):
        k=identity(row)
        require(k in linked,'unverified window')
        for t,f in frames.items():
            if int(row['first_ms'])<=t<=int(row['last_ms']):
                require(f['state']=='player_on' and all(row[j]==f[j] for j in ('car','control','station','track')),
                        'window crosses switch')
        windows[k]+=int(row['observations'])
    require(windows==linked and sum(windows.values())==sum(int(x['accepted_frames']) for x in selected.values()),
            'window accounting')
    print('PASS frames, source partition, all 0x25 identities, no off/switch leakage, windows:',
          len(frames),sum(decisions.values()),len(exact),sum(linked.values()))


if __name__=='__main__':
    import sys
    check(Path(sys.argv[1]))
