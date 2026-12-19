from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
import wave

from calibrate import Clock, align, rows


class CalibrationTests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name)
        with wave.open(str(self.path/"game.wav"), "wb") as f:
            f.setparams((2, 2, 48000, 0, "NONE", "test"))
            f.writeframes(bytes(4*1920))
        (self.path/"packets.tsv").write_text(
            "frame\tcount\tqpc100ns\tdevice\tflags\n"
            "0\t480\t1000000\t0\t0\n"
            "480\t480\t1100000\t480\t2\n"
            "960\t480\t1400000\t1920\t1\n"
            "1440\t480\t1500000\t2400\t4\n")
        (self.path/"events.tsv").write_text(
            "qpc100ns\tevent\ttoken\tkind\tasset\tcue\tpos\tstart\tend\tstation\ttrack\thandle\tvalue\tsample100ns\ttext\n"
            "1000100\tcandidate\t3\t2\ta\t5\t10\t0\t50\t1\t2\t0\t0\t0\t电台\n"
            "1060000\tgate_pass\t3\t2\ta\t5\t16\t0\t50\t1\t2\t40\t1008981770\t1040000\t\n"
            "1110000\tsubmitted\t3\t2\ta\t5\t21\t0\t50\t1\t2\t22\t29\t0\t\n"
            "1250000\tvisible\t3\t2\ta\t5\t25\t0\t50\t1\t2\t22\t0\t0\t\n"
            "1400000\tscreen\t3\t2\ta\t5\t50\t0\t50\t1\t2\t22\t0\t0\t\n"
            "1420000\tsubmitted\t4\t1\tb\t6\t10\t0\t50\t1\t2\t23\t40\t0\t路人\n",
            encoding="utf-8")

    def test_align(self):
        summary = align(self.path)
        self.assertEqual((summary["confirmed"], summary["cues"], summary["unaligned"]), (1, 2, 1))
        self.assertTrue(summary["incomplete"])
        a = list(rows(self.path/"aligned.tsv"))
        self.assertEqual((a[1]["wav_ms"], a[1]["meter_ms"], a[1]["dbfs"]), ("6.0", "4.0", "-20.0"))
        c = list(rows(self.path/"cues.tsv"))
        self.assertEqual((c[0]["submitted"], c[0]["visible"], c[1]["visible"]), ("11.0", "20.0", ""))

    def test_accelerating_distance(self):
        from distance0821 import accelerating
        self.assertEqual([accelerating(x) for x in (0,500,1000,2000)], [0,1.3125,3.5,21])
        self.assertAlmostEqual(accelerating(1231), 3.0775 + 1.231**4)
        slopes = [accelerating(cm+1)-accelerating(cm) for cm in range(2400)]
        self.assertTrue(all(a < b for a,b in zip(slopes,slopes[1:])))

    def test_steeper(self):
        from distance0821 import accelerating, steeper
        self.assertAlmostEqual(steeper(1000), 4.725)
        self.assertAlmostEqual(steeper(2000), 28.35)
        for cm in range(2216):
            self.assertAlmostEqual(steeper(cm+1)-steeper(cm),
                                   1.35*(accelerating(cm+1)-accelerating(cm)))

    def test_distance_precision(self):
        from distance0821 import gradual
        self.assertEqual([gradual(x) for x in (0,400,1200,1600,2000,2800)],
                         [0,1,3,12.5,22,23])
        p = self.path/"events.tsv"
        lines = p.read_text(encoding="utf-8").splitlines()
        event = lines[2].split("\t")
        event[1], event[11], event[12] = "gate_range_mdb", "1600", "27500"
        lines[2:3] = ["\t".join(event), lines[2], lines[2]]
        p.write_text("\n".join(lines)+"\n",encoding="utf-8")
        align(self.path)
        a = list(rows(self.path/"aligned.tsv"))
        self.assertEqual((a[2]["limit_dbfs"],a[3]["limit_dbfs"]),("-27.5","-40"))

    def test_missing_and_recovery(self):
        p = self.path/"game.wav"
        data = bytearray(p.read_bytes())
        data[40:44] = bytes(4)
        p.write_bytes(data)
        clock = Clock(self.path)
        self.assertTrue(clock.recovered)
        self.assertEqual((clock.ms(1350000), clock.ms(1560000)), ("", ""))
        with self.assertRaises(ValueError):
            clock.clip(self.path/"gap.wav", 10, 25)
        clip = self.path/"ok.wav"
        clock.clip(clip, 0, 10)
        with wave.open(str(clip)) as f:
            self.assertEqual(f.getnframes(), 480)
