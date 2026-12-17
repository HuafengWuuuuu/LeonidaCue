"""Recheck historical filter flags against the send export without changing the session."""
from collections import Counter, defaultdict
import csv
import json
from pathlib import Path
import sys

from capture import Capture
from gain083 import mode1


def audit(session, export):
    by_input = defaultdict(list)
    for_input = ('ms', 'tick', 'input', 'binding')
    direct = defaultdict(Counter)
    with Path(export).open(newline='') as f:
        for row in csv.DictReader(f):
            key = tuple(int(row[field]) for field in for_input)
            by_input[key].append(row)

    cap = Capture(session)
    pending = set()
    groups = defaultdict(Counter)

    def flush():
        for i in pending:
            t, v = cap.state['input'].get((i, 0), (0, ()))
            if len(v) < 14:
                continue
            rows = by_input.pop((t, v[10], i, v[0]), ())
            if not rows:
                continue
            enabled = 0
            for slot in range(7):
                when, fx = cap.state['filter'].get((i, slot), (None, ()))
                if t == when and fx and fx[0] == v[0] and fx[2]:
                    enabled |= 1 << slot
            old = bool(v[12] & enabled)
            for r in rows:
                c = groups[r['kind']]
                c['sends'] += 1
                alt = bool(int(r['alternate_mask']))
                c['changed'] += old != alt
                c['old_only'] += old and not alt
                c['new_only'] += alt and not old
                c['unknown_dispatch'] += not r['packed']
                c['config_mode1'] += r['mode']=='1'
                pairs = list(mode1(json.loads(r['gains']), bool(int(r['inverted']))))
                active = sum(a != 0 or b != 0 for a,b in pairs)
                c['lanes'] += len(pairs)
                c['passing_lanes'] += active
                c['passing_sends'] += active > 0
                c['multi'] += active > 1
                if r['bus'].startswith(('RadioDjSc_', 'Speech', 'SpchDsp_')):
                    d = direct[r['kind']]
                    d['sends'] += 1
                    d['alternate_candidate'] += alt
                    d['passing_sends'] += active > 0
                    d['passing_lanes'] += active
                    d['multi'] += active > 1
                    d['off_with_history_signal'] += not active and float(r['rms'] or -1) > 0
        pending.clear()

    for _, k, i, _, v in cap.events():
        if k == 'input' and v:
            pending.add(i)
        elif k == 'clock':
            flush()
    flush()
    if cap.warnings or by_input:
        raise ValueError((cap.warnings, len(by_input)))
    print(cap.blocks, 'blocks')
    for k, stats in sorted(groups.items()):
        print(k, dict(stats))
        print('  direct', dict(direct[k]))


if __name__ == '__main__':
    audit(*sys.argv[1:])
