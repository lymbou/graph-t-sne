#!/usr/bin/env python3
"""Step 9: parallel direct repulsion versus complete Barnes-Hut repulsion.

Only k49 coordinates are used. Each N is a prefix of one saved shuffled node
order; this changes N without systematically selecting the first data labels.
"""
import argparse
import csv
from datetime import datetime, timezone
import math
import os
from pathlib import Path
import platform
import random
import subprocess
import sys
from zoneinfo import ZoneInfo

from benchmark import ROOT, DATA, BACKENDS, capture, digest, write_csv, write_json
from direct_analysis import FULL_N, validate_rows, summarize, summary_text


def check_backends(rows, sizes):
    for n in sizes:
        for method in ("direct", "barnes_hut"):
            selected = [r for r in rows if int(r["n"]) == n and r["method"] == method]
            if {r["backend"] for r in selected} != set(BACKENDS):
                raise ValueError("Missing backend")
            base = selected[0]
            for r in selected:
                if not math.isclose(float(r["Z"]), float(base["Z"]), rel_tol=1e-12):
                    raise ValueError("Cross-backend Z mismatch")
                for key in ("cells", "leaves", "max_depth", "visited_cells", "accepted_groups", "direct_pairs"):
                    if int(r[key]) != int(base[key]):
                        raise ValueError("Cross-backend work mismatch")


