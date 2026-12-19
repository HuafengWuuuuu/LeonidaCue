"""Offline, per-session association audit. Never infer NPC membership from proximity."""
import argparse
from collections import Counter, defaultdict
import csv
import json
from pathlib import Path

NA = 0xffffffff
ROOT = Path(r'E:\Game\vodka-win64-070-1816\app\leonida-diagnostics')


def audit(rows):
    candidates, visible, native = set(), set(), set()
    samples = defaultdict(list)
    ranges = defaultdict(list)
    reasons = defaultdict(Counter)
    observer = None
    ped_observer = None
    solo = defaultdict(set)
    decisions = Counter()
    codes = ('direct','native','no_getter','constant_zero','no_position','changed',
             'unknown','no_player','pending','expired','read_limit','no_station',
             'no_sound','multiple','no_signal')
    times = []
    losses = defaultdict(Counter)
    picks = defaultdict(Counter)
    groups = Counter()
    status = Counter()
    truncated = 0
    last = 0
    for r in rows:
        if not r.get('value'):
            truncated += 1
            continue
        ms, token, kind, value = map(int, (r['ms'],r['token'],r['kind'],r['value']))
        last = max(ms, last)
        event = r['event']
        if event == 'ped_position_init':
            ped_observer = value
        if event == 'ped_position_fault':
            decisions['observer_faults'] = value
        if kind == 1 and token:
            if event in ('solo_member','solo_emitter','solo_unknown'):
                solo[event].add(token)
            if event in ('party_start','party_switch','party_wait'):
                decisions[event] += 1
        if event == 'position_init':
            observer = value
        if kind in (2,3) and event == 'range_reason':
            reasons[kind][codes[value] if value<len(codes) else f'code_{value}'] += 1
        if event == 'spatial_us':
            times.append(value)
        if event == 'npc_scan':
            groups['scans'] += 1
            issue = int(r['handle']) >> 8
            for i, name in enumerate(('table','member','component','voice_list','virtual_query',
                                      'request','sound_handle','sound_type','node')):
                if issue & (1 << i):
                    groups['gap_'+name] += 1
            groups['with_pairs'] += int(bool(value & 0xffff0000))
            groups['partial'] += int(bool(value >> 32))
        if kind == 1 and token:
            if event == 'candidate':
                candidates.add(token)
            elif event == 'visible':
                visible.add(token)
            elif event == 'native_priority':
                native.add(token)
            elif event.startswith('npc_') and event != 'npc_limit':
                status[event] += 1
                samples[token].append((ms,event,value >> 50,(value >> 32)&0x1ffff,
                                       value & NA, bool(value & (1<<49))))
        if kind in (2,3) and event in ('not_loudest','not_nearest') and token:
            losses[kind,event][token] += 1
        if kind in (2,3) and event == 'distance_pick':
            picks[kind]['range_selections'] += 1
            picks[kind]['overrode_loudness'] += int(int(r['handle']) != value)
        if kind in (2,3) and event in ('range_lead','range_other'):
            ranges[kind,ms].append((r['station'],bool(token),event=='range_lead',
                                    value & NA, (value >> 40) & 255))

    def coverage(tokens):
        stats = Counter()
        for token in tokens:
            obs = samples[token]
            matches = [r for r in obs if r[1]=='npc_unique']
            keys = {(r[2],r[3]) for r in matches}
            if not obs:
                stats['unsampled'] += 1
            elif len(keys)>1 or any(r[1]=='npc_conflict' for r in obs):
                stats['conflict'] += 1
            elif matches:
                stats['unique'] += 1
                if len({r[0] for r in matches})>=2:
                    stats['repeated'] += 1
                if len(matches)==len(obs) and len(matches)>=2:
                    stats['stable_all_samples'] += 1
            else:
                stats['no_verified_link'] += 1
        return dict(tokens=len(tokens),unique=stats['unique'],repeated=stats['repeated'],
                    stable_all_samples=stats['stable_all_samples'],conflict=stats['conflict'],
                    unsampled=stats['unsampled'],no_verified_link=stats['no_verified_link'],
                    unique_pct=round(100*stats['unique']/len(tokens),2) if tokens else None)

    def broadcast(kind):
        stats=Counter(picks[kind])
        for reason in ('not_loudest','not_nearest'):
            events=losses[kind,reason]
            if events:
                stats[reason+'_events']=sum(events.values())
                stats[reason+'_tickets']=len(events)
        for (k,ms),batch in ranges.items():
            if k!=kind:
                continue
            stats['ticks']+=1
            stats['nodes']+=len(batch)
            stats['complete_nodes']+=sum(d!=NA and not m for _,_,_,d,m in batch)
            eligible=[row for row in batch if row[1]]
            stats['eligible']+=len(eligible)
            stats['eligible_complete']+=sum(d!=NA and not m for _,_,_,d,m in eligible)
            if len({row[0] for row in eligible})<2:
                continue
            stats['competing_ticks']+=1
            if any(row[3]==NA or row[4] for row in eligible):
                stats['incomplete']+=1
                continue
            leader={row[0] for row in eligible if row[2]}
            distance=min(row[3] for row in eligible)
            nearest={row[0] for row in eligible if row[3]==distance}
            if len(nearest)!=1 or len(leader)!=1:
                stats['tie_or_no_leader']+=1
            else:
                stats['comparable']+=1
                stats['different_station']+=int(nearest!=leader)
        report=dict(stats)
        if reasons[kind]:
            report['contest_position_samples']=dict(reasons[kind])
        return report

    groups_seen = defaultdict(set)
    for token in candidates:
        for ms,event,party,person,dist,passed in samples[token]:
            if event=='npc_unique' and passed:
                groups_seen[party].add(person)
    groups['distinct_linked_rosters']=len(groups_seen)
    groups['rosters_with_multiple_speakers']=sum(len(v)>1 for v in groups_seen.values())
    times.sort()
    located = solo['solo_member'] | solo['solo_emitter']
    unlocated = solo['solo_unknown'] - located
    pedestrian = dict(observer=ped_observer,individual_tokens=len(located | unlocated),
                      via_member=len(solo['solo_member']),via_emitter=len(solo['solo_emitter']),
                      located=len(located),unlocated=len(unlocated),decisions=dict(decisions))
    return dict(last_ms=last,position_init=observer,pedestrian=pedestrian,incomplete_rows=truncated,scans=dict(groups),samples=dict(status),
                npc_candidates=coverage(candidates),npc_visible=coverage(candidates & visible),
                npc_native_blocked=coverage(candidates & native),radio=broadcast(2),music=broadcast(3),
                spatial_us=dict(n=len(times),p95=times[(len(times)*95-1)//100] if times else None,
                                peak=max(times,default=None),over_3000=sum(t>3000 for t in times)))


if __name__ == '__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('trace',type=Path,nargs='?')
    args=parser.parse_args()
    path=args.trace or max((p for pat in ('LC08[89]-*.tsv','LC081[0123456789]-*.tsv') for p in ROOT.glob(pat)),key=lambda p:p.stat().st_mtime,default=None)
    if path is None:
        parser.error('No spatial session yet')
    with path.open(encoding='utf-8-sig',newline='') as f:
        result=audit(csv.DictReader(f,delimiter='\t'))
    result['file']=str(path)
    result['near_trace_limit']=path.stat().st_size>=16*1024*1024-1024
    print(json.dumps(result,indent=2,ensure_ascii=False))
