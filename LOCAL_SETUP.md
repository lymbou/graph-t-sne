# Local macOS setup

This checkout is for developing Homework 1 on the laptop. It starts from
`AUTh-CSAL/graph-t-sne`, commit `dda960acfde12d02334a0a482d529764690e7f5c`.
The original assignment, reader, and datasets are unchanged.

## Machine

- Apple M1, arm64, 8 physical/logical CPU cores
- 8 GiB memory
- macOS 27.2.1 (26B131)
- Apple Command Line Tools with Apple Clang 21.0.0

## Dependencies

Homebrew supplies `libomp` and `libmatio` (including HDF5). Installed using:

```sh
HOMEBREW_NO_AUTO_UPDATE=1 brew install libomp libmatio
```

Homebrew also installed/upgraded their dependencies, including GCC. The
checks below use Apple Clang for sequential, Pthreads, and OpenMP programs.

OpenCilk 3.0 uses the official Apple Silicon archive:
https://github.com/OpenCilk/opencilk-project/releases/tag/opencilk/v3.0

The expected local directory is alongside this checkout:

```text
parallel-systems/
  graph-t-sne/
  toolchains/
    opencilk-3.0.0-arm64-apple-darwin24.3.0/
```

The toolchain is outside the repository and must not be committed. Set
`OPENCILK_ROOT` when using a different installation location. No global
compiler replacement or shell-profile change is needed.

## Verify the setup

From the repository directory:

```sh
bash env/check-macos.sh
```

The check compiles and runs a sum with sequential C, Pthreads, OpenMP, and
OpenCilk. Every sum must equal 5,000,050,000. It also checks C++17 with
Apple Clang and OpenCilk, builds the supplied reader, and reads the graph,
initial coordinates, and reference results for `k49_norm_10NN`.

To use only the supplied reader:

```sh
make -C starter CC=clang
./starter/readdata data/k49_norm_10NN
```

Expected graph: 38,547 nodes and 618,158 stored adjacency entries (309,079
undirected edges). The supplied parameters are `u=10`, `theta=0.5`.

## Verified on November 26, 2026

All four sum checks passed. Pthreads and OpenMP used 4 threads; OpenCilk
was configured with 4 workers. The C++17 checks passed for both compilers,
and the starter successfully read the first graph, its coordinates, and
its reference results. Full output: `results/setup/check-macos.txt`.

Installed versions: libomp 23.1.6, libmatio 1.6.0, HDF5 2.3.0, OpenCilk
3.0 (Clang 19.1.7), Apple Clang 21.0.0. Homebrew also upgraded GCC from
12.2.0 to 16.2.0 as a dependency.

OpenCilk emits an SDK-version metadata warning: its supplied ABI bitcode
was built with SDK 15.0, while this machine uses SDK 27.2. The warning was
not suppressed, and all installation checks passed. These small checks
do not replace validation of the actual homework algorithm.

## Scope and next work

The environment is ready. Step 1 now computes the probabilities P
sequentially in `src/probabilities.c`, using the supplied C reader.
Step 2 now computes attraction sequentially in `src/attraction.c` using
the probabilities and the supplied coordinates. Step 3 now builds an
adaptive quadtree, computes Barnes-Hut repulsion and Z, and assembles the
full gradient sequentially. Step 4 adds Pthreads for all computational phases,
validated on k49. Step 5 adds OpenMP and step 6 adds OpenCilk, both validated
on k49. All four versions now exist. Step 7 has completed repeated thread
scaling on k49; step 8 has completed leaf-capacity measurements. Step 9
has completed the parallel direct-sum/Barnes-Hut comparison on k49 and
nested subsets. Step 10 has completed matched leaf=4 profiling on k49 and Amazon.
Step 11 recorded and uploaded the phase-time predictions before execution.
Step 12 enables coPapers measurements against that immutable forecast.
Further analysis and final deliverables remain.
Setup checks are not performance measurements for the report.

Run the first step:

```sh
make probabilities
./build/probabilities data/k49_norm_10NN
```

Alternatively, `make step1` also saves beta to `results/step1/k49-beta.csv`.
`make test` runs independent small-graph checks, including a known analytic
distribution, uniform rows, varying degrees, entropy convergence, tied maxima,
and invalid asymmetric input.

Validation on k49: P sums to 1, symmetry error is 0, maximum conditional
row-sum error is 2.89e-15, and no entropy search hit the iteration cap.
Compared with the reference, maximum absolute beta error is 0.0001220703125;
normalized by the largest absolute reference beta it is 4.52653e-6. The
reference check uses a normalized tolerance of 1e-4 and prints both errors.
Full output: `results/step1/k49-check.txt`. This validates probabilities and
beta only, not the forces or the complete gradient.

Run the attraction step:

```sh
make attraction
./build/attraction data/k49_norm_10NN
```

Alternatively, `make step2` also saves beta and both attraction coordinates
to `results/step2/k49-attraction.csv`. The sparse kernel visits only the
stored graph edges and computes `P_ij/(1+distance_squared)` on the fly.
It returns Fattr as defined in the assignment; the factor 4 belongs to
the later gradient assembly, and gradient descent uses the opposite sign
of the full gradient.

Attraction tests cover a two-point analytic result, a three-point weighted
example, translation invariance, a sparse path with unequal degrees,
coincident points, and rejection of non-finite coordinates.

Validation on k49: maximum absolute Fattr difference from the reference
is 4.11407e-11; normalized by the largest absolute reference component it
is 1.28801e-5, below the 1e-4 weighted-graph check. The first point matches
the reference at the displayed precision. The sum over all points is
approximately (-4.89e-19, 2.29e-19), consistent with pairwise cancellation.
Full output: `results/step2/k49-check.txt`.

Run the tree, repulsion and gradient step:

```sh
make step3
```

This reruns P and attraction before the new phases at the supplied Y0.
It does not move the points or run an embedding optimizer. Outputs are
`results/step3/k49-forces.csv` (node, beta, Fattr, Frep, gradient),
`results/step3/k49-check.txt` (including Z and all reference errors), and
`results/step3/k49-timings.csv`. Node IDs start at zero. Repeating this
command replaces these three check-run files. See `STEP3_GUIDE.md` for a
Greek explanation and presentation notes.

The adaptive tree provisionally uses leaf capacity 16. Capacity tuning
and repeated performance measurements are still pending. Structure and
centers of mass are separate phases. Partitioning keeps point IDs in
contiguous ranges; an inverse permutation detects cells containing the
query point. The walk only accepts other internal cells using their full
square diagonal, computes repulsion and Z together, and evaluates leaves
point by point. Normalization uses one global Z, followed by
`gradient = 4 * (Fattr - Frep)`. Coincident points remain distinct; their
mutual contributions to Z must not be removed. Identical coordinates,
floating-point subdivision limits and a depth cap of 64 stop subdivision;
an oversized leaf is evaluated directly. Recursive calls use cell indices
because growing the cell array can move it in memory.

