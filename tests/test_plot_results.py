"""Guard the plotted evidence against mixed experiments and altered summaries."""
import copy
import csv
from pathlib import Path
import sys
import unittest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'scripts'))
import plot_results as plots


class PlotTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data=plots.load_data()
        folder=ROOT/plots.RUNS['k49']
        with (folder/'raw-timings.csv').open() as f:
            cls.raw=list(csv.DictReader(f))
        with (folder/'raw-metrics.csv').open() as f:
            cls.metrics=list(csv.DictReader(f))

    def test_complete_real_evidence_and_separate_forecast(self):
        self.assertEqual(len(self.data['comparison']),120)
        self.assertEqual(len(self.data['leaf']),24)
        self.assertEqual(len(self.data['direct']),33)
        for rows in self.data['summaries'].values():
            self.assertEqual(len(rows),135)
        observed=plots.lookup(self.data,'coPapers','openmp')
        self.assertAlmostEqual(observed['median_seconds'],.901565,places=5)
        forecast=next(r for r in self.data['comparison'] if
                      (r['backend'],r['mode'],r['threads'],r['phase'])==('openmp','parallel',4,'total_phases'))
        self.assertLess(forecast['signed_error_percent'],-50)

    def test_missing_duplicate_wrong_graph_and_leaf_are_rejected(self):
        for raw in (self.raw[:-1],self.raw+[self.raw[0]]):
            with self.assertRaises(ValueError):
                plots.validate_profile(raw,self.metrics,'k49_norm_10NN')
        for key,value in [('leaf_capacity','16'),('n','334863'),('seconds','nan')]:
            bad=copy.deepcopy(self.raw);bad[0][key]=value
            with self.subTest(key=key),self.assertRaises(ValueError):
                plots.validate_profile(bad,self.metrics,'k49_norm_10NN')

    def test_summary_tampering_is_rejected(self):
        rows=[dict(a=1,b=.25)]
        plots.same_table(rows,[dict(a='1',b='0.25')])
        with self.assertRaises(ValueError):
            plots.same_table(rows,[dict(a='1',b='0.26')])

    def test_phase_shares_use_additive_means(self):
        # Deliberately anti-correlated phases: sums of medians would be wrong.
        raw=[]
        for be in plots.BACKENDS:
            for run in range(5):
                for i,phase in enumerate(plots.b.KERNEL_PHASES):
                    seconds=(100 if run==i else 1)
                    raw.append(dict(backend=be,mode='parallel',threads=4,phase=phase,seconds=seconds))
        shares=plots.phase_shares(raw,'synthetic')
        for be in plots.BACKENDS:
            rows=[r for r in shares if r['backend']==be]
            self.assertAlmostEqual(sum(r['share_percent'] for r in rows),100)
            self.assertAlmostEqual(rows[0]['mean_seconds'],20.8)
            self.assertAlmostEqual(rows[0]['share_percent'],100*20.8/106)


if __name__=='__main__': unittest.main()
