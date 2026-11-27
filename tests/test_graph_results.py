import copy
import csv
import gzip
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import graph_results as graph


def metrics():
    return [dict(run=run, backend="pthreads", version="pthreads", threads=4,
        n=334863, nnz=1851744, u=10, leaf_capacity=4, theta=.5,
        cells=225179, leaves=155147, max_depth=20, oversized_leaves=557,
        visited_cells=203732870, accepted_groups=120527208, direct_pairs=69729846,
        Z=7455339396., serial_error_max=1e-15, beta_error=0, attraction_error=2e-15,
        repulsion_error=.0082, z_error=.0049, reference_check="PASS",
        uniform_rows=334863, capped_rows=0) for run in (1,2)]


class GraphTests(unittest.TestCase):
    def test_uniform_graph_strict_checks(self):
        rows=metrics()
        graph.validate_metrics(rows,"parallel","pthreads",4,4,2,"com-Amazon")
        graph.check_cases_agree(rows)
        summary=graph.summarize(rows)
        self.assertEqual(summary[0]["uniform_rows"],334863)
        self.assertEqual(summary[0]["samples"],2)
        for key,value in (("uniform_rows",123),("beta_error",1e-15),
                          ("attraction_error",1e-8),("reference_check","OUT_OF_TOLERANCE")):
            with self.subTest(field=key):
                bad=copy.deepcopy(rows)
                bad[0][key]=value
                with self.assertRaises(ValueError):
                    graph.validate_metrics(bad,"parallel","pthreads",4,4,2,"com-Amazon")

    def test_cross_worker_consistency(self):
        rows=metrics()
        extra=copy.deepcopy(rows)
        for r in extra:
            r.update(threads=8,backend="openmp",version="openmp")
        graph.check_cases_agree(rows+extra)
        extra[-1]["visited_cells"]+=1
        with self.assertRaises(ValueError):
            graph.check_cases_agree(rows+extra)

    def test_archiving_and_saved_arrays(self):
        with tempfile.TemporaryDirectory(dir=ROOT/"build") as tmp:
            folder=Path(tmp)
            saved=[]
            data=[[0,0,1,2,3,4,-8,-8],[1,0,2,3,4,5,-8,-8]]
            for backend,mode,p in (("pthreads","serial",1),("pthreads","parallel",4),
                                   ("openmp","parallel",4),("opencilk","parallel",4)):
                source=folder/f"{backend}-{mode}.csv"
                with source.open("w",newline="") as f:
                    w=csv.writer(f);w.writerow(graph.FORCE_COLUMNS);w.writerows(data)
                original=source.read_bytes()
                target=graph.archive_forces(source)
                self.assertFalse(source.exists())
                with gzip.open(target,"rb") as f:
                    self.assertEqual(original,f.read())
                saved.append(dict(backend=backend,mode=mode,workers=p,file=target.name,Z=10))
            graph.check_saved_solutions(folder,saved,2)
            with self.assertRaises(ValueError):
                graph.check_saved_solutions(folder,saved,3)
            broken=folder/saved[-1]["file"]
            with gzip.open(broken,"wt",newline="") as f:
                w=csv.writer(f);w.writerow(graph.FORCE_COLUMNS)
                w.writerows([[0,0,1,2,30,4,-8,-8],data[1]])
            with self.assertRaises(ValueError):
                graph.check_saved_solutions(folder,saved,2)

    def test_copapers_is_not_available_before_predictions(self):
        run=subprocess.run([sys.executable,"-B","scripts/benchmark.py","--graph","coPapersDBLP"],
                           cwd=ROOT,capture_output=True,text=True)
        self.assertNotEqual(run.returncode,0)
        self.assertIn("invalid choice",run.stderr)
        self.assertNotIn("Saving experiment",run.stdout)


if __name__=="__main__":
    unittest.main()