Validation on k49 with theta=0.5: 7,485 cells, 5,547 leaves, depth 9,
no oversized leaves. Frep normalized error is 0.00763455172 (0.763455%);
Z relative error is 0.00506811911 (0.506812%). Both pass the 0.01 check.
The reference uses theta=0.1 and is itself a near-exact approximation.
The previous beta and attraction checks also pass. The saved times are
one instrumented correctness run, excluding input/output; they are not
a benchmark or a measured speedup. The walk counts visited cells,
accepted groups and individually evaluated pairs.

`make test` also covers analytic repulsion, duplicates, the diagonal
acceptance boundary, exact theta=0 walks against direct all-pairs sums,
translation invariance, degenerate trees, and invalid inputs. An
independent finite-difference check of KL validates the full gradient's
sign, factor 4 and normalization. The new tests also passed with Clang
AddressSanitizer and UndefinedBehaviorSanitizer:

```sh
cc -Istarter -Isrc -O1 -g -std=c11 -Wall -Wextra -Wpedantic \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  tests/test_repulsion.c src/quadtree.c src/repulsion.c src/attraction.c \
  -lm -o build/test-repulsion-sanitize
./build/test-repulsion-sanitize
```

For later controlled experiments, the executable accepts an output prefix,
leaf capacity and optional theta override (default: the supplied state):

```sh
./build/repulsion data/k49_norm_10NN results/step3/k49 16 0.5
```

The direct O(n^2) function has sequential and parallel variants checked on
small inputs; the timed parallel direct-sum comparison on k49 is still pending.
At the end of this earlier step, no coPapersDBLP algorithm run had been made.

## Pthreads: step 4

```sh
make step4
```

This uses four persistent worker threads, compares every output with a fresh
sequential computation, and checks the supplied reference. Change the worker
count with `make step4 THREADS=2` (or 1, 8). Outputs for four workers are
`results/pthreads/k49-p4-forces.csv`, `k49-p4-check.txt` (including Z) and
`k49-p4-timings.csv`. Repeating the command replaces those files. The timings
contain both sequential and Pthreads values from one correctness run; they
are not final performance measurements. Reading, output, comparison and
thread creation are outside phase timers; dispatch and synchronization inside
each phase are included. Thread startup is reported separately. Full CLI:

```sh
./build/pthreads data/k49_norm_10NN results/pthreads/k49-p4 4 16 0.5
```

The common numerical loops accept an executor (`src/work.h`); existing
sequential entry points use NULL. `src/pthread_pool.c` creates workers once,
hands out chunks under a mutex and uses condition variables for job and
completion waits. Predicate loops handle spurious wakeups. Main coordinates
rather than counting as a worker. On task failure, every worker completes its
current callback before the caller can free scratch. There are no nested
dispatches. Shutdown uses `pthread_join`.

P uses private search scratch/counters per worker and a barrier before
symmetrization. Attraction and the tree walk distribute rows/points in chunks
of 64 and 32. Each task writes only its assigned outputs. A high-degree row
still belongs to one worker. Dynamic chunks reduce imbalance, but scheduling
and shared-memory traffic impose overhead.

`src/quadtree_parallel.c` constructs the adaptive tree breadth first. Workers
partition disjoint point ranges at each level. The coordinator assigns child
slots in a serial prefix pass and grows storage between jobs; workers then
install children into disjoint slots. Bounds and inverse point ordering are
parallel too. The single root partition, prefix passes, allocations and level
barriers limit scaling. Centers of mass are computed from deepest level to
root, with a barrier between depths. The serial recursive and parallel
level-based builders have identical geometry and point ordering, although
cell indices differ. Tests compare topology through child links.

Z uses fixed blocks of 2,048 rows, summed in parallel and merged in block
order, independent of worker count. All points then divide by ONE global Z
in parallel. Gradient assembly is parallel too. Block summation rounds
slightly differently from the serial single sum; we compare with a tolerance.

Verified November 26, 2026:

- All previous analytic tests still pass after sharing the numerical loops.
- Pthreads tests pass with 1, 2, 4 and 8 workers: pool reuse, failure recovery,
  fewer jobs than workers, unequal degrees, exact theta=0, tree topology,
  coincident/collinear points, direct sums and multi-block Z reductions.
- AddressSanitizer + UndefinedBehaviorSanitizer, and separately ThreadSanitizer,
  report no errors on this suite. This validates the exercised cases, not every
  possible execution.
- On k49 with four workers, beta, conditional P, symmetric P and attraction
  agree exactly with serial. Normalized differences are about 6.8e-15 for
  Frep, 6.7e-15 for Z and 6.1e-15 for the gradient, below 1e-12. Supplied-reference
  checks pass too. The saved force CSV also agrees with the committed step-3
  CSV in every column within 1e-12, with 38,547 point rows.

