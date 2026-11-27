#!/usr/bin/env python3
"""Record phase-time forecasts using ONLY completed k49 and Amazon experiments.

No coPapers file is opened and no numerical executable is run. Target graph
dimensions are the published assignment values. This is a heuristic model,
not a fitted performance guarantee or a statistical confidence interval.
"""
import argparse
import csv
from datetime import datetime, timezone
import math
from pathlib import Path
import shutil
from zoneinfo import ZoneInfo
from benchmark import ROOT, BACKENDS, KERNEL_PHASES, capture, digest, write_csv, write_json

K49 = "results/benchmarks/k49-20261127-222456-688292"
AMAZON = "results/benchmarks/com-Amazon-20261127-222523-349492"
DIMENSIONS = {"k49": (38547, 618158), "amazon": (334863, 1851744),
              "copapers": (540486, 30491458)}


def cost(phase, graph):
    n, nnz = DIMENSIONS[graph]
    if phase == "probabilities":
        # Symmetrization performs a binary search in the neighbor's sorted row.
        # Mean degree is only a proxy, not the actual edge-weighted search cost.
        return nnz * math.log2(1 + nnz/n)
    if phase == "attraction":
        return nnz
    if phase in ("tree_build", "barnes_hut_walk"):
        return n * math.log2(n)
    if phase in ("centers_of_mass", "normalization", "gradient"):
        return n
    raise ValueError("Unknown phase")


def read_summary(path):
    with path.open(newline="") as f:
        records = list(csv.DictReader(f))
    index = {}
    for r in records:
        key = (r["backend"], r["mode"], int(r["threads"]), r["phase"])
        if key in index:
            raise ValueError("Duplicate source sample")
        values = [float(r[k]) for k in ("min_seconds", "median_seconds", "max_seconds")]
        if not all(math.isfinite(v) and v >= 0 for v in values) or not values[0] <= values[1] <= values[2] or values[1] == 0:
            raise ValueError("Invalid source timing")
        if int(r["samples"]) != 5:
            raise ValueError("Expected the completed five-repetition experiment")
        index[key] = r
    expected = {(b, mode, p, phase) for b in BACKENDS
                for mode, workers in (("serial", (1,)), ("parallel", (1,2,4,8)))
                for p in workers for phase in (*KERNEL_PHASES, "total_phases", "solve_wall")}
    if index.keys() != expected:
        raise ValueError("Source configurations/phases are incomplete or unexpected")
    return index


