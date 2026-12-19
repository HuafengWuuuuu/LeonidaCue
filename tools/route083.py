"""Compare selected police inputs to scanner returns, per input sweep.
A scheduled selector describes routing only. Never infer a listener's level.
"""
from collections import Counter, defaultdict
from pathlib import Path
import csv
import json
import sys


def structural(source, downstream):
    # Extended mix083 columns. Never match on bus names alone.
    if len(source)<30 or len(downstream)<30 or source[:2]!=downstream[:2]:
        return False
    sid, before, gate, mask, _ = source[25:30]
    dst, after, other, out_mask, links = downstream[25:30]
    if (not all((sid,before,gate,mask,dst,after,out_mask,links)) or
            gate!=other or gate=='cross_tick' or sid==dst or not int(out_mask)):
        return False
    return any(bus==int(sid) and bits & int(mask) and gain!=0 and
               stage==int(before) and 0<=stage<execution<=int(after)
               for bus,bits,gain,stage,execution in json.loads(links))


def evaluate(rows):
    police=defaultdict(dict)
    scanner=defaultdict(dict)
    for r in rows:
        kind, bus=r[5:7]
        if kind=='police' and bus.startswith('SpchDsp_'):
            stream=police
        elif kind=='return3' and bus in ('ScannerFE','ScannerPos'):
            stream=scanner
        else:
            continue
        # Compare ordinary mode-1 sends only. Keep old unsigned maxima
        # only when no inverted channels were recorded.
        if (r[7] in ('0','3','4') or r[16]!='1' or not r[13] or
                not float(r[13])>0 or r[9]!='0' or not max(map(float,r[11:13]))>1e-5):
            continue
        key=int(r[0]),int(r[1])
        identity=int(r[3]),int(r[4]),bus
        stream[key].setdefault(identity,[]).append(r)
    summary=Counter()
    details=defaultdict(Counter)
    for t, sources in sorted(police.items()):
        returns=scanner.get(t,{})
        for identity, src in sources.items():
            d=details[identity]
            if not d:
                d['first_ms']=t[0]
            d['last_ms']=t[0]
            d['observations']+=1
            d['overlap']+=bool(returns)
            d['concurrent_sources']+=len(sources)>1
            d['multiple_returns']+=len(returns)>1
            for (node,gen,bus), dst in returns.items():
                d[f'{bus}/{node}/{gen}']+=1
            d['selector_batches']+=any(len(r)>=30 and bool(r[29]) for rows in returns.values() for r in rows)
            d['scheduled_links']+=any(structural(a,b) for a in src for rows in returns.values() for b in rows)
    # Compare with the first and last overlap for the SAME return
    # generation. These bins describe timing, not attack or reverb.
    anchors=defaultdict(list)
    for t in scanner.keys() & police.keys():
        for identity in scanner[t]:
            anchors[identity].append(t[0])
    bounds={k:(min(values),max(values)) for k,values in anchors.items()}
    for t in scanner.keys()-police.keys():
        for identity in scanner[t]:
            span=bounds.get(identity)
            if span is None:
                tag='unpaired'
            elif t[0]<span[0]:
                tag='before'
            elif t[0]>span[1]:
                tag='after'
            else:
                tag='between'
            summary['extra_return_'+tag]+=1
    for d in details.values():
        for field in ('observations','overlap','concurrent_sources','multiple_returns','selector_batches','scheduled_links'):
            summary[field]+=d[field]
        names={key.split('/')[0] for key in d if '/' in key}
        summary['+'.join(sorted(names)) or 'no_overlap']+=1
    summary.update(instances=len({key[:2] for key in details}), source_routes=len(details),
                   police_batches=len(police), scanner_batches=len(scanner),
                   scanner_without_selected_police=len(scanner.keys()-police.keys()))
    return dict(summary),details


def run(folder):
    root=Path(folder)
    with (root/'mix083.csv').open(newline='') as f:
        rows=csv.reader(f)
        next(rows)
        summary,details=evaluate(rows)
    with (root/'route083.csv').open('w',newline='') as f:
        writer=csv.writer(f)
        fields='first_ms last_ms observations overlap concurrent_sources multiple_returns selector_batches scheduled_links'.split()
        writer.writerow(['node','generation','source_bus',*fields,'overlapping_returns'])
        for key,d in details.items():
            writer.writerow([*key,*(d[k] for k in fields),json.dumps({k:v for k,v in d.items() if '/' in k})])
    print(json.dumps(summary,indent=2))


if __name__=='__main__':
    run(sys.argv[1])
