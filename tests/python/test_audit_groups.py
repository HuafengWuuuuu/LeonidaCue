import unittest
from audit_groups import audit, NA


def row(event, token=0, kind=1, ms=0, value=0, station='aa', handle=0):
    return dict(event=event, token=token,kind=kind,ms=ms,value=str(value),station=station,handle=handle)


class AuditGroupsTest(unittest.TestCase):
    def test_personal_distance_is_not_a_group(self):
        report=audit([row('ped_position_init'),row('candidate',1),row('solo_unknown',1),
                      row('solo_member',1),row('solo_emitter',1),row('solo_unknown',2),
                      row('party_switch',1)])
        positions=report['pedestrian']
        self.assertEqual(positions['observer'],0)
        self.assertEqual(positions['located'],1)
        self.assertEqual(positions['unlocated'],1)
        self.assertEqual(positions['decisions']['party_switch'],1)
        self.assertEqual(report['npc_candidates']['unsampled'],1)

    def test_limit_is_not_a_group_sample(self):
        records=[row('candidate',1),row('npc_unique',1,ms=1),row('npc_unique',1,ms=145),row('npc_limit',1,ms=146)]
        self.assertEqual(audit(records)['npc_candidates']['stable_all_samples'],1)

    def test_coverage(self):
        key=(123<<50)|(1<<49)|(5<<32)|900
        data=[row('candidate',i) for i in range(1,6)]
        data += [row('npc_unique',1,value=key),row('npc_unique',1,ms=140,value=key+20),
                 row('visible',1),row('visible',1),row('npc_partial',2),
                 row('npc_unique',3,value=key),row('npc_unique',3,ms=140,value=key+(1<<32)),
                 row('npc_unique',4,value=key),row('npc_conflict',4),row('native_priority',4),
                 row('npc_scan',kind=0,handle=4<<8,value=(1<<32))]
        report=audit(data)
        self.assertEqual(report['npc_candidates'],dict(tokens=5,unique=1,repeated=1,stable_all_samples=1,
                         conflict=2,unsampled=1,no_verified_link=1,unique_pct=20.0))
        self.assertEqual(report['npc_visible']['unique_pct'],100)
        self.assertEqual(report['npc_native_blocked']['unique_pct'],0)
        self.assertEqual(report['scans']['gap_component'],1)

    def test_priority_is_per_category_and_per_ticket(self):
        data=[row('not_loudest',token,2) for token in (1,2,2)]
        data.extend([row('not_nearest',3,3),row('distance_pick',3,3,handle=40,value=41)])
        result=audit(data)
        self.assertEqual(result['radio']['not_loudest_events'],3)
        self.assertEqual(result['radio']['not_loudest_tickets'],2)
        self.assertEqual(result['music']['not_nearest_tickets'],1)
        self.assertEqual(result['music']['overrode_loudness'],1)
        self.assertNotIn('not_loudest_events',result['music'])

    def test_receiver_evidence(self):
        self.assertIsNone(audit([])['position_init'])
        report=audit([row('position_init'),row('range_reason',3,2,value=1),
                      row('range_reason',4,2,value=8),row('range_reason',0,3,value=3)])
        self.assertEqual(report['position_init'],0)
        self.assertEqual(report['radio']['contest_position_samples'],{'native':1,'pending':1})
        self.assertEqual(report['music']['contest_position_samples'],{'constant_zero':1})

    def test_same_kind_same_tick(self):
        result=audit([row('range_lead',1,2,value=1000),row('range_other',2,2,value=800,station='bb'),
                      row('range_lead',3,3,value=200),row('range_other',0,3,value=100,station='bb'),
                      row('range_lead',4,2,500,1000),row('range_other',5,2,500,NA,'bb'),
                      row('range_lead',6,2,1000,1000),row('range_other',7,2,1000,1000,'bb')])
        self.assertEqual(result['radio']['different_station'],1)
        self.assertEqual(result['radio']['incomplete'],1)
        self.assertEqual(result['radio']['tie_or_no_leader'],1)
        self.assertNotIn('comparable',result['music'])
        self.assertIsNone(result['npc_visible']['unique_pct'])
