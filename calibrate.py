"""Align Leonida 0.8.16 game-only loopback to observed subtitle frames. Local files only."""
import argparse
import bisect
import csv
import json
import math
from pathlib import Path
import struct
import wave

RATE = 48000
TICKS = 10_000_000
KINDS = ["police", "npc", "radio", "music"]


def rows(file):
    with file.open(encoding="utf-8", errors="replace", newline="") as f:
        yield from csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE)


class Clock:
    def __init__(self, root):
        self.times, self.frames, self.counts = [], [], []
        self.gaps = []
        self.end = 0
        # Use physical size as a recovery bound if the game exited before checkpoint.
        self.wav = root / "game.wav"
        with self.wav.open("rb") as f:
            h = f.read(44)
        if (h[:4] != b"RIFF" or h[8:16] != b"WAVEfmt " or h[36:40] != b"data"
                or struct.unpack_from("<HHIIHH", h, 20) != (1, 2, RATE, RATE*4, 4, 16)):
            raise ValueError("Not a Leonida calibration WAV")
        size = (self.wav.stat().st_size - 44)//4
        self.recovered = struct.unpack_from("<I", h, 40)[0] != size*4
        previous = None
        for p in rows(root / "packets.tsv"):
            if not p.get("flags"):
                self.gaps.append((self.end, "partial_packet"))
                break
            first, n, tick, flags = [int(p[k]) for k in ("frame", "count", "qpc100ns", "flags")]
            if n <= 0 or first != self.end or first+n > size:
                self.gaps.append((self.end, "truncated_or_missing_frames"))
                break
            self.end = first+n
            if flags & 4 or not tick or (self.times and tick <= self.times[-1]):
                self.gaps.append((first, "invalid_timestamp"))
                previous = None
                continue
            if flags & 1 or previous is not None and abs(tick-previous) > 10_000:
                self.gaps.append((first, "discontinuity"))
            previous = tick+round(n*TICKS/RATE)
            self.times.append(tick)
            self.frames.append(first)
            self.counts.append(n)
        if self.end != size:
            self.gaps.append((self.end, "unindexed_tail"))
        if not self.times:
            raise ValueError("No timestamped packets")

    def ms(self, qpc):
        i = bisect.bisect_right(self.times, qpc)-1
        if i < 0:
            return ""
        delta = (qpc-self.times[i])*RATE/TICKS
        if delta >= self.counts[i]:
            return ""
        return round((self.frames[i]+delta)*1000/RATE, 3)

    def clip(self, path, start, end):
        first, last = max(0, round(start*RATE/1000)), min(self.end, round(end*RATE/1000))
        if last <= first:
            raise ValueError("Empty WAV interval")
        if any(first < frame < last for frame, _ in self.gaps):
            raise ValueError("Interval spans missing or uncertain audio")
        with self.wav.open("rb") as src, wave.open(str(path), "wb") as out:
            out.setparams((2, 2, RATE, 0, "NONE", "not compressed"))
            src.seek(44+first*4)
            out.writeframes(src.read((last-first)*4))


def db(raw):
    power = struct.unpack("<f", struct.pack("<I", int(raw)))[0]
    if not math.isfinite(power) or power < 0:
        return ""
    return round(10*math.log10(max(1e-12, power)), 2)


def align(root):
    clock = Clock(root)
    meta = root / "session.json"
    summary = json.loads(meta.read_text()) if meta.exists() else {"incomplete": True}
    summary.update(duration_ms=round(clock.end*1000/RATE), gaps=len(clock.gaps),
                   recovered_header=clock.recovered, unaligned=0, samples=0)
    precise = None
    cues = {}
    enabled = {}
    with (root/"aligned.tsv").open("w", encoding="utf-8", newline="") as f:
        output = csv.writer(f, delimiter="\t")
        output.writerow("wav_ms meter_ms event token kind dbfs limit_dbfs enabled position_ms handle value".split())
        for r in rows(root/"events.tsv"):
            if r.get("text") is None:
                summary["incomplete"] = True
                break
            at = clock.ms(int(r["qpc100ns"]))
            sample = clock.ms(int(r["sample100ns"]))
            event, token, kind = r["event"], int(r["token"]), int(r["kind"])
            if event == "level_setting":
                enabled[kind] = int(r["handle"])
            gate = event in ("gate_wait", "gate_pass")
            level = db(r["value"]) if gate or event in ("police_mix", "pos_mix", "pos_lane", "room_lane", "room_send", "fe_lane", "fe_bed", "pos_raw", "pos_sum", "shared_raw", "shared_low", "fallback_raw", "fallback_low", "mix_other") else ""
            limit = -int(r["handle"]) if gate else ""
            # 0.8.23 emits a paired millidecibel value immediately before
            # the gate. Never reuse it for another token or sample.
            key = token, kind, r["sample100ns"]
            if gate and precise and precise[0] == key:
                limit = precise[1]
            precise = None
            if event == "gate_range_mdb":
                limit = -int(r["value"])/1000
                precise = (key, limit)
            output.writerow([at, sample, event, token, kind, level, limit, enabled.get(kind, ""),
                             r["pos"], r["handle"], r["value"]])
            if not token or kind not in range(4):
                continue
            c = cues.setdefault(token, dict(token=token, kind=KINDS[kind], asset=r["asset"],
                station=r["station"], track=r["track"], cue=r["cue"], start=r["start"], end=r["end"],
                text="", candidate="", first_pass="", submitted="", visible="", last_screen="",
                peak_dbfs="", below=0, above=0, missing=0, reason=""))
            if r["text"]:
                c["text"] = r["text"]
            if at == "":
                summary["unaligned"] += 1
                continue
            if event in ("candidate", "visible", "submitted") and c[event] == "":
                c[event] = at
            if event == "screen":
                if c["visible"] == "":
                    c["visible"] = at
                c["last_screen"] = at
            if event in ("not_nearest", "not_loudest", "native_priority", "native_same_text",
                         "npc_limit", "text_limit", "too_late", "not_confirmed", "station_pending",
                         "party_wait", "end_native", "end_timer", "end_selection"):
                c["reason"] = event
            if gate:
                if event == "gate_pass" and c["first_pass"] == "":
                    c["first_pass"] = at
                if level == "" or sample == "":
                    c["missing"] += 1
                    continue
                summary["samples"] += 1
                if c["peak_dbfs"] == "" or level > c["peak_dbfs"]:
                    c["peak_dbfs"] = level
                c["above" if level >= limit else "below"] += 1
    with (root/"cues.tsv").open("w", encoding="utf-8-sig", newline="") as f:
        if cues:
            out = csv.DictWriter(f, fieldnames=list(next(iter(cues.values()))), delimiter="\t")
            out.writeheader()
            out.writerows(cues.values())
    with (root/"gaps.tsv").open("w", encoding="utf-8", newline="") as f:
        csv.writer(f, delimiter="\t").writerows(clock.gaps)
    summary["cues"] = len(cues)
    summary["confirmed"] = sum(c["visible"] != "" for c in cues.values())
    (root/"alignment.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    return summary


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("session", type=Path)
    p.add_argument("--clip", type=int, nargs=2, metavar=("START_MS", "END_MS"))
    a = p.parse_args()
    if a.clip:
        Clock(a.session).clip(a.session/f"clip-{a.clip[0]}-{a.clip[1]}.wav", *a.clip)
    else:
        print(json.dumps(align(a.session), indent=2))
