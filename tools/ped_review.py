"""Describe overlap opportunities in the actual visible NPC sample.
No inference of audibility, undetected lines or frame-perfect game output.
"""
from collections import Counter, defaultdict
from pathlib import Path
import sys
from calibrate import rows


def review(path):
    origin = int(next(rows(path/"packets.tsv"))["qpc100ns"])
    recent = {}
    handles = defaultdict(list)
    lines = {}
    seen = {}
    end = 0
    ever = set()
    groups = {}
    for r in rows(path/"events.tsv"):
        when = int(r["qpc100ns"]) - origin
        end = max(end, when)
        if r["kind"] != "1" or when < 0:
            continue
        key, event = int(r["token"]), r["event"]
        if event.startswith("npc_"):
            if event == "npc_unique":
                ever.add(key)
                recent[key] = (when, int(r["value"]) >> 50)
            elif event != "npc_provisional":
                recent.pop(key, None)
        if event == "submitted":
            deadline = when + int(r["value"])*10000
            lines[key] = min(deadline, lines.get(key, deadline))
            t, group = recent.get(key, (0, 0))
            groups[key] = group if when-t <= 3500000 else 0
        if event == "visible":
            handles[int(r["handle"])].append(key)
            if key not in seen and key in lines and when < lines[key]:
                seen[key] = (when, lines[key], groups[key])
    print("native handles by NPC count", Counter(map(len, handles.values())))
    print("visible tokens", len(seen), "ever uniquely grouped", len(ever & seen.keys()))
    print("multiple NPCs", [(h, a) for h, a in handles.items() if len(a)>1])
    # Freeze first confirmed starts. An excluded line cannot come back later
    # in this comparison. Live playback may have later admissions or resets.
    for policy in ("exclusive", "fill", "two_groups", "any"):
        active = {}
        span = Counter()
        count = 0
        last = 0
        for when, event, key in sorted((t, k, key) for key, (a,b,g) in seen.items()
                                       for t,k in [(a,1),(min(b,end),0)]):
            span[len(active)] += when-last
            last = when
            if event == 0:
                active.pop(key, None)
                continue
            group = seen[key][2]
            if len(active) >= 3:
                continue
            if policy == "exclusive" and active and group not in active.values():
                continue
            if policy == "fill" and group and any(v and v != group for v in active.values()):
                continue
            if policy == "two_groups" and len({v for v in [*active.values(), group] if v}) > 2:
                continue
            active[key] = group
            count += 1
        print(policy, "starts", count, "2+ seconds", round((span[2]+span[3])/1e7, 2),
              "3 seconds", round(span[3]/1e7, 2))


if __name__ == "__main__":
    review(Path(sys.argv[1]))
