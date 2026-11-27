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
on k49. All four versions now exist; the larger graphs, repeated performance
measurements, analysis and final deliverables are still pending.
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
No coPapersDBLP algorithm run has been made.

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

Keep separate timings for probability construction, attraction, quadtree
construction, centers of mass, and the Barnes-Hut walk. Record predictions
for coPapersDBLP before benchmarking its algorithm phases. Record genuine
bugs and AI assistance as the work progresses.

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
invent a bug for the report. Performance benchmarking has not started.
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
The student's five-repetition experiment and interpretation are the next step;
the smoke timings must not be presented as that experiment.
AI also assisted with the GitHub upload preparation and local
Git connection; the student authenticated their own GitHub account. The
student is proceeding step by step to understand the code.