To reproduce the sanitizer checks, compile the Pthreads test source with
`src/pthread_pool.c` and the Makefile's `CORE_SOURCES`, using `-Istarter -Isrc
-O1 -g -std=c11 -pthread -lm`. Add `-fsanitize=address,undefined
-fno-omit-frame-pointer` for one binary and `-fsanitize=thread` for a separate
binary. The checked binaries are `build/test-pthreads-sanitize` and
`build/test-pthreads-tsan`; build outputs are ignored by Git.

The first check run showed that short phases, including tree construction
and centers, can take longer with threads because coordination outweighs
the saved work. Do not claim every phase became faster or infer final
speedups from one run. Scheduling/leaf tuning and scaling experiments remain.
See `STEP4_PTHREADS_GUIDE.md` for Greek learning notes.

## OpenMP: step 5

```sh
make step5
```

This compiles and runs the OpenMP implementation with four computational
threads, checks it against a fresh sequential solution and the supplied
reference, and saves `results/openmp/k49-p4-forces.csv`, `-check.txt` and
`-timings.csv`. Repeating replaces these check-run files. To change the
count use `make step5 THREADS=2`. Full CLI:

```sh
./build/openmp data/k49_norm_10NN results/openmp/k49-p4 4 16 0.5
```

On this Mac, Apple Clang uses the existing Homebrew libomp with
`-Xpreprocessor -fopenmp -isystem /opt/homebrew/opt/libomp/include`, the
library search path, an rpath and `-lomp`. The Makefile discovers the libomp
prefix with Homebrew; `OMP_PREFIX`, `OMP_CFLAGS` and `OMP_LIBS` are overridable.
On Linux it defaults to `-fopenmp` for compiling/linking (not tested here).
The first build reported pedantic C11 enum-range warnings inside libomp's
own `omp.h`; marking that third-party include directory as a system include
resolved those diagnostics without disabling warnings for project code.
No dependencies needed installation for this step.

`src/openmp_executor.c` implements the same synchronous work interface as
Pthreads, using an OpenMP parallel region and a `for schedule(dynamic,1)`
over algorithmic chunks. A chunk still contains the same number of rows or
cells as the Pthreads version. The thread ID selects private scratch;
outputs remain disjoint. Error flags use a bitwise-OR OpenMP reduction.
The parallel region's implicit final barrier waits for every callback,
including after a callback error. Nested dispatches are rejected even in an
inactive one-thread region, to prevent scratch-ID reuse.

All seven computational phases in `src/solver.c` use this executor, including
tree construction, centers, global normalization and gradient assembly.
The geometric tree, kernels, chunk sizes and deterministic Z block merge
are shared with Pthreads. OpenMP does not call our Pthreads pool. The main
thread participates as thread 0 in each OpenMP team; four means four total
computational threads, whereas the Pthreads main thread coordinates outside
its four workers. OpenMP team management replaces our manual mutex/condition
variable scheduling. Entering/leaving each region is included in phase time.

Initialization disables dynamic team shrinking, warms the runtime and
verifies the requested size. Each dispatch verifies it again; a runtime
limit cannot silently turn a claimed four-thread run into two threads.
Reading, comparison, output and the initial runtime warm-up are outside
phase timings. The warm-up is printed as `Backend startup`. As with previous
steps, saved timings are one correctness run, not a speedup experiment.

The comparison and CSV code previously in `src/pthreads_main.c` now lives
in `src/parallel_cli.c`, used by both small entry points. The numerical test
fixtures now live in `tests/parallel_checks.h`; both backends run the same
cases, with additional OpenMP-specific checks in `tests/test_openmp.c`.

Verified November 26, 2026:

- `make test` passes all earlier tests and OpenMP tests with 1, 2, 4 and 8
  threads, including actual OpenMP team/ID checks, failure recovery, nested
  rejection, small/exact/degenerate trees, direct sums and block reductions.
- A separate `OMP_THREAD_LIMIT=2` test correctly rejects a request for four
  threads. Its runtime warning is expected and belongs to this negative test.
- The OpenMP suite passes AddressSanitizer and UndefinedBehaviorSanitizer.
  We have not claimed an OpenMP ThreadSanitizer result.
- k49 with four threads passes sequential and reference checks. The saved
  force CSV is byte-identical to the committed four-thread Pthreads CSV;
  beta/attraction exactly match serial and repulsion/Z/gradient differ only
  at about 7e-15, below 1e-12. The tree and walk counters match too.
- The refactored Pthreads executable still passes on k49; its existing saved
  results were preserved.

Reproduce the OpenMP sanitizer suite:

```sh
cc -Istarter -Isrc -O1 -g -std=c11 -Wall -Wextra -Wpedantic \
  -Xpreprocessor -fopenmp -isystem /opt/homebrew/opt/libomp/include \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  tests/test_openmp.c src/openmp_executor.c src/probabilities.c src/attraction.c \
  src/quadtree.c src/quadtree_parallel.c src/repulsion.c src/solver.c \
  -L/opt/homebrew/opt/libomp/lib -Wl,-rpath,/opt/homebrew/opt/libomp/lib \
  -lomp -lm -o build/test-openmp-sanitize
