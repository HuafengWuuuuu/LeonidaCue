"""Replay independent first admissions with the C++ policy on an aligned 0.8.25 session.
No continuity, ranking or simulated native UI. A separate spatial scenario assumes
each paired polling peak is the only spatial return, with no FE or local branch.
"""
import lc_paths as lc
from collections import defaultdict
from pathlib import Path
import argparse
import csv
import json
import subprocess


def rows(path):
    with path.open(encoding="utf-8-sig", newline="") as f:
        yield from csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE if path.name == "events.tsv" else csv.QUOTE_MINIMAL)


def analyze(root):
    meta = json.loads((root / "alignment.json").read_text(encoding="utf8"))
    if meta["mod"] != "0.8.25":
        raise ValueError("This comparison expects the 0.8.25 distance curve.")
    seen = {int(c["token"]): c for c in rows(root / "cues.tsv") if c["visible"]}
    samples = defaultdict(list)
    tail = defaultdict(dict)
    for x in rows(root / "aligned.tsv"):
        t = int(x["token"])
        if t not in seen or not x["wav_ms"]:
            continue
        ms = round(float(x["wav_ms"]))
        if x["event"] == "pos_mix":
            tail[t][ms] = int(x["value"])
        if x["event"] in ("gate_wait", "gate_pass") and x["dbfs"]:
            samples[t].append((ms, int(x["value"]), float(x["limit_dbfs"])))
    settings = [(x["kind"], x["handle"], x["value"]) for x in rows(root / "events.tsv")
                if x["event"] == "level_setting"]
    if sorted(settings) != [(str(i), "1", "40") for i in range(4)]:
        raise ValueError("Expected four unchanged -40 dBFS base thresholds.")
    data = []
    matched = {}
    for t, values in samples.items():
        for ms, power, limit in values:
            data.append(f"{t} {ms} {power} {limit + 40:.3f}")
        if seen[t]["kind"] in ("radio", "music"):
            for index, other in enumerate((-24, -18, -14), 2):
                scenario = t + (index << 32)
                for ms, power, limit in values:
                    correction = max(limit + 40, other - 6 + 35)
                    data.append(f"{scenario} {ms} {power} {correction:.3f}")
        if tail[t]:
            paired = []
            for ms, power, limit in values:
                # Each tap call gets its own timestamp. Never use another poll.
                near = [v for k, v in tail[t].items() if abs(k - ms) <= 2]
                if len(near) == 1:
                    paired.append((ms, min(power, near[0])))
            if len(paired) == len(values) == len(tail[t]):
                matched[t] = len(paired)
                data.extend(f"{t + 2**32} {ms} {p} 0" for ms, p in paired)
    exe = lc.BUILD / 'test_level.exe'
    result = subprocess.run([str(exe), "onsets"], input="\n".join(data)+"\n",
                            check=True, text=True, capture_output=True)
    passed = {}
    for row in result.stdout.splitlines():
        t, ms = map(int, row.split())
        passed.setdefault(t, ms)
    for kind in ("npc", "radio", "music", "police"):
        ids = [t for t, c in seen.items() if c["kind"] == kind]
        print(kind, "visible", len(ids), "independent admissions", sum(t in passed for t in ids),
              "no valid reading", sum(not samples[t] for t in ids))
    for t, n in matched.items():
        print("spatial scenario", t, n, "paired polls, passed:", t + 2**32 in passed)
    with (root/"onsets-0826.csv").open("w", newline="", encoding="utf-8-sig") as f:
        out = csv.writer(f)
        out.writerow(["token", "kind", "visible_0825_ms", "independent_0826_ms",
                      "spatial_scenario_only_ms", "other_minus24_ms", "other_minus18_ms", "other_minus14_ms", "text"])
        for t, c in seen.items():
            out.writerow([t, c["kind"], c["visible"], passed.get(t, "blocked"),
                          passed.get(t + 2**32, "blocked") if t in matched else "",
                          *[passed.get(t + (j << 32), "blocked") if c["kind"] in ("radio", "music") else ""
                            for j in (2, 3, 4)],
                          c["text"]])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("session", type=Path)
    analyze(parser.parse_args().session)
