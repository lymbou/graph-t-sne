CC = cc
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -Wpedantic
CPPFLAGS += -Istarter -Isrc
MATIO_CFLAGS := $(shell pkg-config --cflags matio 2>/dev/null)
MATIO_LIBS := $(shell pkg-config --libs matio 2>/dev/null || echo -lmatio)
THREADS ?= 4
PYTHON ?= python3
BENCH_REPEATS ?= 5
CORE_SOURCES = src/probabilities.c src/attraction.c src/quadtree.c src/quadtree_parallel.c src/repulsion.c src/solver.c
CORE_HEADERS = src/probabilities.h src/attraction.h src/quadtree.h src/repulsion.h src/solver.h src/work.h starter/data.h
CLI_SOURCES = src/parallel_cli.c src/direct_cli.c
CLI_HEADERS = src/parallel_cli.h src/direct_cli.h
ifeq ($(shell uname -s),Darwin)
OMP_PREFIX ?= $(shell brew --prefix libomp 2>/dev/null)
OMP_CFLAGS ?= -Xpreprocessor -fopenmp -isystem $(OMP_PREFIX)/include
OMP_LIBS ?= -L$(OMP_PREFIX)/lib -Wl,-rpath,$(OMP_PREFIX)/lib -lomp
OPENCILK_ROOT ?= ../toolchains/opencilk-3.0.0-arm64-apple-darwin24.3.0
CILK_RUN ?= xcrun
else
OMP_CFLAGS ?= -fopenmp
OMP_LIBS ?= -fopenmp
OPENCILK_ROOT ?= /opt/opencilk
CILK_RUN ?=
endif
CILK_CC ?= $(OPENCILK_ROOT)/bin/clang
CILK_FLAGS ?= -fopencilk

.PHONY: probabilities attraction repulsion pthreads openmp opencilk step1 step2 step3 step4 step5 step6 step7 step8 step9 step10 test test-openmp test-opencilk test-cilksan test-benchmark test-leaves test-direct test-graphs
probabilities: build/probabilities
attraction: build/attraction
repulsion: build/repulsion
pthreads: build/pthreads
openmp: build/openmp
opencilk: build/opencilk

build:
	mkdir -p build

build/probabilities: src/step1.c src/probabilities.c src/probabilities.h src/work.h starter/data.c starter/data.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(MATIO_CFLAGS) src/step1.c src/probabilities.c starter/data.c $(MATIO_LIBS) -lm -o $@

step1: build/probabilities
	mkdir -p results/step1
	./build/probabilities data/k49_norm_10NN results/step1/k49-beta.csv

build/attraction: src/step2.c src/attraction.c src/attraction.h src/probabilities.c src/probabilities.h src/work.h starter/data.c starter/data.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(MATIO_CFLAGS) src/step2.c src/attraction.c src/probabilities.c starter/data.c $(MATIO_LIBS) -lm -o $@

step2: build/attraction
	mkdir -p results/step2
	./build/attraction data/k49_norm_10NN results/step2/k49-attraction.csv

build/repulsion: src/step3.c src/quadtree.c src/quadtree.h src/repulsion.c src/repulsion.h src/attraction.c src/attraction.h src/probabilities.c src/probabilities.h src/work.h starter/data.c starter/data.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(MATIO_CFLAGS) src/step3.c src/quadtree.c src/repulsion.c src/attraction.c src/probabilities.c starter/data.c $(MATIO_LIBS) -lm -o $@

step3: build/repulsion
	mkdir -p results/step3
	./build/repulsion data/k49_norm_10NN results/step3/k49

build/pthreads: Makefile src/pthreads_main.c src/pthread_pool.c src/pthread_pool.h $(CLI_SOURCES) $(CLI_HEADERS) $(CORE_SOURCES) $(CORE_HEADERS) starter/data.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(MATIO_CFLAGS) -pthread src/pthreads_main.c src/pthread_pool.c $(CLI_SOURCES) $(CORE_SOURCES) starter/data.c $(MATIO_LIBS) -lm -o $@

step4: build/pthreads
	mkdir -p results/pthreads
	./build/pthreads data/k49_norm_10NN results/pthreads/k49-p$(THREADS) $(THREADS)

build/openmp: Makefile src/openmp_main.c src/openmp_executor.c src/openmp_executor.h $(CLI_SOURCES) $(CLI_HEADERS) $(CORE_SOURCES) $(CORE_HEADERS) starter/data.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(OMP_CFLAGS) $(MATIO_CFLAGS) src/openmp_main.c src/openmp_executor.c $(CLI_SOURCES) $(CORE_SOURCES) starter/data.c $(MATIO_LIBS) $(OMP_LIBS) -lm -o $@

