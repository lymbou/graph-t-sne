"""Validation and summaries for a fixed-worker leaf-capacity experiment."""
import math
import statistics

REPULSION_PHASES = ("tree_build", "centers_of_mass", "barnes_hut_walk", "normalization")
COUNTERS = ("cells", "leaves", "max_depth", "oversized_leaves",
            "visited_cells", "accepted_groups", "direct_pairs")
ERRORS = ("serial_error_max", "beta_error", "attraction_error", "repulsion_error", "z_error")


def validate_metrics(rows, backend, workers, capacity, repeats, *,
                     n=38547, nnz=618158, u=10, exact_tolerance=1e-4):
    if len(rows) != repeats or {int(r["run"]) for r in rows} != set(range(1, repeats + 1)):
        raise ValueError("Incomplete or duplicate leaf metrics")
    previous = None
    for row in rows:
        if (row["version"] != backend or int(row["threads"]) != workers
                or int(row["leaf_capacity"]) != capacity
                or int(row["n"]) != n or int(row["nnz"]) != nnz
                or float(row["u"]) != u or float(row["theta"]) != .5):
            raise ValueError("Wrong parameters in leaf metrics")
        counters = tuple(int(row[k]) for k in COUNTERS)
        cells, leaves, depth, oversized, visited, accepted, direct = counters
        if (not 1 <= leaves <= cells or not 0 <= depth <= 64
                or not 0 <= oversized <= leaves or visited < n
                or not 0 <= accepted <= visited or not 0 <= direct <= n * (n-1)):
            raise ValueError("Invalid tree/walk counters")
        z = float(row["Z"])
        if not math.isfinite(z) or z <= 0:
            raise ValueError("Invalid Z")
        if previous is not None and (counters != previous[0] or not math.isclose(z, previous[1], rel_tol=1e-12)):
            raise ValueError("Tree/walk results changed between repetitions")
        previous = counters, z
        errors = {name: float(row[name]) for name in ERRORS}
        if any(not math.isfinite(v) or v < 0 for v in errors.values()):
            raise ValueError("Invalid error measurement")
        if errors["serial_error_max"] > 1e-12 or errors["beta_error"] > exact_tolerance or errors["attraction_error"] > exact_tolerance:
            raise ValueError("Serial agreement or exact-reference check failed")
        expected = "PASS" if errors["repulsion_error"] <= .01 and errors["z_error"] <= .01 else "OUT_OF_TOLERANCE"
        if row["reference_check"] != expected:
            raise ValueError("Incorrect approximation-quality label")


def check_backends_agree(rows, backends, capacities):
    for capacity in capacities:
        cases = {backend: [r for r in rows if r["backend"] == backend and int(r["leaf_capacity"]) == capacity]
                 for backend in backends}
        if any(not values for values in cases.values()):
            raise ValueError("Missing backend/capacity")
        reference = cases[backends[0]][0]
        for values in cases.values():
            candidate = values[0]
            if (any(int(candidate[k]) != int(reference[k]) for k in COUNTERS)
                    or not math.isclose(float(candidate["Z"]), float(reference["Z"]), rel_tol=1e-12)):
                raise ValueError("Backends disagree on tree/walk counters or Z at the same leaf capacity")


def summarize(timing_rows, metric_rows):
    times, metrics = {}, {}
    for row in timing_rows:
        key = row["backend"], int(row["threads"]), int(row["leaf_capacity"])
        times.setdefault(key, {}).setdefault(int(row["run"]), {})[row["phase"]] = float(row["seconds"])
    for row in metric_rows:
        key = row["backend"], int(row["threads"]), int(row["leaf_capacity"])
        metrics.setdefault(key, []).append(row)
    if times.keys() != metrics.keys():
        raise ValueError("Timing and quality cases differ")
    result = []
    for key, runs in sorted(times.items()):
        backend, workers, capacity = key
        quality = metrics[key]
        if set(runs) != {int(row["run"]) for row in quality}:
            raise ValueError("Timing and quality repetitions differ")
        totals = [sum(run[phase] for phase in REPULSION_PHASES) for run in runs.values()]
        summary = {"backend": backend, "threads": workers, "leaf_capacity": capacity,
                   "samples": len(runs),
                   "repulsion_total_median_seconds": statistics.median(totals),
                   "repulsion_total_min_seconds": min(totals), "repulsion_total_max_seconds": max(totals),
                   "full_gradient_total_median_seconds": statistics.median(r["total_phases"] for r in runs.values())}
        for phase in REPULSION_PHASES:
            summary[phase + "_median_seconds"] = statistics.median(run[phase] for run in runs.values())
        summary.update({name: int(quality[0][name]) for name in COUNTERS})
        for name in ERRORS:
            summary[name + "_max"] = max(float(row[name]) for row in quality)
        summary["Z"] = float(quality[0]["Z"])
        summary["reference_pass"] = all(row["reference_check"] == "PASS" for row in quality)
        result.append(summary)
    baselines = {(r["backend"], r["threads"]): r["repulsion_total_median_seconds"]
                 for r in result if r["leaf_capacity"] == 16}
    for row in result:
        row["speedup_vs_leaf16"] = baselines[row["backend"], row["threads"]] / row["repulsion_total_median_seconds"]
    return result


def fastest_accurate(summary):
    picks = []
    for backend, workers in sorted({(r["backend"], r["threads"]) for r in summary}):
        eligible = [r for r in summary if r["backend"] == backend and r["threads"] == workers and r["reference_pass"]]
        if eligible:
            row = min(eligible, key=lambda r: (r["repulsion_total_median_seconds"], r["leaf_capacity"]))
            picks.append({name: row[name] for name in
                          ("backend", "threads", "leaf_capacity", "repulsion_total_median_seconds",
                           "repulsion_total_min_seconds", "repulsion_total_max_seconds", "speedup_vs_leaf16")})
    return picks


def summary_text(summary, backends, capacities, workers):
    indexed = {(r["backend"], r["leaf_capacity"]): r for r in summary}
    lines = [f"k49 leaf sweep: {workers} workers, theta=0.5, median repulsion-stage time",
             "Time = tree build + centers + tree walk + normalization (per-run sum).",
             " leaf    cells   Pthreads ms   OpenMP ms   OpenCilk ms   Frep err%   Z err%  quality"]
    for capacity in capacities:
        rows = [indexed[backend, capacity] for backend in backends]
        times = [r["repulsion_total_median_seconds"] * 1000 for r in rows]
        rep = max(r["repulsion_error_max"] for r in rows) * 100
        z = max(r["z_error_max"] for r in rows) * 100
        quality = "PASS" if all(r["reference_pass"] for r in rows) else "OUT"
        lines.append(f"{capacity:5d} {rows[0]['cells']:8d} {times[0]:13.3f} {times[1]:11.3f} "
                     f"{times[2]:13.3f} {rep:11.4f} {z:8.4f}  {quality}")
    lines.append("\nLowest observed median among candidates passing the 1% reference-error checks:")
    picks = fastest_accurate(summary)
    for row in picks:
        lines.append(f"  {row['backend']}: leaf={row['leaf_capacity']}, "
                     f"{row['repulsion_total_median_seconds']*1000:.3f} ms, "
                     f"{row['speedup_vs_leaf16']:.2f}x relative to leaf=16")
    if len(picks) < len(backends):
        lines.append("  Some backends have no accurate candidate; no choice is suggested for them.")
    lines.extend(["", "Compare min/max ranges before choosing; this sweep does not change defaults.",
                  "summary.csv includes separate phase times, tree/walk counters and all errors."])
    return "\n".join(lines) + "\n"
