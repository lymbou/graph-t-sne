#!/usr/bin/env python3
"""Repeated experiments: thread scaling (steps 7/10) or k49 leaf capacity (8).

Each configuration gets its own process, one excluded warm-up and N measured
solves. Cases execute one at a time in a seeded shuffled order. coPapers requires
the previously recorded prediction before any data loading or execution.
"""
import argparse
import csv
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import random
import statistics
import subprocess
import sys
from zoneinfo import ZoneInfo

ROOT = Path(__file__).resolve().parents[1]
BACKENDS = ("pthreads", "openmp", "opencilk")
KERNEL_PHASES = ("probabilities", "attraction", "tree_build", "centers_of_mass",
                 "barnes_hut_walk", "normalization", "gradient")
PHASES = KERNEL_PHASES + ("total_phases", "solve_wall")
DATA = "data/k49_norm_10NN"
# coPapers is gated by its immutable pre-run prediction in main().
GRAPHS = {"k49_norm_10NN": (38547, 618158, 10.0),
          "com-Amazon": (334863, 1851744, 10.0),
          "coPapersDBLP": (540486, 30491458, 10.0)}


def capture(command):
    run = subprocess.run(command, cwd=ROOT, text=True, stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, check=False)
    return {"command": command, "returncode": run.returncode, "output": run.stdout.strip()}


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def write_json(path, data):
    path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def write_csv(path, rows):
    with path.open("w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


def validate_rows(rows, mode, backend, threads, repeats, leaf_capacity=16,
                  graph="k49_norm_10NN"):
    """Reject missing/duplicate/invalid samples instead of averaging them away."""
    expected_version = "sequential" if mode == "serial" else backend
    if len(rows) != repeats * len(PHASES):
        raise ValueError("Incomplete timing CSV")
    samples = {}
    fixed = None
    for row in rows:
        run, phase, seconds = int(row["run"]), row["phase"], float(row["seconds"])
        if run not in range(1, repeats + 1) or phase not in PHASES:
            raise ValueError("Unexpected repetition or phase")
        if (run, phase) in samples or not math.isfinite(seconds) or seconds < 0:
            raise ValueError("Duplicate, nonfinite or negative timing")
        if row["version"] != expected_version or int(row["threads"]) != threads:
            raise ValueError("Wrong implementation or worker count")
        parameters = (int(row["n"]), int(row["nnz"]), float(row["u"]),
                      int(row["leaf_capacity"]), float(row["theta"]))
        if parameters != (*GRAPHS[graph], leaf_capacity, 0.5):
            raise ValueError("Wrong graph, perplexity, leaf capacity or theta for this experiment")
        if fixed is not None and parameters != fixed:
            raise ValueError("Parameters changed within a case")
        fixed = parameters
        samples[run, phase] = seconds
    for run in range(1, repeats + 1):
        total = sum(samples[run, phase] for phase in KERNEL_PHASES)
        if total <= 0 or not math.isclose(total, samples[run, "total_phases"], rel_tol=1e-10, abs_tol=1e-12):
            raise ValueError("Invalid sum of phase times")
        if samples[run, "solve_wall"] + 1e-9 < total:
            raise ValueError("Solve wall time is shorter than its measured phases")


def summarize(rows):
    groups = {}
    for row in rows:
        key = row["backend"], row["mode"], int(row["threads"]), row["phase"]
        groups.setdefault(key, []).append(float(row["seconds"]))
    medians = {key: statistics.median(values) for key, values in groups.items()}
    summary = []
    for key, values in sorted(groups.items()):
        backend, mode, threads, phase = key
        median = medians[key]
        baseline = medians[backend, "serial", 1, phase]
        one_worker = medians[backend, "parallel", 1, phase]
        speedup = baseline / median if median > 0 else ""
        scaling = one_worker / median if mode == "parallel" and median > 0 else ""
        summary.append({
            "backend": backend, "mode": mode, "threads": threads, "phase": phase,
            "samples": len(values), "median_seconds": median,
            "min_seconds": min(values), "max_seconds": max(values),
            "serial_baseline_seconds": baseline, "speedup_vs_serial": speedup,
            "efficiency_vs_serial": speedup / threads if speedup != "" else "",
            "scaling_vs_parallel_p1": scaling,
        })
    return summary


def summary_text(summary, graph="k49"):
    lines = [f"{graph} thread scaling: median SUM OF PHASE TIMES (not end-to-end time)",
             "Backend      workers   serial ms   parallel ms   speedup   efficiency"]
    for backend in BACKENDS:
        for row in summary:
            if row["backend"] == backend and row["mode"] == "parallel" and row["phase"] == "total_phases":
                lines.append(f"{backend:12} {row['threads']:7d} "
                             f"{row['serial_baseline_seconds']*1000:11.3f} "
                             f"{row['median_seconds']*1000:13.3f} "
                             f"{row['speedup_vs_serial']:8.2f}x "
                             f"{row['efficiency_vs_serial']*100:10.1f}%")
    lines.extend(["", "Speedup = median serial time / median parallel time.",
                  "Each backend uses its own serial baseline from the SAME executable.",
                  "Apple Clang and OpenCilk Clang differ; compare complete implementations.",
                  "summary.csv also gives per-phase times, min/max and scaling vs parallel p=1."])
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--experiment", choices=("threads", "leaves"), default="threads")
    parser.add_argument("--graph", choices=tuple(GRAPHS), default="k49_norm_10NN")
    parser.add_argument("--leaf", type=int, default=16, help="fixed capacity for thread scaling")
    parser.add_argument("--profile", action="store_true", help="save per-run tree and accuracy metrics")
    parser.add_argument("--save-forces", action="store_true", help="with --profile, save serial and three p=4 force arrays as gzip CSV")
    parser.add_argument("--workers", type=int, default=4, help="fixed workers for a leaf sweep")
    parser.add_argument("--leaves", default="1,2,4,8,16,32,64,128", help="leaf sweep capacities, including 16")
    parser.add_argument("--repeats", type=int, default=5)
    parser.add_argument("--seed", type=int, default=20261127)
    parser.add_argument("--output-dir", type=Path)
    parser.add_argument("--prediction", type=Path, help="required pre-run forecast folder for coPapers")
    args = parser.parse_args()
    if not 1 <= args.repeats <= 1000:
        parser.error("--repeats must be between 1 and 1000")
    leaf_sweep = args.experiment == "leaves"
    if not 1 <= args.leaf <= 1000000:
        parser.error("--leaf must be between 1 and 1000000")
    if leaf_sweep and (args.graph!="k49_norm_10NN" or args.profile or args.save_forces):
        parser.error("Leaf sweep is k49 only; profile/force flags are for thread scaling")
    if args.save_forces and not args.profile:
        parser.error("--save-forces requires --profile")
    prediction = None
    if args.graph=="coPapersDBLP":
        if not args.prediction or not args.profile or args.leaf!=4:
            parser.error("coPapers requires --prediction, --profile and --leaf 4")
        import forecast_comparison
        prediction = forecast_comparison.load_prediction(args.prediction)
    elif args.prediction:
        parser.error("--prediction is only for coPapers")
    if args.profile:
        import graph_results
    data = "data/" + args.graph
    label = "k49" if args.graph=="k49_norm_10NN" else args.graph
    capacities = [args.leaf]
    if leaf_sweep:
        import leaf_analysis
        try:
            capacities = [int(value) for value in args.leaves.split(",")]
        except ValueError:
            parser.error("--leaves must be comma-separated integers")
        if (16 not in capacities or len(set(capacities)) != len(capacities)
                or any(m < 1 or m > 1000000 for m in capacities)):
            parser.error("--leaves must contain distinct positive capacities, including 16")
        if not 1 <= args.workers <= 256:
            parser.error("--workers must be between 1 and 256")
        capacities.sort()
    # A new directory preserves previous experiments. Explicit directories must
    # also be new; there is intentionally no overwrite option.
    stamp = datetime.now(ZoneInfo("Europe/Athens")).strftime("%Y%m%d-%H%M%S-%f")
    category = "leaf-sweep" if leaf_sweep else "benchmarks"
    out = args.output_dir or ROOT / "results" / category / (label + "-" + stamp)
    out = out.resolve()
    revision = capture(["git", "rev-parse", "HEAD"])
    working_tree = capture(["git", "status", "--short"])
    out.mkdir(parents=True, exist_ok=False)
    (out / "raw").mkdir()
    if leaf_sweep:
        jobs = [(backend, "parallel", args.workers, capacity)
                for backend in BACKENDS for capacity in capacities]
    else:
        jobs = [(backend, mode, workers, args.leaf) for backend in BACKENDS
                for mode, counts in (("serial", (1,)), ("parallel", (1, 2, 4, 8)))
                for workers in counts]
    random.Random(args.seed).shuffle(jobs)
    metadata = {
        "status": "running", "started_at": datetime.now(timezone.utc).isoformat(),
        "display_timezone": "Europe/Athens", "graph": data, "repetitions": args.repeats,
        "graph_dimensions": dict(zip(("n", "nnz", "u"), GRAPHS[args.graph])),
        "profile_metrics": args.profile, "save_forces": args.save_forces,
        "warmups_per_case": 1, "experiment": args.experiment,
        "leaf_capacities": capacities, "theta": 0.5,
        "workers": args.workers if leaf_sweep else [1, 2, 4, 8],
        "order_seed": args.seed, "case_order": jobs,
        "revision": revision, "working_tree_before_run": working_tree,
        "platform": platform.platform(), "machine": platform.machine(),
        "logical_cpus": os.cpu_count(),
        "runtime_environment_inherited": {k: v for k, v in os.environ.items()
                                          if k.startswith(("OMP_", "KMP_", "CILK_"))},
        "method": "Separate processes; one excluded warm-up then consecutive repetitions; "
                  "one case at a time, seeded shuffled case order; same-executable serial "
                  "oracle; all results validated outside timers; median of per-run totals.",
        "timing_scope": "Phase times exclude file I/O, validation, output, initial runtime "
                        "warm-up and outer output allocation/free. Allocations inside kernels "
                        "and their dispatch/synchronization are included. solve_wall includes "
                        "outer allocation but excludes freeing returned solution arrays.",
        "cases": [],
    }
    if leaf_sweep:
        metadata["selection_metric"] = "Median per-run sum of tree_build + centers_of_mass + barnes_hut_walk + normalization"
        metadata["quality_rule"] = "Record finite approximation errors even above 0.01; exclude those candidates from fastest-accurate selection. Probability/attraction and serial agreement must always pass."
    else:
        metadata["leaf_capacity"] = args.leaf
    if args.profile:
        metadata["quality_rule"] = "All repeated solves must agree with their serial oracle and supplied reference; strict 1% repulsion/Z checks. Tree metrics and Z also agree across cases."
        metadata["saved_solutions"] = []
    if prediction:
        metadata["pre_run_prediction"] = prediction["provenance"]
    if sys.platform == "darwin":
        metadata["hardware"] = capture(["sysctl", "machdep.cpu.brand_string", "hw.physicalcpu",
                                       "hw.logicalcpu", "hw.memsize", "hw.perflevel0.physicalcpu",
                                       "hw.perflevel1.physicalcpu"])
        metadata["power_at_start"] = capture(["pmset", "-g", "batt"])
        metadata["power_settings"] = capture(["pmset", "-g", "custom"])
    code = [ROOT / "Makefile"]
    for directory in ("src", "starter", "scripts"):
        code.extend(p for p in (ROOT / directory).rglob("*") if p.suffix in (".c", ".h", ".py", ".sh"))
    metadata["source_sha256"] = {str(p.relative_to(ROOT)): digest(p) for p in sorted(code)}
    dataset_files = [ROOT / (data + suffix) for suffix in (".mat", "-Y0.mat", "-ref.mat")]
    metadata["data_sha256"] = {str(p.relative_to(ROOT)): digest(p) for p in dataset_files}
    write_json(out / "metadata.json", metadata)
    print(f"Saving experiment: {out}", flush=True)
    try:
        # Always build from current flags/sources, preserving actual commands and
        # compiler diagnostics. Compilation finishes before any measurement.
        print("Building all three implementations...", flush=True)
        build = capture(["make", "-B", *BACKENDS])
        (out / "build.log").write_text(build["output"] + "\n", encoding="utf-8")
        if build["returncode"]:
            raise RuntimeError(f"Build failed; see {out / 'build.log'}")
        metadata["binary_sha256"] = {b: digest(ROOT / "build" / b) for b in BACKENDS}
        all_rows, all_metrics = [], []
        for order, (backend, mode, workers, capacity) in enumerate(jobs, 1):
            print(f"[{order:02d}/{len(jobs)}] {backend:8s} {mode:8s} p={workers} "
                  f"leaf={capacity} ({args.repeats} measured runs)", flush=True)
            suffix = f"-m{capacity}" if leaf_sweep else ""
            prefix = out / "raw" / f"{backend}-{mode}-p{workers}{suffix}"
            option = "--leaf-benchmark" if leaf_sweep else "--benchmark"
            if args.profile:
                option = "--profile-benchmark"
            save_case = args.save_forces and ((mode=="serial" and backend=="pthreads") or (mode=="parallel" and workers==4))
            command = [str(ROOT / "build" / backend), option, data, str(prefix),
                       mode, str(workers), str(args.repeats), str(capacity), "0.5"]
            if args.profile:
                command.append("save" if save_case else "no-save")
            env = os.environ.copy()
            env["CILK_NWORKERS"] = str(workers)
            run = subprocess.run(command, cwd=ROOT, env=env, text=True,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
            Path(str(prefix) + "-check.txt").write_text(run.stdout, encoding="utf-8")
            if run.returncode or "Benchmark validation: PASS" not in run.stdout:
                raise RuntimeError(f"Validation failed: {prefix}-check.txt\n{run.stdout}")
            with Path(str(prefix) + "-timings.csv").open(newline="", encoding="utf-8") as f:
                rows = list(csv.DictReader(f))
            validate_rows(rows, mode, backend, workers, args.repeats, capacity, args.graph)
            all_rows.extend({"case_order": order, "backend": backend, "mode": mode, **row} for row in rows)
            quality = None
            if leaf_sweep or args.profile:
                with Path(str(prefix) + "-metrics.csv").open(newline="", encoding="utf-8") as f:
                    metrics = list(csv.DictReader(f))
                if leaf_sweep:
                    leaf_analysis.validate_metrics(metrics, backend, workers, capacity, args.repeats)
                else:
                    graph_results.validate_metrics(metrics, mode, backend, workers, capacity, args.repeats, args.graph)
                quality = all(row["reference_check"] == "PASS" for row in metrics)
                all_metrics.extend({"case_order": order, "backend": backend, **row} for row in metrics)
            if save_case:
                archive = graph_results.archive_forces(Path(str(prefix)+"-forces.csv"))
                metadata["saved_solutions"].append({"backend": backend, "mode": mode, "workers": workers,
                    "file": str(archive.relative_to(out)), "sha256": digest(archive), "Z": metrics[-1]["Z"]})
            metadata["cases"].append({"order": order, "backend": backend, "mode": mode,
                                      "workers": workers, "leaf_capacity": capacity, "command": command,
                                      "approximation_quality_pass": quality,
                                      "CILK_NWORKERS": env["CILK_NWORKERS"], "validation": "PASS"})
            write_json(out / "metadata.json", metadata)
        if leaf_sweep:
            leaf_analysis.check_backends_agree(all_metrics, BACKENDS, capacities)
            summary = leaf_analysis.summarize(all_rows, all_metrics)
            write_csv(out / "raw-metrics.csv", all_metrics)
            metadata["fastest_accurate_observed"] = leaf_analysis.fastest_accurate(summary)
            text = leaf_analysis.summary_text(summary, BACKENDS, capacities, args.workers)
        else:
            summary = summarize(all_rows)
            text = summary_text(summary, label)
            if args.profile:
                graph_results.check_cases_agree(all_metrics)
                write_csv(out / "raw-metrics.csv", all_metrics)
                write_csv(out / "phase-profile.csv", graph_results.summarize(all_metrics))
                if args.save_forces:
                    graph_results.check_saved_solutions(out, metadata["saved_solutions"], GRAPHS[args.graph][0])
                worst_rep = max(float(r["repulsion_error"]) for r in all_metrics)*100
                worst_z = max(float(r["z_error"]) for r in all_metrics)*100
                text += f"Leaf={args.leaf}, theta=0.5 | max reference errors: Frep {worst_rep:.6f}%, Z {worst_z:.6f}%\n"
                text += "Per-phase times: summary.csv; tree/work counters: phase-profile.csv; all checks PASS.\n"
        write_csv(out / "raw-timings.csv", all_rows)
        write_csv(out / "summary.csv", summary)
        if prediction:
            comparison = forecast_comparison.compare(summary, prediction["rows"])
            write_csv(out / "prediction-comparison.csv", comparison)
            report = forecast_comparison.summary_text(comparison)
            (out / "prediction-comparison.txt").write_text(report, encoding="utf-8")
            text += "\n" + report
        (out / "summary.txt").write_text(text, encoding="utf-8")
        metadata["status"] = "complete"
        metadata["finished_at"] = datetime.now(timezone.utc).isoformat()
        if sys.platform == "darwin":
            metadata["power_at_end"] = capture(["pmset", "-g", "batt"])
        write_json(out / "metadata.json", metadata)
        print("\n" + text, end="", flush=True)
        label = "Leaf sweep checks" if leaf_sweep else "Benchmark checks"
        print(f"{label}: PASS\nSaved all raw timings, summaries and metadata: {out}", flush=True)
    except BaseException as error:
        metadata["status"] = "incomplete"
        metadata["error"] = str(error)
        write_json(out / "metadata.json", metadata)
        raise


if __name__ == "__main__":
    main()
