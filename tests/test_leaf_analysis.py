import copy
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("leaf_analysis", Path(__file__).resolve().parents[1] / "scripts/leaf_analysis.py")
leaf = importlib.util.module_from_spec(spec)
spec.loader.exec_module(leaf)


def samples(capacity=16, factor=1, rep_error=.005):
    timing, metrics = [], []
    for run, (build, walk) in enumerate(((1, 100), (100, 1), (100, 100)), 1):
        common = dict(run=run, version="pthreads", backend="pthreads", threads=4,
                      n=38547, nnz=618158, u=10, leaf_capacity=capacity, theta=.5)
        values = dict(tree_build=build*factor, centers_of_mass=0,
                      barnes_hut_walk=walk*factor, normalization=0, total_phases=(build+walk+10)*factor)
        timing.extend(dict(common, phase=phase, seconds=seconds) for phase, seconds in values.items())
        metrics.append(dict(common, cells=50000, leaves=38547, max_depth=12, oversized_leaves=0,
                            visited_cells=100000, accepted_groups=20000, direct_pairs=90000,
                            Z=70000000, serial_error_max=1e-15, beta_error=1e-6,
                            attraction_error=1e-5, repulsion_error=rep_error, z_error=.005,
                            reference_check="PASS" if rep_error<=.01 else "OUT_OF_TOLERANCE"))
    return timing, metrics


class LeafAnalysisTests(unittest.TestCase):
    def test_median_of_sums_and_accuracy_filter(self):
        t16, m16 = samples()
        t4, m4 = samples(4, .25, .02)  # Fastest, but inaccurate.
        t8, m8 = samples(8, .5)
        summary = leaf.summarize(t16+t4+t8, m16+m4+m8)
        base = next(r for r in summary if r["leaf_capacity"]==16)
        self.assertEqual(base["repulsion_total_median_seconds"], 101)
        self.assertEqual(base["tree_build_median_seconds"] + base["barnes_hut_walk_median_seconds"], 200)
        picked = leaf.fastest_accurate(summary)
        self.assertEqual(picked[0]["leaf_capacity"], 8)
        self.assertEqual(picked[0]["speedup_vs_leaf16"], 2)
        leaf.validate_metrics(m4, "pthreads", 4, 4, 3)  # Keep rejected candidates in evidence.

    def test_all_inaccurate_has_no_pick(self):
        t, m = samples(rep_error=.02)
        self.assertEqual(leaf.fastest_accurate(leaf.summarize(t,m)), [])

    def test_invalid_metrics(self):
        _, valid = samples()
        leaf.validate_metrics(valid,"pthreads",4,16,3)
        mutations = [lambda rows: rows.pop(),
                     lambda rows: rows[0].update(run=2),
                     lambda rows: rows[0].update(Z=float("nan")),
                     lambda rows: rows[0].update(repulsion_error=float("nan")),
                     lambda rows: rows[0].update(serial_error_max=1e-3),
                     lambda rows: rows[0].update(beta_error=.1),
                     lambda rows: rows[0].update(reference_check="OUT_OF_TOLERANCE"),
                     lambda rows: rows[0].update(cells=50001),
                     lambda rows: rows[0].update(threads=8)]
        for mutate in mutations:
            with self.subTest(mutation=mutate):
                rows = copy.deepcopy(valid)
                mutate(rows)
                with self.assertRaises(ValueError):
                    leaf.validate_metrics(rows,"pthreads",4,16,3)

    def test_cross_backend_counters(self):
        _, a = samples()
        b = copy.deepcopy(a)
        for row in b:
            row["backend"] = "openmp"
        leaf.check_backends_agree(a+b, ("pthreads","openmp"), [16])
        b[0]["direct_pairs"] += 1
        with self.assertRaises(ValueError):
            leaf.check_backends_agree(a+b, ("pthreads","openmp"), [16])


if __name__ == "__main__":
    unittest.main()
