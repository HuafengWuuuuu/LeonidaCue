"""Recompute player eligibility from completed frame evidence; never infer audibility."""
import ast
import csv
import json
import math
import struct
from collections import Counter, defaultdict
from pathlib import Path


def read(path, name):
    with (path / (name+'.csv')).open(encoding='utf-8-sig') as f:
        yield from csv.DictReader(f)


def write(path, name, columns, rows):
    with (path / (name+'.csv')).open('w', newline='', encoding='utf-8-sig') as f:
        w=csv.writer(f)
        w.writerow(columns.split())
        w.writerows(rows)


def number(bits):
    return struct.unpack('<f',struct.pack('<I',int(bits)))[0]


def identity(row):
    return int(row['node']),int(row['generation'])


def candidate(frame, sample, ref, tracks):
    if frame['state']!='player_on':
        return frame['state']
    if sample['control']!=frame['control']:
        return 'other_control'
    if sample['owner_station']!=frame['station']:
        return 'unverified_owner'
    if sample['paused']!='0':
        return 'paused_or_unknown'
    if not ref:
        return 'unresolved_resource'
    kind,asset=ref
    track=f"{int(frame['track']):08x}"
    native=tracks.get(track)
    if kind=='music':
        if not native or native[0]!=asset:
            return 'different_track'
        duration=number(frame['duration_bits'])
        position=number(frame['position_bits'])
        if not (math.isfinite(duration) and abs(duration*1000-native[1])<=2 and 0<=position<duration):
            return 'bad_clock'
    return 'player_link'