def check_full_forces(out, workers, order):
    baseline = None
    for backend in BACKENDS:
        path = out / "raw" / f"{backend}-n{FULL_N}-p{workers}-forces.csv"
        with path.open(newline="", encoding="utf-8") as f:
            records = list(csv.DictReader(f))
        if [int(r["node_id"]) for r in records] != order:
            raise ValueError("Wrong/missing original node IDs in saved forces")
        values = [[float(r[key]) for r in records]
                  for key in ("direct_Frep_x", "direct_Frep_y", "barnes_hut_Frep_x", "barnes_hut_Frep_y")]
        if any(not math.isfinite(v) for column in values for v in column):
            raise ValueError("Nonfinite saved force")
        if baseline is not None:
            for pair in (0, 2):
                scale = max(abs(v) for c in baseline[pair:pair+2] for v in c)
                delta = max(abs(a-b) for col in (pair, pair+1) for a, b in zip(values[col], baseline[col]))
                if delta > 1e-12 * (scale or 1):
                    raise ValueError("Cross-backend force mismatch")
        baseline = values


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--workers", type=int, default=4)
    parser.add_argument("--repeats", type=int, default=5)
    parser.add_argument("--leaf", type=int, default=4)
    parser.add_argument("--sizes", default="32,64,128,256,512,1024,2048,4096,8192,16384,38547")
    parser.add_argument("--seed", type=int, default=20261127)
    parser.add_argument("--output-dir", type=Path)
    args = parser.parse_args()
    if not 1 <= args.workers <= 256 or not 1 <= args.repeats <= 1000 or not 1 <= args.leaf <= 1000000:
        parser.error("Invalid workers, repeats or leaf capacity")
    try:
        sizes = sorted(int(s) for s in args.sizes.split(","))
    except ValueError:
        parser.error("Sizes must be comma-separated integers")
    if len(sizes) != len(set(sizes)) or not sizes or any(n < 2 or n > FULL_N for n in sizes):
        parser.error("Sizes must be distinct integers from 2 to 38547")
    stamp = datetime.now(ZoneInfo("Europe/Athens")).strftime("%Y%m%d-%H%M%S-%f")
    out = (args.output_dir or ROOT / "results/direct-comparison" / ("k49-"+stamp)).resolve()
    revision, working_tree = capture(["git", "rev-parse", "HEAD"]), capture(["git", "status", "--short"])
    out.mkdir(parents=True, exist_ok=False)
    (out / "raw").mkdir()
    order = list(range(FULL_N))
    random.Random(args.seed).shuffle(order)
    order_path = out / "sample-order.txt"
    order_path.write_text("".join(f"{i}\n" for i in order), encoding="utf-8")
    jobs = [(backend, n) for backend in BACKENDS for n in sizes]
    random.Random(args.seed+1).shuffle(jobs)
    metadata = {
        "status": "running", "experiment": "direct-vs-bh",
        "started_at": datetime.now(timezone.utc).isoformat(), "display_timezone": "Europe/Athens",
        "graph": DATA, "full_graph_n": FULL_N, "sizes": sizes, "workers": args.workers,
        "leaf_capacity": args.leaf, "theta": .5, "repetitions": args.repeats,
        "includes_full_k49": FULL_N in sizes, "subset_seed": args.seed,
        "case_order_seed": args.seed+1, "case_order": jobs, "python_version": platform.python_version(),
        "sample_order_sha256": digest(order_path),
        "sampling": "Prefixes of saved permutation of original zero-based IDs; same coordinates/order for all methods and backends. Recompute Z for each subset.",
        "timing_scope": "Complete normalized repulsion including scratch allocation and cleanup; BH includes tree construction and centers. Excludes file I/O, output arrays, runtime startup, serial oracles, one warm-up per method, validation and CSV writes.",
        "batching": "Equal iterations per method within a case: ceil(10ms / faster warm-up), clipped to [1,128]. Each sample is batch wall time / iterations. Tree rebuilt every call. Final output of each batch checked against serial oracle. Methods alternate AB/BA across repetitions.",
        "quality_rule": "Retain finite BH approximation errors above 1% as OUT_OF_TOLERANCE; exclude them from crossover conclusions. Parallel/serial errors must be <=1e-12. Full-graph direct result must also match supplied reference within 1%.",
        "revision": revision, "working_tree_before_run": working_tree,
        "platform": platform.platform(), "machine": platform.machine(), "logical_cpus": os.cpu_count(),
        "runtime_environment_inherited": {k: v for k, v in os.environ.items() if k.startswith(("OMP_", "KMP_", "CILK_"))},
        "cases": [],
    }
    if sys.platform == "darwin":
        metadata["hardware"] = capture(["sysctl", "machdep.cpu.brand_string", "hw.physicalcpu", "hw.logicalcpu", "hw.memsize", "hw.perflevel0.physicalcpu", "hw.perflevel1.physicalcpu"])
        metadata["power_at_start"] = capture(["pmset", "-g", "batt"])
        metadata["power_settings"] = capture(["pmset", "-g", "custom"])
    code = [ROOT / "Makefile"]
    for directory in ("src", "starter", "scripts"):
        code.extend(p for p in (ROOT / directory).rglob("*") if p.suffix in (".c", ".h", ".py", ".sh"))
    metadata["source_sha256"] = {str(p.relative_to(ROOT)): digest(p) for p in sorted(code)}
    metadata["data_sha256"] = {DATA+suffix: digest(ROOT / (DATA+suffix)) for suffix in ("-Y0.mat", "-ref.mat")}
    write_json(out / "metadata.json", metadata)
    print(f"Saving experiment: {out}\nBuilding all three implementations...", flush=True)
    try:
        build = capture(["make", "-B", *BACKENDS])
        (out / "build.log").write_text(build["output"]+"\n", encoding="utf-8")
        if build["returncode"]:
            raise RuntimeError(f"Build failed: {out / 'build.log'}")
        metadata["binary_sha256"] = {b: digest(ROOT / "build" / b) for b in BACKENDS}
        all_rows = []
        for case, (backend, n) in enumerate(jobs, 1):
            print(f"[{case:02d}/{len(jobs)}] {backend:8s} N={n:5d}, p={args.workers}, {args.repeats} measured pairs", flush=True)
            prefix = out / "raw" / f"{backend}-n{n}-p{args.workers}"
            command = [str(ROOT / "build" / backend), "--direct-benchmark", DATA, str(prefix),
                       str(args.workers), str(args.repeats), str(args.leaf), "0.5", str(n), str(order_path)]
            env = os.environ.copy()
            env["CILK_NWORKERS"] = str(args.workers)
            run = subprocess.run(command, cwd=ROOT, env=env, text=True,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
            Path(str(prefix)+"-check.txt").write_text(run.stdout, encoding="utf-8")
            if run.returncode or "Direct comparison validation: PASS" not in run.stdout:
                raise RuntimeError(f"Validation failed: {prefix}-check.txt\n{run.stdout}")
            with Path(str(prefix)+"-timings.csv").open(newline="", encoding="utf-8") as f:
                rows = list(csv.DictReader(f))
            validate_rows(rows, backend, n, args.workers, args.repeats, args.leaf)
            all_rows.extend(dict(case_order=case, **r) for r in rows)
            metadata["cases"].append(dict(order=case, backend=backend, n=n, command=command,
                                          CILK_NWORKERS=str(args.workers), validation="PASS",
                                          quality_pass=all(r["quality"] == "PASS" for r in rows)))
            write_json(out / "metadata.json", metadata)
        check_backends(all_rows, sizes)
        if FULL_N in sizes:
            check_full_forces(out, args.workers, order)
        summary = summarize(all_rows)
        report = summary_text(summary, BACKENDS, sizes, args.workers, args.leaf)
        write_csv(out / "raw-timings.csv", all_rows)
        write_csv(out / "summary.csv", summary)
        (out / "summary.txt").write_text(report, encoding="utf-8")
        metadata["status"] = "complete"
        metadata["finished_at"] = datetime.now(timezone.utc).isoformat()
        metadata["cross_backend_checks"] = "PASS"
        if sys.platform == "darwin":
            metadata["power_at_end"] = capture(["pmset", "-g", "batt"])
        write_json(out / "metadata.json", metadata)
        print("\n"+report+f"Direct comparison checks: PASS\nSaved results: {out}", flush=True)
    except BaseException as error:
        metadata["status"] = "incomplete"
        metadata["error"] = str(error)
        write_json(out / "metadata.json", metadata)
        raise


if __name__ == "__main__":
    main()
