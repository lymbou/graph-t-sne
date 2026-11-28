import copy
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'scripts'))
import queue_benchmark as q


def fixture():
    rows=[]
    for pair in range(1,4):
        for v,variant in enumerate(q.VARIANTS):
            phase_time=.002 if variant=='before' else .001
            for phase in q.b.PHASES:
                seconds=phase_time if phase in q.b.KERNEL_PHASES else 7*phase_time+(phase=='solve_wall')*.0001
                rows.append(dict(pair=pair,position=1 if (pair-1)%2==v else 2,variant=variant,
                    threads=4,n=38547,nnz=618158,leaf_capacity=4,theta=.5,phase=phase,seconds=seconds,
                    serial_error_max=1e-15,repulsion_error=.008,z_error=.005,tree_expected_claims=300 if v==0 else 30,
                    tree_jobs=300,cells=200,leaves=100,max_depth=9))
    return rows


class QueueTests(unittest.TestCase):
    def test_complete_pairs_summary_and_claims(self):
        rows=q.validate(fixture(),'k49_norm_10NN',4,3,0)
        summary=q.summarize([dict(graph='k49_norm_10NN',**r) for r in rows])
        self.assertEqual(len(summary),9)
        for r in summary:
            if r['phase']!='solve_wall':self.assertAlmostEqual(r['speedup_before_over_after'],2)
            self.assertEqual(r['before_tree_expected_claims'],300)
            self.assertEqual(r['after_tree_expected_claims'],30)

    def test_incomplete_duplicate_order_and_tree_changes_rejected(self):
        cases=[fixture()[:-1],fixture()+fixture()[:1]]
        for key,value in [('position',2),('tree_jobs',301),('tree_expected_claims',301),
                          ('seconds',float('nan')),('serial_error_max',1e-5)]:
            rows=fixture();rows[0][key]=value;cases.append(rows)
        for rows in cases:
            with self.assertRaises(ValueError):q.validate(rows,'k49_norm_10NN',4,3,0)

    def test_slower_candidate_is_not_hidden_by_pass(self):
        rows=fixture()
        for r in rows:
            if r['variant']=='after':r['seconds']*=4
        q.validate(rows,'k49_norm_10NN',4,3,0)
        summary=q.summarize([dict(graph='k49_norm_10NN',**r) for r in rows])
        self.assertLess(summary[0]['speedup_before_over_after'],1)


if __name__=='__main__':unittest.main()
