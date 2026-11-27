"""Validation and summaries for paired direct/Barnes-Hut repulsion timings."""
import math
import statistics

METHODS = ("direct", "barnes_hut")
FULL_N = 38547


def validate_rows(rows, backend, n, workers, repeats, leaf, theta=.5):
    if len(rows) != 2 * repeats:
        raise ValueError("Incomplete paired timings")
    samples = {}
    for r in rows:
        run, method = int(r["run"]), r["method"]
        if run not in range(1, repeats+1) or method not in METHODS or (run, method) in samples:
            raise ValueError("Unexpected or duplicate sample")
        if (r["backend"], int(r["n"]), int(r["threads"]), int(r["leaf_capacity"]), float(r["theta"])) != (backend, n, workers, leaf, theta):
            raise ValueError("Mismatched experiment parameters")
        for key in ("seconds", "batch_seconds", "Z"):
            if not math.isfinite(float(r[key])) or float(r[key]) <= 0:
                raise ValueError("Nonpositive/nonfinite measurement")
        iterations = int(r["batch_iterations"])
        if not 1 <= iterations <= 128 or not math.isclose(float(r["batch_seconds"])/iterations, float(r["seconds"]), rel_tol=1e-12):
            raise ValueError("Invalid batch normalization")
        expected_position = 1 if METHODS.index(method) == (run-1) % 2 else 2
        if int(r["position"]) != expected_position:
            raise ValueError("Wrong alternating method order")
        for key in ("serial_Frep_error", "serial_Z_error", "Frep_error_vs_direct", "Z_error_vs_direct"):
            if not math.isfinite(float(r[key])) or float(r[key]) < 0:
                raise ValueError("Invalid error")
        if max(float(r[k]) for k in ("serial_Frep_error", "serial_Z_error")) > 1e-12:
            raise ValueError("Parallel/serial disagreement")
        approx = max(float(r[k]) for k in ("Frep_error_vs_direct", "Z_error_vs_direct"))
        if r["quality"] != ("PASS" if approx <= .01 else "OUT_OF_TOLERANCE"):
            raise ValueError("Incorrect quality label")
        if method == "direct" and approx != 0:
            raise ValueError("Direct method must agree with itself")
        for key in ("Frep_error_vs_supplied", "Z_error_vs_supplied"):
            if n == FULL_N:
                value = float(r[key])
                if not math.isfinite(value) or value < 0 or (method == "direct" and value > .01):
                    raise ValueError("Invalid supplied-reference check")
            elif r[key] != "":
                raise ValueError("Full-graph reference is invalid for subsets")
        counters = [int(r[k]) for k in ("cells", "leaves", "max_depth", "visited_cells", "accepted_groups", "direct_pairs")]
        if any(v < 0 for v in counters) or counters[-1] > n*(n-1):
            raise ValueError("Invalid counters")
        if method == "direct" and counters != [0, 0, 0, 0, 0, n*(n-1)]:
            raise ValueError("Direct work must include all ordered pairs")
        if method == "barnes_hut" and not (1 <= counters[1] <= counters[0] and counters[2] <= 64):
            raise ValueError("Invalid tree")
        samples[run, method] = r
    for run in range(1, repeats+1):
        if int(samples[run, "direct"]["batch_iterations"]) != int(samples[run, "barnes_hut"]["batch_iterations"]):
            raise ValueError("Unequal batch sizes")
    for method in METHODS:
        first = samples[1, method]
        for run in range(2, repeats+1):
            r = samples[run, method]
            for key in ("cells", "leaves", "max_depth", "visited_cells", "accepted_groups", "direct_pairs", "batch_iterations"):
                if int(r[key]) != int(first[key]):
                    raise ValueError("Work changed between repetitions")
            if not math.isclose(float(r["Z"]), float(first["Z"]), rel_tol=1e-12):
                raise ValueError("Z changed between repetitions")


