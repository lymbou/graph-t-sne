"""Graph-profile validation and lossless storage of the computed solutions."""
import csv
import gzip
import hashlib
from itertools import zip_longest
import math
from pathlib import Path
import shutil
from contextlib import ExitStack

from benchmark import GRAPHS
from leaf_analysis import COUNTERS, ERRORS, validate_metrics as validate_leaf_metrics

FORCE_COLUMNS = ["node", "beta", "Fattr_x", "Fattr_y", "Frep_x", "Frep_y", "gradient_x", "gradient_y"]


def validate_metrics(rows, mode, backend, workers, capacity, repeats, graph):
    n, nnz, u = GRAPHS[graph]
    unweighted = graph in ("com-Amazon", "coPapersDBLP")
    version = "sequential" if mode == "serial" else backend
    validate_leaf_metrics(rows, version, workers, capacity, repeats, n=n, nnz=nnz, u=u,
                          exact_tolerance=1e-12 if unweighted else 1e-4)
    for r in rows:
        if r["reference_check"] != "PASS":
            raise ValueError("Graph profile requires passing approximation quality")
        uniform, capped = int(r["uniform_rows"]), int(r["capped_rows"])
        if not 0 <= uniform <= n or not 0 <= capped <= n-uniform:
            raise ValueError("Invalid probability row counters")
        if unweighted and (uniform != n or capped != 0 or float(r["beta_error"]) != 0):
            raise ValueError("Unweighted graph must have uniform rows and zero beta")


def check_cases_agree(rows):
    if not rows:
        raise ValueError("Missing profile metrics")
    base = rows[0]
    for r in rows:
        if any(int(r[k]) != int(base[k]) for k in (*COUNTERS, "uniform_rows", "capped_rows", "n", "nnz", "leaf_capacity")):
            raise ValueError("Graph work counters differ across implementations/threads")
        if not math.isclose(float(r["Z"]), float(base["Z"]), rel_tol=1e-12):
            raise ValueError("Z differs across implementations/threads")


def summarize(rows):
    groups = {}
    for r in rows:
        groups.setdefault((r["backend"], r["version"], int(r["threads"])), []).append(r)
    result = []
    for (backend, version, threads), group in sorted(groups.items()):
        r = group[0]
        item = dict(backend=backend, version=version, threads=threads, samples=len(group))
        for key in ("n", "nnz", "leaf_capacity", *COUNTERS, "uniform_rows", "capped_rows"):
            item[key] = int(r[key])
        item.update(u=float(r["u"]), theta=float(r["theta"]), Z=float(r["Z"]))
        item.update({key+"_max": max(float(r[key]) for r in group) for key in ERRORS})
        item["quality"] = "PASS" if all(r["reference_check"]=="PASS" for r in group) else "FAIL"
        result.append(item)
    return result


def stream_digest(stream):
    h = hashlib.sha256()
    for block in iter(lambda: stream.read(1024*1024), b""):
        h.update(block)
    return h.digest()


def archive_forces(path):
    """Compress generated CSV losslessly; verify bytes before removing the copy."""
    target = Path(str(path)+".gz")
    with path.open("rb") as source, target.open("xb") as raw:
        with gzip.GzipFile(filename="", mode="wb", fileobj=raw, mtime=0) as compressed:
            shutil.copyfileobj(source, compressed)
    with path.open("rb") as source, gzip.open(target,"rb") as restored:
        if stream_digest(source) != stream_digest(restored):
            raise ValueError("Force CSV gzip verification failed; original retained")
    path.unlink()
    return target


def check_saved_solutions(folder, solutions, n):
    expected = {("pthreads", "serial", 1), ("pthreads", "parallel", 4),
                ("openmp", "parallel", 4), ("opencilk", "parallel", 4)}
    if len(solutions)!=4 or {(s["backend"],s["mode"],s["workers"]) for s in solutions} != expected:
        raise ValueError("Need the serial solution and all three four-worker solutions")
    solutions = sorted(solutions, key=lambda s: s["mode"]!="serial")
    baseline_z = float(solutions[0]["Z"])
    if not math.isfinite(baseline_z) or baseline_z <= 0:
        raise ValueError("Invalid saved Z")
    if any(not math.isclose(float(s["Z"]),baseline_z,rel_tol=1e-12) for s in solutions):
        raise ValueError("Saved Z values disagree")
    # Group x/y together, matching the normalized error used by the C checks.
    groups = ((0,), (1,2), (3,4), (5,6))
    scale, delta = [0.0]*4, [0.0]*4
    count = 0
    with ExitStack() as stack:
        readers = [csv.reader(stack.enter_context(gzip.open(folder/s["file"], "rt", newline=""))) for s in solutions]
        if any(next(reader, None) != FORCE_COLUMNS for reader in readers):
            raise ValueError("Unexpected force CSV header")
        for records in zip_longest(*readers):
            if any(r is None or len(r)!=8 or int(r[0])!=count for r in records):
                raise ValueError("Missing, duplicate or reordered saved node ID")
            values = [[float(x) for x in r[1:]] for r in records]
            if any(not math.isfinite(x) for v in values for x in v):
                raise ValueError("Nonfinite saved force")
            for g, columns in enumerate(groups):
                scale[g] = max(scale[g], *(abs(values[0][i]) for i in columns))
                delta[g] = max(delta[g], *(abs(v[i]-values[0][i]) for v in values[1:] for i in columns))
            count += 1
    if count != n or any(d > 1e-12*(s or 1) for d,s in zip(delta,scale)):
        raise ValueError("Saved force arrays disagree or have wrong length")