def classify(path,tracks):
    frames={r['ms']:r for r in read(path,'radio_frames')}
    # A parked or absent source must not bridge an intervening switch, even on a rapid return.
    epochs={}
    epoch=0
    for ms,r in frames.items():
        context=tuple(r[f] for f in ('state','car','station','control','track'))
        if not epoch or context!=last:epoch+=1
        epochs[ms]=epoch
        last=context
    rows={identity(r):r for r in read(path,'sources')}
    stems={identity(r):r for r in read(path,'exact_stems')}
    refs={}
    for k,r in rows.items():
        if r['layout'] not in ('2','37'):continue
        items=ast.literal_eval(r['matches_or_candidates'] or '[]')
        if isinstance(items,list) and len(items)==1:refs[k]=items[0]
    reasons=defaultdict(Counter)
    accepted=defaultdict(list)
    evidence=[]
    segments=[]
    ends={}
    changed=set()
    progression=Counter()
    owners=defaultdict(Counter)
    vehicle_checks=defaultdict(Counter)
    stem_samples=Counter()
    for x in read(path,'radio_samples'):
        key=identity(x)
        if key not in stems:continue
        st=stems[key]
        stem_samples[key]+=1
        if (int(st['stream'],16),st['samples'],st['rate'],st['channels'])!=(
                int(x['stream']),x['samples'],x['rate'],x['channels']):
            changed.add(key)
        elif (x['fmt_codec'],x['fmt_samples'],x['fmt_rate'],x['fmt_channels'])!=(
                '11',x['samples'],x['rate'],x['channels']):
            changed.add(key)
    prev={}
    for x in read(path,'radio_samples'):
        key=identity(x)
        frame=frames[x['ms']]
        ref=refs.get(key)
        if key not in stems and (not ref or ref[0]!='radio'):continue
        if x['owner_station']!='4294967295':
            owners[key][f"{int(x['owner_station']):08x}"]+=1
            for field in ('cars_current','cars_tuned'):
                vehicle_checks[key][field]+=int(int(x[field])>0)
        status=candidate(frame,x,ref,tracks)
        if key in changed:status='changed_format_or_key'
        t=int(x['ms'])
        context=tuple(frame[f] for f in ('car','station','control','track'))
        old=prev.get(key)
        pos=int(x['sample'])
        prev[key]=(t,context,status,pos,number(frame['position_bits']),epochs[x['ms']])
        advancing=(old is not None and 0<t-old[0]<=200 and old[5]==epochs[x['ms']] and
                   old[1]==context and pos>old[3])
        if advancing:progression[key,status]+=1
        if status=='player_link':
            if not advancing or old[2]!=status:
                status='waiting_progress'
            elif ref[0]=='music' and not number(frame['position_bits'])>old[4]:
                status='waiting_clock'
            else:
                accepted[key].append(t)
                if key not in ends or ends[key][1]!=old[0]:
                    ends[key]=[t,t,*key,*ref,*context,1]
                    segments.append(ends[key])
                else:
                    ends[key][1]=t
                    ends[key][-1]+=1
        if status!='player_link':ends.pop(key,None)
        reasons[key][status]+=1
        evidence.append((t,*key,*context,status))
    write(path,'player_evidence','ms node generation car station control track decision',evidence)
    write(path,'radio_origin','node generation sampled unique_owner_observations station_counts matching_car_frames matching_tuned_frames',
          ((*k,sum(v.values()),sum(owners[k].values()),json.dumps(owners[k],sort_keys=True),
            vehicle_checks[k]['cars_current'],vehicle_checks[k]['cars_tuned']) for k,v in reasons.items()))
    write(path,'player_windows','first_ms last_ms node generation kind asset car station control track observations',segments)
    write(path,'stem_audit','node generation observations advances_while_linked changes_or_conflicts',
          ((*k,stem_samples[k],progression[k,'player_link']+progression[k,'unresolved_resource'],int(k in changed))
           for k in stems))
    decisions=Counter()
    summary=Counter()
    kept=[]
    def results():
        for key,r in rows.items():
            ref=refs.get(key)
            kind,asset=ref or ('','')
            routes=set(ast.literal_eval(r['positive_input']))
            radio=any(v.startswith(('Radio','Music')) for v in routes)
            speech=any(v.startswith(('Speech','SpchDsp','Scanner')) for v in routes)
            if key in changed:
                decision='inconsistent_metadata'
            elif kind in ('police','npc'):
                decision='dialogue_candidate'
            elif kind in ('radio','music'):
                checks=reasons[key]
                if accepted.get(key):
                    decision='player_candidate'
                elif checks and set(checks)<={'no_player_car','radio_off','other_control','different_track'}:
                    decision='outside_player_radio'
                else:
                    decision='pending_radio'
            elif (key in stems and stems[key]['decision']=='ambiguous') or (r['matches_or_candidates'] and r['matches_or_candidates']!='[]'):
                decision='ambiguous'
            elif radio or speech:
                decision='unmapped_target_route'
            elif 'SFX Mix' in routes:
                decision='sfx_route_only'
            else:
                decision='unclassified'
            decisions[decision]+=1
            if key in stems:summary[decision]+=1
            record=(*key,r['layout'],r['stream'],kind,asset,decision,len(accepted.get(key,())),
                    json.dumps(reasons.get(key,{}),sort_keys=True),','.join(sorted(routes)))
            if decision in ('dialogue_candidate','player_candidate'):kept.append(record)
            yield record
    head='node generation layout stream kind asset decision accepted_frames evidence positive_routes'
    write(path,'source_selection',head,results())
    write(path,'subtitle_candidates',head,kept)
    result=dict(all_sources=decisions,layout25=summary,states=Counter(x['state']for x in frames.values()),
                frames=len(frames),candidates=len(kept),audibility='deferred',
                player_assets=len({(x[4],x[5]) for x in segments}),player_windows=len(segments),
                unobserved_stems=sum(not stem_samples[k] for k in stems),
                metadata_changes=len(changed))
    (path/'selection.json').write_text(json.dumps(result,indent=2),encoding='utf8')
    return result


if __name__=='__main__':
    import sys
    from capture import library
    path=Path(sys.argv[1])
    result=classify(path,library()[3])
    print(json.dumps(result,indent=2))
