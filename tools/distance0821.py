"""Compare distance penalties for previously visible cues in local aligned.tsv.
Only tests whether any sampled level clears a threshold. Not a UI replay.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import csv


def rows(path):
    with path.open(encoding="utf-8-sig", newline="") as f:
        yield from csv.DictReader(f, delimiter="\t")


def distance(event):
    key = event["event"]
    value = int(event["value"])
    if key in ("gate_range", "gate_range_mdb"):
        return int(event["handle"])
    if key in ("range_lead", "range_other"):
        if ((value >> 32) & 65535) != 1:  # historical single complete receiver only
            return None
    elif key not in ("npc_unique", "npc_provisional", "solo_member", "solo_emitter"):
        return None
    return value & 0xffffffff


def smooth(cm, start=12, end=20):
    width = (end-start)*100
    x = min(width, max(0, cm-start*100))
    return (24*x*x*(3*width-2*x) + width**3//2) // width**3


CURVES = ((8,20), (10,20), (10,22), (12,20), (12,22), (12,24), (14,22))


def gradual(cm):
    m = cm / 100
    if m > 20:
        return 22 + 2*(m-20)/(8+(m-20))
    t = max(0, (m-12)/8)
    return .25*m + 17*t*t*(3-2*t)


def accelerating(cm):
    m = cm / 100
    return .25*m + (m/10)**4


def steeper(cm):
    return 1.35 * accelerating(cm)


def compare(folder, curves=False):
    samples = defaultdict(list)
    for event in rows(folder/"aligned.tsv"):
        if event["wav_ms"] and event["token"] != "0":
            samples[event["token"]].append(event)
    counts = defaultdict(int)
    slopes = (4,) if curves else (2,4,6)
    ramps = CURVES if curves else ()
    bands = defaultdict(lambda: [0]*(1+len(slopes)+len(ramps)+3*int(curves)))
    for cue in rows(folder/"cues.tsv"):
        kind = cue["kind"]
        if not cue["visible"] or kind == "police":
            continue
        counts[kind] += 1
        events = samples[cue["token"]]
        exact = any(e["event"] in ("gate_range", "gate_range_mdb") for e in events)
        points = [(float(e["wav_ms"]), distance(e)) for e in events
                  if (not exact or e["event"] in ("gate_range", "gate_range_mdb")) and distance(e) is not None]
        pairs = []
        for e in events:
            if not points or e["event"] not in ("gate_pass", "gate_wait") or not e["dbfs"]:
                continue
            ms = float(e["wav_ms"])
            gap, cm = min((abs(ms-t),d) for t,d in points)
            if gap <= (5 if exact else 250) and cm != 0xffffffff:
                pairs.append((float(e["dbfs"]), cm))
        if not pairs:
            continue
        # Classify by the distance at peak input. Check passes at each pair's own distance.
        cm = max(pairs, key=lambda v: v[0])[1]
        band = next(bound for bound in (10,15,20,30,99999999) if cm < 100*bound)
        result = bands[kind,band]
        result[0] += 1
        for i,slope in enumerate(slopes,1):
            result[i] += any(db >= -40 + min(24, (slope*max(0,d-500)+250)//500)
                             for db,d in pairs)
        for i,(start,end) in enumerate(ramps,1+len(slopes)):
            result[i] += any(db >= -40 + smooth(d,start,end) for db,d in pairs)
        if curves:
            for idx, curve in enumerate((gradual, accelerating, steeper), -3):
                result[idx] += any(db >= min(0, -40 + curve(d)) for db,d in pairs)
    return dict(counts), dict(bands)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--curves", action="store_true", help="Compare linear, S and accelerating distance curves")
    args = parser.parse_args()
    totals, report = compare(args.folder, args.curves)
    print("Visible", totals)
    if args.curves:
        print("kind upper_m matched linear", *(f"S{a}-{b}" for a,b in CURVES), "0.8.23", "0.8.24", "0.8.25")
    else:
        print("kind upper_m matched pass_2 pass_4 pass_6")
    for (kind, boundary), row in sorted(report.items()):
        print(kind, boundary if boundary < 99999999 else "inf", *row)
