"""0.7.3. Exact ADAT identity and time-local player radio evidence. No audio capture."""
from collections import defaultdict
import json

NA = 0xffffffff


class StemIndex:
    def __init__(self):
        self.keys = defaultdict(set)
        self.streams = defaultdict(set)
        self.category = {}
        self.special = set()

    def add(self, key, ref, category, special=False):
        self.keys[key].add(ref)
        self.streams[key[0]].add(ref)
        self.category[ref] = category
        if special:
            self.special.add(ref)

    def load(self, db):
        from survey import ROOT, ro, stem
        tracked = {a for a, in db.execute('select id from radio_track')}
        for kind in ('radio', 'music'):
            conn = ro(ROOT / kind / 'tracks.sqlite')
            try:
                for asset, raw in conn.execute('select id,info from tracks'):
                    data = json.loads(raw)
                    if kind == 'radio':
                        if data.get('source_category') == 'video' or data['layout'] == 'speech':
                            continue
                        category = data['refs'][0]['category']
                        banks = [(data.get('bank') or data['bank_offset'],
                                  data.get('stem_id') or data['stream_id'])]
                    else:
                        category = kind
                        banks = [(x['bank'], x['stream']) for x in data['game_recording']['audio']]
                    for bank, stream in banks:
                        # The directory payload size and source +0xe0 have different semantics.
                        h, n, rate, channels, _, _ = stem(int(bank, 16))
                        if h != int(stream, 16) or not n:
                            raise ValueError(f'archive/metadata mismatch for {asset}')
                        self.add((h, n, rate, channels), (kind, asset), category,
                                 kind == 'radio' and asset not in tracked)
            finally:
                conn.close()

    def resolve(self, entry, source):
        key = (entry[4], source[6], source[5], source[4])
        choices = self.keys.get(key, set())
        if entry[3] != 0x25 or entry[1] != 1 or entry[6] != 2:
            reason = 'layout_unverified'
        elif entry[:2] != source[1:3] or len(entry) < 9 or entry[8] != source[0]:
            reason = 'stale_reference'
        elif len(source) < 27 or source[23:27] != (11, key[3], key[2], key[1]):
            reason = 'format_mismatch'
        elif key[0] not in self.streams:
            reason = 'stream_absent'
        elif not choices:
            reason = 'attributes_mismatch'
        elif len(choices) > 1:
            reason = 'ambiguous'
        else:
            reason = 'exact'
        return key, reason, sorted(choices) if reason == 'exact' else []


def recent(state, name, obj, t, age):
    at, row = state[name].get((obj, 0), (-1, ()))
    return row if 0 <= t-at <= age else ()


def radio_frame(state, t):
    # Examine the completed tick, including zero-delta refreshes. Do not join across a switch.
    g = recent(state, 'game', 0, t, 0)
    if not g or len(g) < 13:
        return ('missing_game', 0, 0, 0, NA, NA, NA, NA, NA, NA, NA, NA)
    car, station, track = g[4], g[7], g[8]
    v = recent(state, 'vehicle', car, t, 0)
    r = recent(state, 'radio', 0, t, 350)
    current = [st for at, st in state['station'].values()
               if r and r[1] and 0 <= t-at <= 350 and st[0] == r[1]]
    st = current[0] if len(current) == 1 else ()
    ctrl = st[2] if st else NA
    flags = (g[12], v[3] if v else NA, r[4] if r else NA)
    if g[1] != 0 or car == NA:
        status = 'loading_or_invalid'
    elif not car:
        status = 'no_player_car'
    elif not v or not r or g[12] == NA:
        status = 'missing_state'
    elif flags == (0, 0, 0):
        status = 'radio_off'
    elif flags != (1, 1, 1):
        status = 'switch_or_conflict'
    elif station in (0, NA) or not st or station != st[1] or station != v[4]:
        status = 'station_conflict'
    elif v[5] not in (0, station) or ctrl > 204:
        status = 'tuning_or_invalid_control'
    else:
        status = 'player_on'
    return (status, car, station, track, ctrl, *flags, v[4] if v else NA,
            v[5] if v else NA, g[9], g[10])


class FrameLog:
    def __init__(self):
        self.frames = []
        self.samples = []

    def record(self, c, t):
        self.frames.append((t, *radio_frame(c.state, t)))
        controls = defaultdict(set)
        cars = defaultdict(set)
        tuned = defaultdict(set)
        for at, st in c.state['station'].values():
            if 0 <= t-at <= 350 and st[2] <= 204 and st[1] not in (0, NA):
                controls[st[2]].add(st[1])
        for (car, _), (at, v) in c.state['emitter'].items():
            if 0 <= t-at <= 500:
                cars[v[4]].add(car)
                tuned[v[5]].add(car)
        for (node, sub), (at, e) in c.state['entry'].items():
            if sub or at != t or e[3] not in (2, 37):
                continue
            src = recent(c.state, 'source', node, t, 0)
            if not src or e[:2] != src[1:3] or len(e) < 9 or src[0] != e[8]:
                continue
            key = node, src[0]
            owners = controls.get(src[15], ())
            station = next(iter(owners)) if len(owners)==1 else NA
            current_cars = len(cars.get(station, ())) if station!=NA else NA
            tuned_cars = len(tuned.get(station, ())) if station!=NA else NA
            self.samples.append((t, *key, src[15], src[8], src[17], e[4], src[6],
                                 src[5], src[4], *src[23:27], station,
                                 current_cars, tuned_cars))

    def write(self, table):
        table('radio_frames', 'ms state car station track control started car_on manager_on current tuned position_bits duration_bits', self.frames)
        table('radio_samples', 'ms node generation control sample paused stream samples rate channels fmt_codec fmt_channels fmt_rate fmt_samples owner_station cars_current cars_tuned', self.samples)
