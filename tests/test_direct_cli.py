"""Black-box checks of the new mode, using tiny subsets of the k49 input."""
import csv
import os
from pathlib import Path
import random
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from direct_analysis import FULL_N, validate_rows


class DirectCliTests(unittest.TestCase):
    def test_exact_limit_all_backends_and_invalid_order(self):
        with tempfile.TemporaryDirectory(prefix="direct-cli-", dir=ROOT / "build") as tmp:
            tmp = Path(tmp)
            order = list(range(FULL_N))
            random.Random(17).shuffle(order)
            path = tmp / "order.txt"
            path.write_text("".join(f"{i}\n" for i in order))
            env = dict(os.environ, CILK_NWORKERS="2")
            for backend in ("pthreads", "openmp", "opencilk"):
                for n in (2, 33):
                    with self.subTest(backend=backend, n=n):
                        prefix = str(tmp / f"{backend}-{n}")
                        command = [str(ROOT / "build" / backend), "--direct-benchmark", "data/k49_norm_10NN",
                                   prefix, "2", "2", "4", "0", str(n), str(path)]
                        run = subprocess.run(command, cwd=ROOT, env=env, capture_output=True, text=True)
                        self.assertEqual(run.returncode, 0, run.stdout+run.stderr)
                        with open(prefix+"-timings.csv", newline="") as f:
                            rows = list(csv.DictReader(f))
                        validate_rows(rows, backend, n, 2, 2, 4, theta=0)
                        self.assertLessEqual(max(float(r["Frep_error_vs_direct"]) for r in rows), 1e-12)
                        self.assertLessEqual(max(float(r["Z_error_vs_direct"]) for r in rows), 1e-12)
                        self.assertTrue(all(int(r["direct_pairs"])==n*(n-1) for r in rows))
            command[0] = str(ROOT / "build/pthreads")
            for bad in ([order[0]] * FULL_N, order[:-1], order[:-1]+[FULL_N], order+[0]):
                path.write_text("".join(f"{i}\n" for i in bad))
                run = subprocess.run(command, cwd=ROOT, env=env, capture_output=True, text=True)
                self.assertNotEqual(run.returncode, 0)
                self.assertIn("Invalid sample-order", run.stderr)


if __name__ == "__main__":
    unittest.main()
