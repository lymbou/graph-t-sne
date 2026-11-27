"""Check sample completeness and meaningful aggregation, without timing asserts."""
import copy
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("benchmark", Path(__file__).resolve().parents[1] / "scripts/benchmark.py")
bench = importlib.util.module_from_spec(spec)
spec.loader.exec_module(bench)


def samples(mode="serial", threads=1):
    rows = []
    # median(sum) is 101, while sum(medians) would incorrectly give 200.
    for run, (p, attraction) in enumerate(((1, 100), (100, 1), (100, 100)), 1):
        values = [p, attraction, 0, 0, 0, 0, 0, p + attraction, p + attraction + 1]
        for phase, seconds in zip(bench.PHASES, values):
            rows.append(dict(run=run, version="sequential" if mode == "serial" else "pthreads",
                             threads=threads, n=38547, nnz=618158, u=10,
                             leaf_capacity=16, theta=.5, phase=phase, seconds=seconds,
                             backend="pthreads", mode=mode))
    return rows


class BenchmarkTests(unittest.TestCase):
    def test_total_and_speedup_use_medians_of_runs(self):
        serial = samples()
        parallel = samples("parallel")
        p4 = samples("parallel", 4)
        for row in p4:
            row["seconds"] /= 4
        rows = bench.summarize(serial + parallel + p4)
        total = next(r for r in rows if r["threads"] == 4 and r["phase"] == "total_phases")
        self.assertEqual(total["serial_baseline_seconds"], 101)
        self.assertEqual(total["median_seconds"], 25.25)
        self.assertEqual(total["speedup_vs_serial"], 4)
        self.assertEqual(total["efficiency_vs_serial"], 1)
        self.assertEqual(total["scaling_vs_parallel_p1"], 4)

    def test_complete_samples(self):
        bench.validate_rows(samples(), "serial", "pthreads", 1, 3)

    def test_explicit_leaf_capacity(self):
        rows = samples()
        for row in rows:
            row["leaf_capacity"] = 4
        bench.validate_rows(rows, "serial", "pthreads", 1, 3, leaf_capacity=4)
        with self.assertRaises(ValueError):
            bench.validate_rows(rows, "serial", "pthreads", 1, 3)

    def test_amazon_dimensions_must_be_explicit(self):
        rows = samples()
        for row in rows:
            row.update(n=334863, nnz=1851744, leaf_capacity=4)
        bench.validate_rows(rows, "serial", "pthreads", 1, 3, 4, graph="com-Amazon")
        with self.assertRaises(ValueError):
            bench.validate_rows(rows, "serial", "pthreads", 1, 3, 4)

    def test_invalid_data_is_rejected(self):
        mutations = [lambda rows: rows.pop(),
                     lambda rows: rows.__setitem__(0, copy.copy(rows[1])),
                     lambda rows: rows[0].update(seconds=float("nan")),
                     lambda rows: rows[0].update(seconds=-1),
                     lambda rows: rows[0].update(threads=4),
                     lambda rows: rows[0].update(theta=.1),
                     lambda rows: rows[0].update(n=540486),
                     lambda rows: rows[7].update(seconds=200),
                     lambda rows: rows[8].update(seconds=1)]
        for mutate in mutations:
            with self.subTest(mutation=mutate):
                rows = samples()
                mutate(rows)
                with self.assertRaises(ValueError):
                    bench.validate_rows(rows, "serial", "pthreads", 1, 3)


if __name__ == "__main__":
    unittest.main()
