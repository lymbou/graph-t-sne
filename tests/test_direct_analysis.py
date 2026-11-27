import copy
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import direct_analysis as analysis
from direct_benchmark import check_backends


def samples():
    rows = []
    for run, (direct, bh) in enumerate(((1, 3), (4, 2), (5, 1)), 1):
        for method, seconds in (("direct", direct), ("barnes_hut", bh)):
            tree = method == "barnes_hut"
            rows.append(dict(run=run, backend="pthreads", n=32, threads=4, leaf_capacity=4,
                theta=.5, method=method, position=1 if int(tree)==(run-1)%2 else 2,
                batch_iterations=10, batch_seconds=seconds*10, seconds=seconds, Z=100,
                serial_Frep_error=1e-15, serial_Z_error=1e-15,
                Frep_error_vs_direct=.005 if tree else 0, Z_error_vs_direct=.004 if tree else 0,
                Frep_error_vs_supplied="", Z_error_vs_supplied="", quality="PASS",
                cells=17 if tree else 0, leaves=12 if tree else 0, max_depth=3 if tree else 0,
                visited_cells=400 if tree else 0, accepted_groups=80 if tree else 0,
                direct_pairs=500 if tree else 32*31))
    return rows


class DirectTests(unittest.TestCase):
    def test_batch_normalization_and_ratio_of_medians(self):
        rows = samples()
        analysis.validate_rows(rows, "pthreads", 32, 4, 3, 4)
        result = analysis.summarize(rows)[0]
        self.assertEqual(result["direct_over_bh"], 2)
        self.assertEqual(result["direct_median_seconds"], 4)
        self.assertEqual(result["samples_per_method"], 3)
        self.assertTrue(result["timing_ranges_overlap"])

    def test_incomplete_invalid_and_nonfinite_samples(self):
        mutations = [lambda r: r.pop(), lambda r: r[0].update(run=2),
            lambda r: r[0].update(seconds=float("nan")),
            lambda r: r[0].update(batch_seconds=999),
            lambda r: r[0].update(batch_iterations=0),
            lambda r: r[0].update(Z=0),
            lambda r: r[0].update(serial_Frep_error=.1),
            lambda r: r[0].update(Frep_error_vs_supplied=.001),
            lambda r: r[1].update(quality="OUT_OF_TOLERANCE"),
            lambda r: r[0].update(position=2),
            lambda r: r[0].update(direct_pairs=500),
            lambda r: r[-1].update(cells=18)]
        for mutate in mutations:
            with self.subTest(mutation=mutate):
                rows = samples()
                mutate(rows)
                with self.assertRaises(ValueError):
                    analysis.validate_rows(rows, "pthreads", 32, 4, 3, 4)

    def test_inaccurate_candidate_retained_but_excluded(self):
        rows = samples()
        for r in rows:
            if r["method"] == "barnes_hut":
                r.update(Frep_error_vs_direct=.02, quality="OUT_OF_TOLERANCE")
        analysis.validate_rows(rows, "pthreads", 32, 4, 3, 4)
        self.assertIn("No sustained", analysis.crossover(analysis.summarize(rows)))

    def test_crossover_bracket_and_nonmonotonic_noise(self):
        rows = [dict(n=n, direct_over_bh=speed, quality="PASS", timing_ranges_overlap=False)
                for n, speed in ((32, .5), (64, 1.1), (128, .9), (256, 2), (512, 3))]
        self.assertIn("N=128 to 256", analysis.crossover(rows))
        rows[2]["timing_ranges_overlap"] = True
        self.assertIn("overlap", analysis.crossover(rows))
        rows[2]["quality"] = "OUT_OF_TOLERANCE"
        self.assertIn("previous case fails accuracy", analysis.crossover(rows))
        self.assertIn("not bracketed", analysis.crossover(rows[-2:]))

    def test_cross_backend_work_and_Z(self):
        rows = []
        for backend in ("pthreads", "openmp", "opencilk"):
            batch = copy.deepcopy(samples())
            for r in batch:
                r["backend"] = backend
            rows.extend(batch)
        check_backends(rows, [32])
        rows[-1]["Z"] = 200
        with self.assertRaises(ValueError):
            check_backends(rows, [32])


if __name__ == "__main__":
    unittest.main()