def forecast(k49, amazon):
    predictions, diagnostics = [], []
    configs = sorted({key[:3] for key in amazon})
    for backend, mode, workers in configs:
        phase_rows = []
        for phase in KERNEL_PHASES:
            key = (backend, mode, workers, phase)
            a, k = amazon[key], k49[key]
            factor = cost(phase,"copapers")/cost(phase,"amazon")
            primary = float(a["median_seconds"])*factor
            if phase == "probabilities":
                # Both Amazon and coPapers are unweighted; k49's bisection work
                # makes its probability time an unsuitable calibration anchor.
                alternative_factor = DIMENSIONS["copapers"][1]/DIMENSIONS["amazon"][1]
                alternative = float(a["median_seconds"])*alternative_factor
                alternate_name = "amazon_linear_edges"
                alternate_low = float(a["min_seconds"])*alternative_factor
                alternate_high = float(a["max_seconds"])*alternative_factor
            else:
                alternative_factor = cost(phase,"copapers")/cost(phase,"k49")
                alternative = float(k["median_seconds"])*alternative_factor
                alternate_name = "k49_same_cost_model"
                alternate_low = float(k["min_seconds"])*alternative_factor
                alternate_high = float(k["max_seconds"])*alternative_factor
                amazon_from_k49 = float(k["median_seconds"])*cost(phase,"amazon")/cost(phase,"k49")
                diagnostics.append(dict(backend=backend, mode=mode, threads=workers, phase=phase,
                    k49_median_seconds=float(k["median_seconds"]),
                    amazon_median_seconds=float(a["median_seconds"]),
                    amazon_estimated_from_k49_seconds=amazon_from_k49,
                    amazon_observed_over_estimate=float(a["median_seconds"])/amazon_from_k49))
            row = dict(backend=backend, mode=mode, threads=workers, phase=phase,
                leaf_capacity=4, theta=.5, amazon_median_seconds=float(a["median_seconds"]),
                scale_factor=factor, predicted_seconds=primary,
                alternative_model=alternate_name, alternative_seconds=alternative,
                sensitivity_low_seconds=min(float(a["min_seconds"])*factor, alternate_low),
                sensitivity_high_seconds=max(float(a["max_seconds"])*factor, alternate_high))
            phase_rows.append(row)
        predictions.extend(phase_rows)
        # A forecast sum of phase estimates; not a measured median of totals.
        predictions.append(dict(backend=backend, mode=mode, threads=workers,
            phase="total_phases", leaf_capacity=4, theta=.5,
            amazon_median_seconds=float(amazon[(backend,mode,workers,"total_phases")]["median_seconds"]),
            scale_factor="", predicted_seconds=sum(r["predicted_seconds"] for r in phase_rows),
            alternative_model="sum_of_phase_alternatives",
            alternative_seconds=sum(r["alternative_seconds"] for r in phase_rows),
            sensitivity_low_seconds=sum(r["sensitivity_low_seconds"] for r in phase_rows),
            sensitivity_high_seconds=sum(r["sensitivity_high_seconds"] for r in phase_rows)))
    return predictions, diagnostics


def explanation():
    return """# coPapers forecast, before execution

Settings: same machine/compiler flags as the input experiments; leaf=4,
theta=0.5; separate estimates for each backend and worker count. Reading,
validation and file output are excluded, as in the measured phase times.

Primary rule: T(coPapers, phase) = T(Amazon, phase) * cost(coPapers)/cost(Amazon).
Amazon is the primary anchor because it is closer in size and, like coPapers,
has unit edge weights. Each estimate uses the same backend/mode/worker count;
we do not assume perfect thread scaling.

- Probabilities: nnz * log2(1 + mean_degree), mean_degree=nnz/n. Uniform
  rows skip bisection, but symmetrization binary-searches each reverse edge.
  Mean degree is a heuristic proxy for that search cost; it does not capture
  degree skew or the actual edge-weighted distribution. The alternative is
  simple nnz scaling from Amazon. k49's weighted probability timings cannot
  calibrate this uniform-row phase directly.
- Attraction: nnz, assuming similar cost per sparse entry.
- Tree construction and Barnes-Hut walk: n*log2(n), assuming broadly similar
  spatial distributions and effective depth. This is not a worst-case bound.
- Centers of mass: n, assuming the number of tree cells grows with n at the
  fixed capacity. Normalization and gradient: n, reflecting their array loops.

For every phase except probabilities, an alternative estimate uses k49 with
the same cost model. calibration.csv also tests that model from k49 to the
already-measured Amazon. A ratio far from 1 warns that size alone does not
explain the data. These diagnostics are retained, not tuned against coPapers.

The sensitivity low/high values span the two model anchors/scenarios and
the observed source min/max times. They are NOT confidence intervals,
guarantees or formal error bounds; actual coPapers times can lie outside them.
Totals are sums of phase predictions, not measured medians. Differences in
cache/memory behavior, degree skew (coPapers max degree 3299 vs Amazon 549),
load balance, point geometry, duplicate coordinates and synchronization can
invalidate simple scaling. No claim that these factors were measured is made.

predictions.csv is the pre-run forecast to retain unchanged. Later measured
times and prediction errors should go into a separate comparison file. The
script reads only the two recorded source experiments and published graph
dimensions; it never opens coPapers files or runs an algorithm on coPapers.
"""


