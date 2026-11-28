import copy
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import forecast_comparison as c


class ComparisonTests(unittest.TestCase):
    def fixtures(self):
        actual=[];predicted=[]
        for b,mode,p,phase in c.expected_keys():
            common=dict(backend=b,mode=mode,threads=p,phase=phase)
            actual.append(dict(common,samples=5,median_seconds=3,min_seconds=2.5,max_seconds=3.5))
            predicted.append(dict(common,predicted_seconds=2,alternative_seconds=1,
                                  sensitivity_low_seconds=.9,sensitivity_high_seconds=2.2))
        return actual,predicted

    def test_error_sign_and_no_accuracy_cutoff(self):
        actual,predicted=self.fixtures()
        result=c.compare(actual,predicted)
        self.assertEqual(len(result),120)
        self.assertTrue(all(r["signed_error_percent"]==50 for r in result))
        for r in actual:r.update(median_seconds=1,min_seconds=.9,max_seconds=1.1)
        self.assertTrue(all(r["signed_error_percent"]==-50 for r in c.compare(actual,predicted)))

    def test_missing_duplicate_and_nonfinite_rejected(self):
        actual,predicted=self.fixtures()
        for bad in (actual[:-1],actual+[actual[0]]):
            with self.assertRaises(ValueError):c.compare(bad,predicted)
        bad=copy.deepcopy(actual);bad[0]["median_seconds"]=float("nan")
        with self.assertRaises(ValueError):c.compare(bad,predicted)

    def test_committed_forecast_loads_without_running_target(self):
        prediction=c.load_prediction(c.ROOT/"results/predictions/coPapersDBLP-20261128-013802-180946")
        self.assertEqual(len(prediction["rows"]),120)
        self.assertEqual(prediction["provenance"]["commit"],c.FORECAST_COMMIT)


if __name__=="__main__":unittest.main()
