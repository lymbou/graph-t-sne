import csv
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import predict_copapers as p


def samples(value):
    return {(b,mode,workers,phase):dict(backend=b,mode=mode,threads=workers,phase=phase,
            samples=5,min_seconds=value*.9,median_seconds=value,max_seconds=value*1.1)
            for b in p.BACKENDS for mode,counts in (("serial",(1,)),("parallel",(1,2,4,8)))
            for workers in counts for phase in (*p.KERNEL_PHASES,"total_phases","solve_wall")}


class PredictionTests(unittest.TestCase):
    def test_scaling_and_probability_scenario(self):
        nratio=540486/334863
        eratio=30491458/1851744
        self.assertAlmostEqual(p.cost("gradient","copapers")/p.cost("gradient","amazon"),nratio)
        self.assertAlmostEqual(p.cost("attraction","copapers")/p.cost("attraction","amazon"),eratio)
        self.assertGreater(p.cost("probabilities","copapers")/p.cost("probabilities","amazon"),eratio)
        self.assertGreater(p.cost("barnes_hut_walk","copapers")/p.cost("barnes_hut_walk","amazon"),nratio)

    def test_complete_forecast_totals_and_anchors(self):
        rows,diagnostics=p.forecast(samples(100),samples(1))
        self.assertEqual(len(rows),120)
        self.assertEqual(len(diagnostics),90)
        for b in p.BACKENDS:
            config=[r for r in rows if r["backend"]==b and r["mode"]=="parallel" and r["threads"]==4]
            total=next(r for r in config if r["phase"]=="total_phases")
            self.assertAlmostEqual(total["predicted_seconds"],sum(r["predicted_seconds"] for r in config if r["phase"]!="total_phases"))
            probability=next(r for r in config if r["phase"]=="probabilities")
            self.assertAlmostEqual(probability["alternative_seconds"],30491458/1851744)
            for r in config:
                self.assertLessEqual(r["sensitivity_low_seconds"],r["predicted_seconds"])
                self.assertGreaterEqual(r["sensitivity_high_seconds"],r["predicted_seconds"])

    def test_invalid_calibration_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/"summary.csv"
            rows=list(samples(1).values())
            def write(records):
                with path.open("w",newline="") as f:
                    w=csv.DictWriter(f,fieldnames=list(rows[0]));w.writeheader();w.writerows(records)
            write(rows)
            self.assertEqual(len(p.read_summary(path)),135)
            for bad in (rows[:-1],rows+[rows[0]],[dict(rows[0],median_seconds=float("nan"))]+rows[1:],
                        [dict(rows[0],samples=1)]+rows[1:]):
                write(bad)
                with self.assertRaises(ValueError):p.read_summary(path)


if __name__=="__main__":unittest.main()