def main():
    import json
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", type=Path)
    args = parser.parse_args()
    inputs = {"k49": ROOT/K49, "amazon": ROOT/AMAZON}
    metas = {name: json.loads((p/"metadata.json").read_text()) for name,p in inputs.items()}
    for name,m in metas.items():
        if (m["status"]!="complete" or m["repetitions"]!=5 or m["leaf_capacity"]!=4 or m["theta"]!=.5
                or not m["profile_metrics"] or len(m["cases"])!=15
                or any(c["validation"]!="PASS" or not c["approximation_quality_pass"] for c in m["cases"])):
            raise ValueError("Source experiment is not the validated matched profile")
        if (m["graph_dimensions"]["n"],m["graph_dimensions"]["nnz"]) != DIMENSIONS[name]:
            raise ValueError("Wrong source graph")
    for key in ("source_sha256", "machine", "hardware"):
        if metas["k49"][key] != metas["amazon"][key]:
            raise ValueError("Calibration sources differ in code or hardware")
    # New forecasting/docs changes are allowed, numerical-source changes are not.
    for path, sha in metas["amazon"]["source_sha256"].items():
        if path.startswith(("src/", "starter/")) and digest(ROOT/path)!=sha:
            raise ValueError("Numerical sources changed since calibration: "+path)
    summaries = {name:read_summary(p/"summary.csv") for name,p in inputs.items()}
    rows, diagnostics = forecast(summaries["k49"],summaries["amazon"])
    stamp=datetime.now(ZoneInfo("Europe/Athens")).strftime("%Y%m%d-%H%M%S-%f")
    out=(args.output_dir or ROOT/"results/predictions"/("coPapersDBLP-"+stamp)).resolve()
    out.mkdir(parents=True,exist_ok=False)
    hashes={}
    for name,folder in inputs.items():
        target=out/"inputs"/name; target.mkdir(parents=True)
        for filename in ("metadata.json","summary.csv","phase-profile.csv"):
            source=folder/filename
            shutil.copyfile(source,target/filename)
            hashes[str(source.relative_to(ROOT))]=digest(source)
    write_csv(out/"predictions.csv",rows)
    write_csv(out/"calibration.csv",diagnostics)
    (out/"METHOD.md").write_text(explanation(),encoding="utf-8")
    text=["coPapersDBLP FORECAST ONLY: 4 workers, leaf=4, theta=0.5; milliseconds",
          "Phase                  Pthreads        OpenMP      OpenCilk"]
    for phase in (*KERNEL_PHASES,"total_phases"):
        values=[next(r["predicted_seconds"]*1000 for r in rows
                     if r["backend"]==b and r["mode"]=="parallel" and r["threads"]==4 and r["phase"]==phase)
                for b in BACKENDS]
        text.append(f"{phase:21s}"+"".join(f"{v:14.3f}" for v in values))
    text += ["", "These are predictions, not measured times. All worker counts and alternatives are in predictions.csv.",
             "Sensitivity scenarios are not confidence intervals. No coPapers algorithm was run."]
    (out/"summary.txt").write_text("\n".join(text)+"\n",encoding="utf-8")
    write_json(out/"metadata.json",dict(status="forecast_recorded",created_at=datetime.now(timezone.utc).isoformat(),
        display_timezone="Europe/Athens",target="coPapersDBLP",dimensions=DIMENSIONS,
        leaf_capacity=4,theta=.5,source_revision=capture(["git","rev-parse","HEAD"]),
        working_tree=capture(["git","status","--short"]),input_sha256=hashes,
        predictor_sha256=digest(Path(__file__)),predictions_sha256=digest(out/"predictions.csv"),
        copapers_algorithm_executed=False,forecast_rows=len(rows),calibration_rows=len(diagnostics)))
    print("\n".join(text)+f"\nPrediction saved: {out}\nPrediction checks: PASS")


if __name__=="__main__":
    main()