def summarize(rows):
    groups = {}
    for r in rows:
        groups.setdefault((r["backend"], int(r["n"])), []).append(r)
    result = []
    for (backend, n), group in sorted(groups.items()):
        by_method = {m: [r for r in group if r["method"] == m] for m in METHODS}
        row = dict(backend=backend, n=n, threads=int(group[0]["threads"]),
                   leaf_capacity=int(group[0]["leaf_capacity"]), theta=float(group[0]["theta"]),
                   samples_per_method=len(by_method["direct"]))
        for method, values in by_method.items():
            times = [float(r["seconds"]) for r in values]
            row.update({method+"_median_seconds": statistics.median(times),
                        method+"_min_seconds": min(times), method+"_max_seconds": max(times)})
        row["direct_over_bh"] = row["direct_median_seconds"] / row["barnes_hut_median_seconds"]
        row["timing_ranges_overlap"] = (row["direct_min_seconds"] <= row["barnes_hut_max_seconds"]
                                        and row["barnes_hut_min_seconds"] <= row["direct_max_seconds"])
        row["Frep_error_vs_direct"] = max(float(r["Frep_error_vs_direct"]) for r in group)
        row["Z_error_vs_direct"] = max(float(r["Z_error_vs_direct"]) for r in group)
        row["quality"] = "PASS" if all(r["quality"] == "PASS" for r in group) else "OUT_OF_TOLERANCE"
        result.append(row)
    return result


def crossover(rows):
    """Observed stable median advantage; a sampled bracket, not an exact root."""
    ordered = sorted(rows, key=lambda r: r["n"])
    wins = [r["quality"] == "PASS" and r["direct_over_bh"] > 1 for r in ordered]
    for i, r in enumerate(ordered):
        if all(wins[i:]):
            if i == 0:
                return f"BH faster at every tested N (smallest {r['n']}); crossing not bracketed."
            previous = ordered[i-1]
            if previous["quality"] != "PASS":
                return f"BH faster from tested N={r['n']} onward; previous case fails accuracy."
            uncertainty = " Timing ranges overlap at a boundary." if (r["timing_ranges_overlap"] or previous["timing_ranges_overlap"]) else ""
            return f"Median crossover bracket: N={previous['n']} to {r['n']}; BH faster at all larger tested N." + uncertainty
    return "No sustained accurate BH advantage among tested sizes."


def summary_text(summary, backends, sizes, workers, leaf):
    lines = [f"k49 direct vs Barnes-Hut: {workers} workers, leaf={leaf}, theta=0.5",
             "Complete repulsion: BH includes tree build + centers + walk + normalization.",
             "Median times per call; scratch allocation/cleanup included for both methods.",
             "", "Backend          N    Direct ms       BH ms    Direct/BH   Frep err%   Z err%   quality"]
    for backend in backends:
        rows = [r for r in summary if r["backend"] == backend]
        for r in rows:
            marker = "~" if r["timing_ranges_overlap"] else " "
            lines.append(f"{backend:10s} {r['n']:7d} {r['direct_median_seconds']*1000:12.3f} "
                         f"{r['barnes_hut_median_seconds']*1000:11.3f} {r['direct_over_bh']:10.2f}x{marker} "
                         f"{r['Frep_error_vs_direct']*100:9.4f} {r['Z_error_vs_direct']*100:8.4f} {r['quality']}")
        lines += [crossover(rows), ""]
    lines += ["Direct/BH > 1: BH faster; < 1: direct faster. ~ means min/max ranges overlap.",
              "PASS quality means both BH errors vs exact direct <=1%; validation also checks serial agreement.",
              "Crossovers depend on these sampled coordinates, hardware, workers and parameters.",
              "Subset Z is recomputed locally; supplied full-graph reference is checked only at N=38547.",
              "This algorithm comparison is different from the serial/parallel speedup in step 7."]
    if FULL_N not in sizes:
        lines.append("SUBSET-ONLY RUN: full k49 direct comparison still outstanding.")
    return "\n".join(lines) + "\n"