step5: build/openmp
	mkdir -p results/openmp
	./build/openmp data/k49_norm_10NN results/openmp/k49-p$(THREADS) $(THREADS)

build/opencilk: Makefile src/opencilk_main.c src/opencilk_executor.c src/opencilk_executor.h $(CLI_SOURCES) $(CLI_HEADERS) $(CORE_SOURCES) $(CORE_HEADERS) starter/data.c | build
	$(CILK_RUN) "$(CILK_CC)" $(CPPFLAGS) $(CFLAGS) $(CILK_FLAGS) $(MATIO_CFLAGS) src/opencilk_main.c src/opencilk_executor.c $(CLI_SOURCES) $(CORE_SOURCES) starter/data.c $(MATIO_LIBS) -lm -o $@

step6: build/opencilk
	mkdir -p results/opencilk
	CILK_NWORKERS=$(THREADS) ./build/opencilk data/k49_norm_10NN results/opencilk/k49-p$(THREADS) $(THREADS)

# The driver rebuilds first, then measures cases sequentially, saving build logs.
step7:
	$(PYTHON) -B scripts/benchmark.py --repeats $(BENCH_REPEATS)

step8:
	$(PYTHON) -B scripts/benchmark.py --experiment leaves --workers $(THREADS) --repeats $(BENCH_REPEATS)

# Use the common capacity chosen after step 8; preserve historical defaults.
step9:
	$(PYTHON) -B scripts/direct_benchmark.py --workers $(THREADS) --repeats $(BENCH_REPEATS) --leaf 4

# Matched parameters for the two graphs available BEFORE the coPapers prediction.
step10:
	$(PYTHON) -B scripts/benchmark.py --graph k49_norm_10NN --leaf 4 --profile --save-forces --repeats $(BENCH_REPEATS)
	$(PYTHON) -B scripts/benchmark.py --graph com-Amazon --leaf 4 --profile --save-forces --repeats $(BENCH_REPEATS)

test-graphs: test-leaves
	$(PYTHON) -B tests/test_graph_results.py

.PHONY: step11 test-prediction
# Prediction only: does not read or execute coPapers.
step11:
	$(PYTHON) -B scripts/predict_copapers.py

test-prediction:
	$(PYTHON) -B tests/test_prediction.py

.PHONY: step12 test-comparison
step12:
	$(PYTHON) -B scripts/benchmark.py --graph coPapersDBLP --leaf 4 --profile --save-forces --repeats $(BENCH_REPEATS) --prediction results/predictions/coPapersDBLP-20261128-013802-180946

test-comparison: test-graphs test-prediction
	$(PYTHON) -B tests/test_forecast_comparison.py

.PHONY: step13 plots-setup test-plots
PLOT_PYTHON ?= .venv-plots/bin/python
plots-setup:
	$(PYTHON) -m venv .venv-plots
	.venv-plots/bin/python -m pip install -r requirements-plots.txt

# Read existing measurements only: no compiler or numerical executable runs.
step13:
	@test -x "$(PLOT_PYTHON)" || (echo 'Run make plots-setup first'; exit 1)
	$(PLOT_PYTHON) -B scripts/plot_results.py

test-plots:
	$(PYTHON) -B tests/test_plot_results.py

.PHONY: report-setup step15
REPORT_PYTHON ?= $(PLOT_PYTHON)
report-setup:
	@test -x "$(PLOT_PYTHON)" || $(MAKE) plots-setup
	$(PLOT_PYTHON) -m pip install -r requirements-report.txt

# Rebuild the report from recorded evidence; does not run solver benchmarks.
step15:
	@test -x "$(PLOT_PYTHON)" || (echo 'Run make plots-setup first'; exit 1)
	@"$(REPORT_PYTHON)" -c 'import reportlab, pypdf' 2>/dev/null || (echo 'Run make report-setup first'; exit 1)
	$(PLOT_PYTHON) -B scripts/report_figures.py
	"$(REPORT_PYTHON)" -B scripts/build_report.py

test-direct:
	$(PYTHON) -B tests/test_direct_analysis.py

test-benchmark:
	$(PYTHON) -B tests/test_benchmark.py

test-leaves: test-benchmark
	$(PYTHON) -B tests/test_leaf_analysis.py

build/test-probabilities: tests/test_probabilities.c src/probabilities.c src/probabilities.h src/work.h starter/data.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_probabilities.c src/probabilities.c -lm -o $@

build/test-attraction: tests/test_attraction.c src/attraction.c src/attraction.h src/probabilities.h src/work.h starter/data.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_attraction.c src/attraction.c -lm -o $@

