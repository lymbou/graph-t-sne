"""Validate the committed pre-run forecast; compare without altering it."""
import csv
import json
import math
from pathlib import Path
import subprocess
from benchmark import ROOT, BACKENDS, KERNEL_PHASES, digest

# This prediction commit was pushed and verified before any coPapers execution.
FORECAST_COMMIT = "3cf3e2f415b65c919288c06e3659545caa9be3ce"
PHASES = (*KERNEL_PHASES, "total_phases")


def expected_keys():
    return {(b,mode,p,phase) for b in BACKENDS
            for mode,counts in (("serial",(1,)),("parallel",(1,2,4,8)))
            for p in counts for phase in PHASES}


def indexed(rows, phases=PHASES):
    index={}
    for r in rows:
        if r["phase"] not in phases:
            if r["phase"]=="solve_wall": continue
            raise ValueError("Unknown phase")
        key=(r["backend"],r["mode"],int(r["threads"]),r["phase"])
        if key in index: raise ValueError("Duplicate phase/configuration")
        index[key]=r
    if index.keys()!=expected_keys(): raise ValueError("Incomplete phase/configuration table")
    return index


def load_prediction(folder):
    folder=Path(folder).resolve()
    relative=folder.relative_to(ROOT)
    m=json.loads((folder/"metadata.json").read_text())
    if (m["status"]!="forecast_recorded" or m["target"]!="coPapersDBLP" or
            m["copapers_algorithm_executed"] or m["leaf_capacity"]!=4 or m["theta"]!=.5):
        raise ValueError("Invalid pre-run prediction metadata")
    # Byte comparison pins both metadata and predictions to the known pre-run
    # commit. A later regenerated forecast cannot silently replace this baseline.
    for filename in ("predictions.csv","metadata.json"):
        original=subprocess.check_output(["git","show",f"{FORECAST_COMMIT}:{relative}/{filename}"],cwd=ROOT)
        if original!=(folder/filename).read_bytes():
            raise ValueError("Pre-run prediction changed: "+filename)
    if digest(folder/"predictions.csv")!=m["predictions_sha256"]:
        raise ValueError("Prediction hash mismatch")
    for original,sha in m["input_sha256"].items():
        name="amazon" if "com-Amazon-" in original else "k49"
        if digest(folder/"inputs"/name/Path(original).name)!=sha:
            raise ValueError("Archived calibration input changed")
    source=json.loads((folder/"inputs/amazon/metadata.json").read_text())
    # Match the numerical implementation used for calibration; benchmark and
    # reporting code may evolve without changing the mathematical kernels.
    for path,sha in source["source_sha256"].items():
        if path.startswith(("src/","starter/")) and digest(ROOT/path)!=sha:
            raise ValueError("Numerical code changed since prediction calibration: "+path)
    with (folder/"predictions.csv").open(newline="") as f: rows=list(csv.DictReader(f))
    indexed(rows)
    return dict(rows=rows,provenance=dict(directory=str(relative),commit=FORECAST_COMMIT,
        predictions_sha256=m["predictions_sha256"],created_at=m["created_at"],
        note="Forecast verified before benchmark; original files remain unchanged."))


def compare(measured, predicted):
    actual, forecast=indexed(measured),indexed(predicted)
    output=[]
    for key in sorted(forecast):
        a,p=actual[key],forecast[key]
        observed=float(a["median_seconds"]); estimate=float(p["predicted_seconds"])
        low,high=float(a["min_seconds"]),float(a["max_seconds"])
        if not all(math.isfinite(v) and v>0 for v in (observed,estimate,low,high)) or not low<=observed<=high:
            raise ValueError("Invalid timing/prediction value")
        output.append(dict(backend=key[0],mode=key[1],threads=key[2],phase=key[3],
            samples=int(a["samples"]),predicted_seconds=estimate,measured_median_seconds=observed,
            measured_min_seconds=low,measured_max_seconds=high,
            actual_over_predicted=observed/estimate,
            signed_error_percent=100*(observed-estimate)/estimate,
            alternative_predicted_seconds=float(p["alternative_seconds"]),
            sensitivity_low_seconds=float(p["sensitivity_low_seconds"]),
            sensitivity_high_seconds=float(p["sensitivity_high_seconds"])))
    return output


def summary_text(rows):
    lines=["coPapers: measured / pre-run predicted time, 4 workers (milliseconds)",
           "Backend    Phase                 Predicted      Actual    Difference"]
    for backend in BACKENDS:
        for phase in PHASES:
            r=next(r for r in rows if r["backend"]==backend and r["mode"]=="parallel" and r["threads"]==4 and r["phase"]==phase)
            lines.append(f"{backend:10s} {phase:21s} {1000*r['predicted_seconds']:10.3f} {1000*r['measured_median_seconds']:11.3f} {r['signed_error_percent']:+10.1f}%")
    lines += ["Positive difference: slower than predicted; negative: faster.",
              "Total prediction sums phase estimates; measured total is the median of per-run sums.",
              "Forecast error is reported, not used as a numerical-correctness PASS/FAIL test.",
              "All worker counts: prediction-comparison.csv. Pre-run forecast files are unchanged."]
    return "\n".join(lines)+"\n"