./build/test-openmp-sanitize
```

Greek explanations: `STEP5_OPENMP_GUIDE.md`. Primary OpenMP documentation
consulted for the team and worksharing semantics:
[parallel](https://www.openmp.org/spec-html/5.2/openmpse57.html) and
[worksharing loops](https://www.openmp.org/spec-html/5.2/openmpse66.html).

## Step 6: OpenCilk

```sh
make step6
```

This builds with the local OpenCilk compiler and runs k49 with four workers.
`make step6 THREADS=2` selects two. The Makefile sets `CILK_NWORKERS` before
launching each process; initialization checks that the runtime count agrees
with the requested count. Unlike OpenMP, this does not resize a worker team
inside an existing process. For a direct invocation:

```sh
CILK_NWORKERS=4 ./build/opencilk data/k49_norm_10NN results/opencilk/k49-p4 4
```

Outputs are `results/opencilk/k49-p4-forces.csv`, `-check.txt` and
`-timings.csv`. The force CSV contains beta, attraction, repulsion and
gradient; the check file records global Z. Repeating the command replaces
these files. This does not upload them to GitHub.

`src/opencilk_executor.c` uses `cilk_for`, with one independent iteration
per logical task. Initially there are at most eight tasks per worker.
Each task processes a contiguous group of the shared kernel's chunks;
the runtime schedules those tasks. This extra grouping differs from the
Pthreads/OpenMP dynamic chunk scheduling and must be reported when comparing
performance. Eight is provisional, not a tuned optimum.

Each task owns a scratch slot, irrespective of which physical worker runs
it. The shared executor now distinguishes physical `workers` from
`scratch_slots`, and the probability/bounds/walk scratch arrays use the
latter. Pthreads/OpenMP retain one slot per worker. This avoids using the
deprecated Cilk worker-number API for memory ownership. All tasks complete
at the implicit loop sync before the next phase or cleanup, even on error.
Nested dispatch is rejected. Z still uses the same fixed block-order merge.

All seven computational phases use this executor, including level-wise
tree construction and bottom-up centers. There are still serial allocation,
prefix and final merge operations as in the other parallel versions.
Reading, comparison, saving and the explicit warm-up are outside phase
timings; task dispatch and synchronization within phases are included.
`Backend startup` measures our explicit initialization/warm-up, not full
process startup. The serial comparison inside this executable is compiled
with OpenCilk Clang 19.1.7; earlier executables use Apple Clang 21.0.0.
Compiler differences must be controlled or disclosed in final benchmarks.

Verified November 26, 2026:

- `make test` passes all previous suites and OpenCilk with 1, 2, 4 and 8
  workers. Tests cover exclusive task scratch, chunk coverage, nested-call
  rejection, failure recovery, extreme index arithmetic, every numerical
  phase, tree topology, exact/direct comparisons and degenerate coordinates.
- A separate two-worker process rejects a request claiming four workers.
- `make test-cilksan` reports **0 distinct races** on the small-graph suite.
  Cilksan runs serially while checking logical parallel dependencies; this
  is a race check, not a performance run or a proof for untested inputs.
- Four-worker k49 passes the sequential and supplied-reference checks.
  Its force CSV is byte-identical to the saved Pthreads/OpenMP CSVs:
  SHA-256 `62ffb8381882a052f770c76532676596243287e176d17dd814e739723f11bc68`.
  The differences from serial remain about 7e-15, below the 1e-12 tolerance;
  reference repulsion error remains 0.763455%, and Z error 0.506812%.

The existing SDK metadata warning is still emitted by the OpenCilk toolchain.
The normal link also warns about the newer deployment target of Homebrew
matio. The Cilksan link emits duplicate-rpath and input-verification warnings
on this macOS/toolchain combination. They were not suppressed; executables
run successfully. The race detector's result applies to the executed tests.

Greek explanations and a short presentation example: `STEP6_OPENCILK_GUIDE.md`.
Primary documentation: [OpenCilk getting started](https://www.opencilk.org/doc/users-guide/getting-started/)
and [parallel constructs](https://www.opencilk.org/doc/users-guide/convert-a-c-program/).

## Step 7: repeated measurements on k49

```sh
make step7
```

`scripts/benchmark.py` uses Python's standard library (Python 3.9+), rebuilds
all three executables and runs 15 configurations sequentially: a serial
baseline from each executable and each parallel backend at 1, 2, 4 and 8
workers. Default: one excluded full warm-up plus five measured repetitions.
Change the repetition count with `make step7 BENCH_REPEATS=7`.

The new `--benchmark` mode in `src/parallel_cli.c` loads data once per case,
uses the shared solver and checks every result against an untimed serial
oracle and the supplied reference outside the timers. Serial cases do not
initialize a parallel team. Each case runs in a separate process; case order
is shuffled reproducibly with seed 20261127 and saved. Within a case the
five samples are consecutive. No two measured processes run concurrently.
The supplied Y0 is unchanged, and every repetition rebuilds P and the tree.

Each run gets a fresh dated directory under `results/benchmarks/`, with raw
per-case timings/check logs, combined `raw-timings.csv`, per-phase
`summary.csv`, readable `summary.txt`, build commands and metadata. All seven
phase times are retained, plus their per-run sum and a wall-clock timer
around the solver call. The displayed total is the median of the per-run
phase sums, not the sum of independent phase medians. Raw files are never
silently replaced; incomplete experiments are marked as such.

Speedup uses the serial median from the same executable/compiler. The summary
also records speedup divided by p and scaling relative to that backend's
parallel p=1 run. Comparing Apple Clang vs OpenCilk Clang measures complete
implementations, not solely a difference between parallel runtimes. A phase
may be slower in parallel; measurements are not required to show speedup.

Timing exclusions: reading, reference/serial checks, output, initial runtime
warm-up and outer output allocation/free are outside phase sums. Allocations
inside each kernel and phase dispatch/synchronization remain included. The
separate `solve_wall` metric includes outer allocation and row-Z cleanup,
but not freeing the returned solution arrays after validation. It is also
not an end-to-end executable time. CPU affinity/frequency and temperature
are not controlled; power settings and available hardware details are recorded.

Verified November 27, 2026: `make test-benchmark` passed completeness,
nonfinite/negative/duplicate sample rejection, median-of-totals and speedup
tests. All 15 cases passed an end-to-end two-repetition smoke experiment
under `build/benchmark-smoke-step7` (270 timing rows); this is not the final
five-repetition data. The original Pthreads, OpenMP and OpenCilk correctness
CLIs still pass on k49. Kernel code was unchanged. Restricted execution
could not query sysctl during the smoke run; a separate permitted read
confirmed M1, 8 cores (4 performance + 4 efficiency) and 8 GiB RAM. A normal
Terminal run records these details directly.

Greek explanations: `STEP7_BENCHMARK_GUIDE.md`. This command only measures
k49 with leaf capacity 16 and theta 0.5. Leaf tuning, direct-sum crossover,
Amazon measurements, predictions and coPapers measurements remain to do.

The student's completed five-repetition thread-scaling experiment is saved
in `results/benchmarks/k49-20261127-180919-131851`: all 15 cases pass, with
675 timing rows. That dataset and its original measurement code were uploaded
in commit `e9456895b00017e62faee7f0c317844cc83fc684`.

## Step 8: leaf-capacity sweep on k49

```sh
make step8
```

This runs `scripts/benchmark.py --experiment leaves` with four workers
(`THREADS`), five repetitions (`BENCH_REPEATS`) and capacities
1, 2, 4, 8, 16, 32, 64, 128. Each backend/capacity gets its own process,
serial oracle at the same capacity, excluded parallel warm-up, and measured
repetitions. The 24 cases run sequentially in seeded shuffled order. Dataset,
Y0, u=10 and theta=0.5 remain fixed. All existing numerical kernels are unchanged.

The selection metric is the median of per-run sums of tree construction,
centers, Barnes-Hut walk and normalization. All other phase and full-gradient
times are also retained. A new `--leaf-benchmark` CLI mode additionally saves
per-repetition tree counts/depth, walk counts, Z and all reference/agreement
errors to `-metrics.csv`, outside phase timers.

The sweep records finite repulsion/Z reference errors even if they exceed 1%,
labels those candidates `OUT_OF_TOLERANCE`, and excludes them from the
fastest-accurate suggestion. Probability/attraction errors and disagreement
with the serial oracle still abort the run. The existing correctness CLI and
`--benchmark` retain their strict checks. The sweep's final PASS means the
experiment and agreement checks passed; approximation quality is a separate
column. No default leaf capacity is automatically changed.

New directories under `results/leaf-sweep/` hold raw timings, raw metrics,
phase/error summaries, build logs and environment/source metadata.
`scripts/leaf_analysis.py` checks consistency and produces the summary.
Tree/walk counters and Z must also agree across backends at the same capacity.
The printed error for each capacity is the worst over backends/repetitions.
Min/max timing ranges are saved to avoid treating a noisy minimum as a
definitive optimum. CSVs newly written by Python use LF line endings;
historical datasets are preserved.

Verified November 27, 2026: `make test-leaves` passes the prior benchmark
aggregation tests plus leaf checks for median-of-sums, accurate-candidate
selection, rejecting invalid metrics and cross-backend counter agreement.
An end-to-end two-repetition run passes all 24 cases under
`build/leaf-smoke-step8` (432 timing rows, 48 metric rows). These are smoke
results, not the student's five-repetition experiment. Greek explanation:
`STEP8_LEAF_GUIDE.md`.

The original thread-scaling driver also passes a one-repetition regression
run across its 15 cases. A controlled theta=2 diagnostic confirms that the
sweep records an inaccurate candidate as OUT_OF_TOLERANCE, while the ordinary
benchmark rejects it. That diagnostic is only a validation test under `build/`;
the actual leaf sweep keeps theta=0.5. The existing correctness CLI still passes.

Keep separate timings for probability construction, attraction, quadtree
construction, centers of mass, and the Barnes-Hut walk. Record predictions
for coPapersDBLP before benchmarking its algorithm phases. Record genuine
bugs and AI assistance as the work progresses.

The student completed the five-repetition leaf sweep (24 cases) in
`results/leaf-sweep/k49-20261127-211118-956402`; all checks and the 1% quality
criteria pass. The observed lowest median repulsion-stage times are leaf=4
for Pthreads (50.779 ms) and OpenCilk (49.857 ms), and leaf=8 for OpenMP
(47.913 ms). OpenMP leaf=4 is 48.336 ms, less than 1% slower than leaf=8.
Some timing ranges overlap. A common capacity 4 was recommended for the next
k49, four-worker experiment; this is not a universal optimum. Existing
defaults and historical leaf=16 measurements are preserved.
The leaf experiment predates the additive step-9 CLI/build changes. Exact
earlier copies of its two affected source files are retained in that result
directory's `source-at-measurement/`, verified against its original SHA256
metadata. All other measured source files match the versions in the commit
that first uploads these experiments. The original measurement files are
unchanged.

## Step 9: direct repulsion versus Barnes-Hut

`make step9` runs `scripts/direct_benchmark.py` with four workers, leaf=4,
theta=0.5, and five repetitions by default. It compares the existing
parallel direct kernel with complete parallel Barnes-Hut repulsion in all
three backends. It covers 11 nested sampled sizes from 32 through the full
38547-node k49 graph. It does not process Amazon or coPapersDBLP.

The driver saves the seeded permutation of original IDs. Each subset has
its own recomputed Z; the supplied full-graph reference is only used for
full k49. Both methods must agree with their same-executable serial oracle
to 1e-12; BH/direct approximation errors above 1% are retained and marked
OUT_OF_TOLERANCE, excluding that case from crossover conclusions. Cross-backend
counters, Z and saved full-graph force arrays are also checked.

Times include method scratch allocation/cleanup and normalization; BH also
includes building the tree and centers. Reading, output, runtime startup,
oracles, one warm-up per method, validation and outer force-array allocation
are excluded. Small timings use equally sized batches for both methods,
targeting 10 ms for the faster warm-up, capped at 128 calls. Trees are rebuilt
every call; only the last output of a batch is validated. AB/BA method order
alternates across repetitions. Min/max ranges and per-call median times are
saved; the reported crossover is a sampled bracket, not a universal threshold.

New folders in `results/direct-comparison/` hold raw timings, check logs,
full-graph forces indexed by original ID, sample order, summaries, compiler
logs and source/data/binary/environment metadata. Greek explanation:
`STEP9_DIRECT_GUIDE.md`. No numerical kernel changed for this step.

Verified November 27, 2026: `make test-direct test-leaves` passes the new
aggregation/crossover tests and previous benchmark/leaf tests. Running
`python3 -B tests/test_direct_cli.py` passes theta=0 exact-limit checks for
N=2 and N=33 with two workers in all three backends, and rejects duplicate,
missing, out-of-range and extra sample IDs. A two-repetition end-to-end
experiment in `build/direct-smoke-step9` completes all 33 cases (132 timing
rows), including full-k49 exact repulsion, supplied-reference checks and
cross-backend full-force checks. All approximation-quality checks pass.
These are technical smoke results. Source fingerprints in the smoke metadata
match the tested implementation. No numerical defect was exposed by these tests.

The student subsequently completed the five-repetition experiment in
`results/direct-comparison/k49-20261127-213459-260554`: all 33 cases and
330 timing rows pass, including approximation quality and cross-backend
full-force checks. Saved summaries were independently recomputed from raw
rows before upload, and source/data fingerprints match the measured files.
The observed median crossover is bracketed by N=2048 and 4096 for Pthreads
and OpenMP, and N=1024 and 2048 for OpenCilk. These brackets concern the
saved sample, four workers, leaf=4 and theta=0.5; they are not exact or
universal crossover thresholds.

At full N=38547, direct/BH median times in milliseconds are 661.320/50.900
for Pthreads (12.99x), 605.166/48.980 for OpenMP (12.36x), and
609.270/48.189 for OpenCilk (12.64x). The normalized force error versus exact
direct is about 0.8045%, and the Z error about 0.5155%, in all three backends.
These ratios compare algorithms at equal worker count, not parallel speedup
over a serial baseline. Min/max timings remain in the saved CSV summaries.

## Step 10: matched graph profiles before predicting coPapers

`make step10` runs k49 and then com-Amazon at leaf=4 and theta=0.5,
with five repeats, serial baselines per compiler/backend and parallel
workers 1, 2, 4 and 8. k49 is repeated because step 7 used leaf=16; the
new runs keep parameters matched for cross-graph comparison. Existing
experiments are preserved in their original directories. The default
step-7 and step-8 commands retain their previous settings.

`scripts/benchmark.py` now accepts explicitly validated k49/Amazon graph
choices, a fixed leaf capacity, and optional strict profiling and saved
solutions. coPapers is deliberately not an accepted graph choice yet.
The shared C CLI's `--profile-benchmark` mode records all phase timings,
per-run tree/walk/accuracy metrics and probability uniform/capped counts.
It optionally writes the final checked force arrays outside timers. The
numerical kernels and executors are unchanged. The strict reference checks
remain active; unlike the diagnostic leaf sweep, profiles reject inaccurate
approximation results. Amazon requires beta/attraction errors <=1e-12.

Each graph produces 675 timing rows and 75 metric rows, plus 135 timing
summary rows and 15 work-profile rows. The serial Pthreads-compiler solution
and the p=4 solution from each parallel backend are saved as gzip CSVs.
`scripts/graph_results.py` verifies lossless compression before removing
generated uncompressed copies, validates all node IDs and finite components,
and checks normalized cross-implementation beta/force/gradient errors and Z
to 1e-12. Cross-case tree/work counts and Z must agree as well. Reading,
validation, writing and compression are excluded from phase timings.

The first Amazon correctness check passed with 334863 nodes, 925872 edges,
leaf=4 and theta=0.5: normalized repulsion error about 0.812643%, Z error
about 0.483076%, beta error zero and attraction error about 1.94e-15.
It recorded 225179 cells, 155147 leaves, depth 20 and 557 oversized leaves;
guarded leaves are allowed and handled directly. The guide is
`STEP10_AMAZON_GUIDE.md`. At the end of step 10, no coPapers algorithm phase had been run.

Verified November 27, 2026: `make test-graphs test-direct` passes 18 analysis
and validation tests, including graph-specific dimensions, uniform-row
checks, archive byte recovery, saved-array disagreement detection and the
coPapers CLI exclusion. One-repetition end-to-end checks complete all 15
cases on each graph under `build/k49-profile-smoke-step10` and
`build/amazon-profile-smoke-step10`. Each smoke run saves 135 timing rows,
15 metric rows and four validated compressed solutions. All cases and
cross-implementation checks pass; source fingerprints match the tested
implementation. These smoke timings are not final measurement evidence.
The old benchmark and leaf-benchmark routes also pass a k49 regression;
a theta=2 diagnostic is rejected by the new strict profile mode as intended.
No numerical defect was exposed by these checks.

The student completed both five-repetition runs:

- `results/benchmarks/k49-20261127-222456-688292`
- `results/benchmarks/com-Amazon-20261127-222523-349492`

All 15 cases per graph pass. Before upload, raw timing/metric completeness,
recomputed summaries, source/data hashes and the four saved force archives
per graph were verified. These are the final step-10 measurements, separate
from the smoke runs. At four workers, median total phase times (ms) are
66.311 / 685.333 for Pthreads, 65.774 / 645.718 for OpenMP and
65.944 / 643.227 for OpenCilk, listing k49 / Amazon respectively.
At eight workers Amazon takes 588.685, 556.673 and 586.281 ms respectively.
The Barnes-Hut walk dominates Amazon; for OpenMP at four workers its median
is 605.080 ms, versus 40.516 ms on k49. Probability construction is similar
(25.598 versus 23.210 ms), with all Amazon rows uniform and beta=0.
Reference repulsion/Z errors remain below 1% on both graphs.

Efficiencies above 100% relative to the sequential baseline should not be
interpreted as CPU utilization: the parallel implementation with one worker
is already faster than the sequential implementation on Amazon. The saved
`scaling_vs_parallel_p1` field separates scaling from that baseline difference.
Timing ranges are retained; these measurements alone do not isolate the
hardware/cache causes of the baseline difference.

Next, record per-phase coPapers predictions from these two graphs before
measuring it. Remaining work also
includes graph/phase analysis and plots, an actual bug or slow-code case
with evidence and a fix, the four-page report with AI disclosure, and the
five-slide live presentation (at most four minutes) with code preparation.

## Step 11: recorded coPapers predictions, before execution

`make step11` reads the two completed step-10 profiles and writes a new
timestamped folder under `results/predictions/`. It does not open coPapers
data or execute numerical programs. Target dimensions come from README:
n=540486, nnz=30491458. Source experiments must be complete, matched at
leaf=4/theta=0.5, and have five repetitions, the same code/hardware and
passing checks. Numerical source hashes must still match calibration.

The primary model scales each Amazon phase at the same backend/mode/worker
count: P by nnz*log2(1+nnz/n), attraction by nnz, tree construction/walk by
n*log2(n), and centers/normalization/gradient by n. The mean-degree search
proxy for P is a heuristic for reverse-edge binary searches, not an exact
operation count. Amazon/coPapers have uniform rows; weighted k49 probability
times are unsuitable for calibrating that phase. A linear-edge alternative
is retained for P, and a k49-anchor alternative for the other phases.
Diagnostics compare the model's k49-to-Amazon estimates with existing data.
Sensitivity envelopes span source timing extrema and alternative models;
they are not confidence intervals or guaranteed bounds. Totals sum phase
estimates, rather than representing a measured median of run totals.

Each prediction folder contains 120 forecast rows, 90 calibration rows,
the explicit method, copies/hashes of source summaries and metadata, and
the predictor's hash. Preserve this pre-run evidence unchanged. Later
coPapers measurements and prediction errors belong in separate files.
At this prediction step the benchmark driver excluded coPapers; step 12
subsequently enables it only with the verified committed forecast.

Verified November 28, 2026: `make test-prediction` passes three tests of
phase scaling, completeness/totals/alternative anchors and rejection of
invalid calibration data. A successful dry run in
`build/prediction-smoke-step11` forecasts p=4 totals of approximately
2.170 s (Pthreads), 1.971 s (OpenMP), and 2.016 s (OpenCilk). These are
model outputs, not coPapers measurements. Greek guide: `STEP11_PREDICTION_GUIDE.md`.

The student recorded the formal forecast on November 28, 2026 at 01:38
Europe/Athens in `results/predictions/coPapersDBLP-20261128-013802-180946`.
Before upload, the 120 forecast rows and 90 calibration rows were recomputed
from the archived inputs and matched exactly. Predictor, prediction and
input hashes also match. The original artifact files are unchanged.
At four workers, total predicted times are 2169.545 ms (Pthreads),
1970.850 ms (OpenMP), and 2016.234 ms (OpenCilk). These totals include
all seven computational phases and exclude input/output.

For OpenMP at four workers, the main P estimate is 909.848 ms using the
degree-search proxy, versus 421.506 ms in the linear-edge alternative.
The main Barnes-Hut walk estimate is 1013.384 ms, versus 710.155 ms from
the k49 anchor. Retain these scenario differences when discussing model
uncertainty; they are not measured coPapers timings or confidence bounds.
This forecast was committed before any coPapers algorithm execution.
Later observations must be added separately, preserving this prediction.

## Step 12: measured coPapers versus the pre-run forecast

`make step12` runs the same full phase profiler on coPapersDBLP, leaf=4,
theta=0.5, serial baselines and workers 1/2/4/8 in all three backends,
with five repeats and validated compressed solution archives. The graph
dimensions are n=540486 and nnz=30491458. Like Amazon, its probability
rows must be uniform, beta must be zero, and beta/attraction errors must
meet 1e-12. Repulsion and Z retain the 1% checks. Numerical kernels,
compiler flags and executor implementations are unchanged.

The Python driver requires `--prediction`, strict profiling and leaf=4
before opening any coPapers input or starting a numerical executable.
`scripts/forecast_comparison.py` pins prediction CSV/metadata bytes to
pre-run commit `3cf3e2f415b65c919288c06e3659545caa9be3ce`, checks archived
calibration hashes and verifies that numerical sources still match.
The benchmark metadata records this provenance. The original prediction
files are never rewritten. An extra comparison CSV contains 120 rows
(seven phases plus total for 15 configurations), measured medians/ranges,
original and alternative predictions, and signed relative deviations.
Prediction deviations are observations, not correctness-test failures.

The p=4 comparison is printed after the thread-scaling table. Full results
are stored in a new `results/benchmarks/coPapersDBLP-...` directory.
Greek instructions: `STEP12_COPAPERS_GUIDE.md`. The one-repetition
technical check is separate under `build/copapers-smoke-step12`, and
starts only after verification of the pre-run forecast.

Verified November 28, 2026: `make test-comparison` passes 19 tests of
benchmark/profile validation, prediction generation, signed comparison
errors, missing/duplicate/nonfinite data and committed-forecast loading.
The one-repetition coPapers smoke run completes all 15 configurations,
135 timing rows, 15 metric rows, four checked solution archives and
120 prediction-comparison rows. All correctness checks pass. Maximum
reference repulsion error is about 0.587222% and Z error about 0.361684%.
Source fingerprints match the tested implementation; the recorded
pre-run forecast remains unchanged. Smoke timings are not the student's
final five-repetition measurements and must not replace them in the report.

The student's full five-repetition run on November 28, 2026 is stored in
`results/benchmarks/coPapersDBLP-20261128-014857-909459`. It contains 15
configurations, 675 timing rows, 75 metric rows, four complete compressed
solution arrays and 120 forecast comparisons. All numerical checks pass;
the maximum reference errors are 0.587222% for repulsion and 0.361684% for Z.

Four-worker total median times versus the original predictions are:

| Backend | Predicted seconds | Measured seconds | (Measured - predicted) / predicted |
| --- | ---: | ---: | ---: |
| Pthreads | 2.169545 | 0.969058 | -55.3% |
| OpenMP | 1.970850 | 0.901565 | -54.3% |
| OpenCilk | 2.016234 | 0.996156 | -50.6% |

The model overestimated total time by roughly a factor of two. In OpenMP
with four workers, probabilities take 248.699 ms versus 909.848 ms predicted,
and the Barnes-Hut walk takes 610.661 ms versus 1013.384 ms predicted.
Tree construction is closer: 19.674 ms measured versus 18.116 ms predicted
(+8.6%). These observations expose limitations of the mean-degree probability
proxy and the n-log-n walk-time model; they do not isolate a hardware or
cache explanation. The forecast is retained unchanged, including its errors.
Passing numerical validation does not mean the forecast was accurate.

OpenMP has the lowest observed total median at both four and eight workers:
0.901565 s and 0.705554 s, respectively, versus its 3.553289 s serial baseline
(3.94x and 5.04x). These are this experiment's observations, not universal
backend rankings; the eight-worker OpenMP and OpenCilk timing ranges overlap.

The personal private repository is https://github.com/lymbou/graph-t-sne,
created from the professor's template. The first code and results were
uploaded through GitHub's web interface. The local checkout is now aligned
with that history, and `main` tracks `origin/main`:

- `origin`: https://github.com/lymbou/graph-t-sne.git (the student's work)
- `upstream`: https://github.com/AUTh-CSAL/graph-t-sne.git (original template)

GitHub CLI is authenticated as `lymbou` and supplies Git's HTTPS login.
Commit identity is set for this repository only, using the GitHub profile
name and the account's GitHub noreply email address. The original template
commit remains available as the local branch `template-source-20261126`.

After making and testing a change, run these commands from this directory:

```sh
git status
git add .
git commit -m "Describe what changed"
git push
```

`git add` selects changes, `git commit` records a local version, and
`git push` uploads it. Neither saving a source file nor running `make`
automatically updates GitHub. The temporary `github-upload-step2` folder
outside this repository was a one-time snapshot and is no longer used.
Build outputs and Finder metadata are ignored; result CSV files and check
logs are intentionally tracked.

If changes are made on GitHub from another session, start with a clean
working tree and `git pull --ff-only` before editing locally. This
repository uses fast-forward-only pulls to avoid an accidental merge.

The user confirmed the
instructor's clarification: Homework 1 can run on the laptop; HPC/Aristotle
will be used starting with the next homework.

AI assistance so far: reading the assignment and examples, preparing this
local environment, writing installation checks, implementing sequential
probability construction and the first-step CLI, implementing sequential
attraction and its CLI, implementing the adaptive quadtree, Barnes-Hut
walk and gradient, and writing/running small-graph tests and reference
comparisons for the sequential implementation. AI also prepared Greek
learning notes. No real defect was exposed by the new step-3 tests; do not
invent a bug for the report. Performance benchmarking started later in step 7.
For step 4, AI refactored shared numerical loops, implemented the Pthreads
pool and parallel tree builder, and wrote the comparison driver, tests and
learning notes. A first compile caught a missing `<stddef.h>` include for
NULL in the attraction wrapper; it was added and tests rerun. This is a
build error, not a demonstrated numerical/concurrency bug case study.
For step 5, AI implemented the OpenMP executor, shared the CLI and test
fixtures across backends, configured the existing libomp toolchain, and
ran correctness/memory checks and the cross-backend CSV comparison. AI also
wrote the OpenMP learning notes. No numerical defect was found in these tests.
For step 6, AI implemented the OpenCilk task executor, separated task scratch
slots from physical worker counts, added build/run targets and tests, checked
all previous suites and the k49 CSV agreement, and wrote the Greek notes.
The compiler flagged old `grainsize = 1` syntax; it was updated to
`grainsize 1`. This was a syntax deprecation warning, not a numerical bug.
For step 7, AI added a repeated-measurement CLI, shared its correctness checks
with the existing CLI, and wrote the experiment driver, aggregation tests and
Greek guide. It verified all configurations in a short smoke experiment.
The student completed the five-repetition experiment, and AI helped interpret
the saved times and upload the data. Smoke timings remain separate.
For step 8, AI extended the driver to sweep leaf capacities, added diagnostic
metrics and quality filtering, wrote aggregation/validation tests, and prepared
the Greek guide. No numerical kernel was changed and no optimum was selected
from the smoke test. The student completed the five-repetition experiment;
AI reviewed the actual medians and ranges and recommended the common leaf=4
choice for the next experiment, with the uncertainty described above.
For step 9, AI reused the existing parallel direct kernel, implemented the
paired timing/validation driver, nested sampling, batching, summary and
crossover checks, and wrote tests and Greek learning notes. Technical smoke
results are kept separate from the student's five-repetition measurements.
The student ran the full experiment; AI explained its table and crossover
brackets, checked the saved raw data and summaries, and prepared the upload
of steps 8 and 9 together. No new numerical bug was found during these checks.
For step 10, AI generalized the measurement driver for Amazon, added strict
profiling and lossless solution archives, prepared cross-implementation
checks and learning notes, and kept coPapers excluded until predictions
are recorded. No numerical kernel was modified at this step.
The student completed the five-repetition profiles; AI explained the actual
tables, checked the complete saved data and prepared the GitHub upload.
For step 11, AI proposed explicit phase-cost heuristics, retained alternative
calibrations and their limitations, and implemented/tested prediction-only
artifact generation. No coPapers execution was used to tune these estimates.
The student generated the formal forecast; AI checked the saved artifact,
explained its estimates and limitations, and prepared its pre-run GitHub upload.
For step 12, AI enabled the coPapers profiler with a committed-forecast
check, reused the existing numerical implementation and solution checks,
and added comparison tables, tests and learning notes. Predictions were
not adjusted using coPapers observations.
AI also assisted with the GitHub upload preparation and local
Git connection; the student authenticated their own GitHub account. The
student is proceeding step by step to understand the code.

## Step 13: figures and analysis from completed measurements

`make step13` uses `scripts/plot_results.py` to produce ten PNG/PDF figures,
a Greek HTML overview and analysis, seven supporting CSV tables, and an
input/output SHA-256 manifest in a fresh `results/analysis/figures-...`
directory. No numerical executable, rebuild, new benchmark or Git upload
runs. `make plots-setup` creates an isolated ignored `.venv-plots` and
installs `requirements-plots.txt`; this environment is already prepared
on the student's laptop. Greek instructions: `STEP13_PLOTS_GUIDE.md`.

The fixed inputs are the matched leaf=4 step-10 k49/Amazon runs, step-12
coPapers run, step-8 leaf sweep, step-9 direct comparison and unchanged
step-11 forecast. The script rejects missing/duplicate configurations,
invalid raw timing or quality rows, different numerical source hashes,
and saved summaries that disagree with freshly recomputed summaries.
The forecast is still checked against its original pre-run commit.

Figures cover total runtime and serial-relative speedup, all seven phase
times against workers on each graph, mean phase shares, leaf capacity,
direct/Barnes-Hut crossover, forecast comparison and graph sizes (nodes
and undirected edges). Five-sample min/max bands are observations, not
confidence intervals. Phase shares use additive means rather than sums
of independent medians. Predictions and measurements are plotted as
points on logarithmic axes, not zero-baseline logarithmic bars.

The analysis distinguishes observations from untested explanations:
thread scheduling, memory access and unequal work are possible limits,
not isolated measurements of cache misses or bandwidth. It retains the
large coPapers forecast deviations. The real bug/fix example, final
four-page report and presentation remain separate outstanding work.
AI assisted with plotting/validation code and the explanatory notes;
the figures use the student's stored measurements without fabrication.

The student's generated set is
`results/analysis/figures-20261128-170100-768940`: ten PNG figures, ten
vector PDFs, seven CSV tables, the Greek overview/analysis and manifest.
The four plotting-data tests pass. Before upload, input/output hashes,
the plotting-script fingerprint, recomputed tables and analysis, and local
HTML links were verified against this set. The original measurements and
pre-run predictions remain unchanged.

For the four-page report, the proposed selection is the speedup figure,
phase shares plus a compact tree-construction panel, and a combined
leaf-capacity/direct-comparison figure. Compact tables will retain phase
times, forecast deviations and numerical errors. The remaining figures
stay available here as supporting evidence. These report composites have
not yet been laid out; the ten original figures are preserved in full.

## Step 14: controlled Pthreads queue experiment

The existing phase plots show a genuine performance problem: Pthreads
breadth-first tree construction slows down as worker count rises. In
`src/quadtree_parallel.c`, partitioning dispatches one cell per job
(`grain=1`). The original `src/pthread_pool.c` reserves each job under
one shared mutex. Many leaf-cell jobs do very little work, making this
fine-grained queue a concrete suspected source of overhead.

The experimental candidate `experiments/pthread_pool_batched.c` changes
only reservation batching: grain=1 dispatches reserve up to 32 original
jobs together, with batch=min(32,max(1,count/(8*workers))). Other grains
retain one job per reservation. Original callback ranges, arithmetic,
per-worker scratch slots, mutex protection, failure propagation and the
completion barrier are retained. Production `src/` files are unchanged,
so earlier baselines, immutable prediction provenance and plots remain
reproducible. Promotion of the candidate is deferred until the student's
full repeated comparison has been reviewed.

`make step14` runs `scripts/queue_benchmark.py`: three graphs, workers
1/4/8, five paired before/after runs per case. A single C executable links
both pools with renamed candidate symbols and identical compiler flags.
Each case has one serial oracle and one excluded warm-up per variant.
The order alternates within pairs; the first variant and case order are
seeded. Pools are persistent and the unused pool sleeps; there are no
simultaneously running benchmark jobs. Validation and output are outside
the same solver phase timers used previously. The new experiment keeps
all raw phase times, min/median/max, ratio of medians and median paired
ratios, range overlap, build/environment/source/data provenance and
before/after source snapshots in `results/queue-comparison/paired-...`.

Each solve validates beta, conditional/symmetric P, attraction, repulsion,
Z and gradient against its serial oracle, plus supplied-reference checks.
Every warm-up/measured candidate tree matches the baseline parallel tree
exactly in point order, inverse order, levels, cell geometry, children,
depths and centers. The expected queue-reservation counts are calculated
from actual tree levels and the policy, not measured lock-wait durations.
This intervention measures queue-policy effects; it cannot by itself
separate mutex waiting, scheduling and cache-locality contributions.

Verified November 28, 2026: existing numerical/tree/failure-recovery
fixtures pass with the candidate at 1/2/4/8 workers; dedicated atomic
coverage tests check exactly-once work, partial batches, original callback
sizes, scratch-slot exclusivity and completion after errors. Three Python
tests cover paired summaries, malformed/incomplete data and preserving
valid regressions rather than treating slower timing as failure.

A three-pair k49/p8 technical check and a one-pair all-nine-case smoke run
pass. The latter is stored only in ignored `build/queue-comparison-smoke`.
Its tree times improve at p4/p8, but total gains are smaller and the
coPapers p1 total regresses slightly in that single sample. No definitive
five-pair conclusion is drawn from this smoke test. These observations
are not substituted for the student's forthcoming formal measurements.
Greek explanation and command: `STEP14_QUEUE_GUIDE.md`.

AI assisted with identifying the per-cell queue hypothesis, the isolated
batching candidate, correctness tests and paired measurement driver.
No numerical bug was invented; this is an investigation of an observed
slow implementation with a tested candidate improvement.

The student's formal five-pair comparison is recorded in
`results/queue-comparison/paired-20261128-171852-866445`. All nine cases
complete with correctness PASS, giving 810 timing rows (seven phases,
their per-run total and solve-wall time for both variants). Source/data
hashes, before/after snapshots, individual-case raw files and recomputed
summaries were verified before upload.

| Graph | Workers | Tree before (ms) | Tree after (ms) | Before/after |
| --- | ---: | ---: | ---: | ---: |
| k49 | 4 | 2.830 | 1.636 | 1.73x |
| k49 | 8 | 4.551 | 2.523 | 1.80x |
| Amazon | 4 | 28.788 | 12.299 | 2.34x |
| Amazon | 8 | 46.140 | 16.163 | 2.85x |
| coPapers | 4 | 51.552 | 22.536 | 2.29x |
| coPapers | 8 | 97.615 | 30.202 | 3.23x |

Tree min/max ranges do not overlap in these six cases. At eight workers,
the observed median total-time reductions are 4.43% (k49), 8.23% (Amazon)
and 6.38% (coPapers). coPapers total times vary substantially and overlap:
before 1034.119--1719.953 ms, after 825.969--2510.842 ms. Its total-time
gain is therefore not presented as a stable guaranteed improvement.
Single-worker total medians remain similar, including small regressions
for k49 and Amazon. The full table retains every case and all variation.

This is the report's real slow-code example: an observed scaling problem,
the per-cell shared-queue hypothesis, an isolated batching change, exact
tree/numerical checks and controlled paired evidence. The improved code
is retained in `experiments/` alongside the original production baseline;
uploading this comparison does not silently replace the implementation
behind the previously published plots or forecasts.

## Four-page report (step 15)

The Greek PDF for Χριστόδουλος Λυμπουρίδης (AEM 9525) is
`output/pdf/graph-tsne-report-9525.pdf`. Its generators, exact displayed
tables, three compact figures and provenance manifests are included in
`report/` and `scripts/`. See `report/README.md` for editing and rebuilding.

`make report-setup` installs the PDF dependencies into the existing plotting
environment; `make step15` rebuilds the report using only recorded evidence.
No benchmarks or source-code changes are required. The delivered four pages
were rendered and visually checked, including Greek fonts, tables, figures
and page numbers. The numerical sources are validated during generation.
The report includes the original forecast, its measured error, the separate
queue improvement experiment, the power-source limitation and AI disclosure.