build/test-repulsion: tests/test_repulsion.c src/quadtree.c src/quadtree.h src/repulsion.c src/repulsion.h src/attraction.c src/attraction.h src/probabilities.h src/work.h starter/data.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_repulsion.c src/quadtree.c src/repulsion.c src/attraction.c -lm -o $@

build/test-pthreads: tests/test_pthreads.c tests/parallel_checks.h src/pthread_pool.c src/pthread_pool.h $(CORE_SOURCES) $(CORE_HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -pthread tests/test_pthreads.c src/pthread_pool.c $(CORE_SOURCES) -lm -o $@

build/test-openmp: Makefile tests/test_openmp.c tests/parallel_checks.h src/openmp_executor.c src/openmp_executor.h $(CORE_SOURCES) $(CORE_HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(OMP_CFLAGS) tests/test_openmp.c src/openmp_executor.c $(CORE_SOURCES) $(OMP_LIBS) -lm -o $@

test-openmp: build/test-openmp
	./build/test-openmp
	OMP_THREAD_LIMIT=2 ./build/test-openmp --expect-thread-limit

build/test-opencilk: Makefile tests/test_opencilk.c tests/parallel_checks.h src/opencilk_executor.c src/opencilk_executor.h $(CORE_SOURCES) $(CORE_HEADERS) | build
	$(CILK_RUN) "$(CILK_CC)" $(CPPFLAGS) $(CFLAGS) $(CILK_FLAGS) tests/test_opencilk.c src/opencilk_executor.c $(CORE_SOURCES) -lm -o $@

test-opencilk: build/test-opencilk
	@for workers in 1 2 4 8; do CILK_NWORKERS=$$workers ./build/test-opencilk $$workers || exit 1; done
	CILK_NWORKERS=2 ./build/test-opencilk --expect-worker-mismatch

build/test-cilksan: Makefile tests/test_opencilk.c tests/parallel_checks.h src/opencilk_executor.c src/opencilk_executor.h $(CORE_SOURCES) $(CORE_HEADERS) | build
	$(CILK_RUN) "$(CILK_CC)" $(CPPFLAGS) -Og -g -std=c11 -Wall -Wextra -Wpedantic $(CILK_FLAGS) -fsanitize=cilk -D_FORTIFY_SOURCE=0 tests/test_opencilk.c src/opencilk_executor.c $(CORE_SOURCES) -lm -o $@

test-cilksan: build/test-cilksan
	CILK_NWORKERS=1 ./build/test-cilksan 1

test: build/test-probabilities build/test-attraction build/test-repulsion build/test-pthreads test-openmp test-opencilk
	./build/test-probabilities
	./build/test-attraction
	./build/test-repulsion
	./build/test-pthreads

.PHONY: step14 test-queue
build/pthread-pool-before.o: src/pthread_pool.c src/pthread_pool.h src/work.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -pthread -c src/pthread_pool.c -o $@

build/pthread-pool-after.o: experiments/pthread_pool_batched.c experiments/pthread_batch_policy.h src/pthread_pool.h src/work.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -pthread -Dpthread_pool_create=pthread_pool_create_batched -Dpthread_pool_destroy=pthread_pool_destroy_batched -c experiments/pthread_pool_batched.c -o $@

build/queue-benchmark: Makefile experiments/queue_benchmark.c experiments/pthread_batch_policy.h build/pthread-pool-before.o build/pthread-pool-after.o $(CORE_SOURCES) $(CORE_HEADERS) starter/data.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(MATIO_CFLAGS) -Iexperiments -pthread experiments/queue_benchmark.c build/pthread-pool-before.o build/pthread-pool-after.o $(CORE_SOURCES) starter/data.c $(MATIO_LIBS) -lm -o $@

build/test-pthreads-batched: tests/test_pthreads.c tests/parallel_checks.h experiments/pthread_pool_batched.c experiments/pthread_batch_policy.h $(CORE_SOURCES) $(CORE_HEADERS) src/pthread_pool.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -Iexperiments -pthread tests/test_pthreads.c experiments/pthread_pool_batched.c $(CORE_SOURCES) -lm -o $@

step14:
	$(PYTHON) -B scripts/queue_benchmark.py --repeats $(BENCH_REPEATS)

test-queue: build/test-pthreads-batched build/test-queue
	./build/test-pthreads-batched
	./build/test-queue
	$(PYTHON) -B tests/test_queue_analysis.py

build/test-queue: tests/test_queue.c experiments/pthread_pool_batched.c experiments/pthread_batch_policy.h src/pthread_pool.h src/work.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -Iexperiments -pthread tests/test_queue.c experiments/pthread_pool_batched.c -o $@
