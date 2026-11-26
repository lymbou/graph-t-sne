CC = cc
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -Wpedantic
CPPFLAGS += -Istarter -Isrc
MATIO_CFLAGS := $(shell pkg-config --cflags matio 2>/dev/null)
MATIO_LIBS := $(shell pkg-config --libs matio 2>/dev/null || echo -lmatio)
THREADS ?= 4
CORE_SOURCES = src/probabilities.c src/attraction.c src/quadtree.c src/quadtree_parallel.c src/repulsion.c src/solver.c
CORE_HEADERS = src/probabilities.h src/attraction.h src/quadtree.h src/repulsion.h src/solver.h src/work.h starter/data.h

.PHONY: probabilities attraction repulsion pthreads step1 step2 step3 step4 test
probabilities: build/probabilities
attraction: build/attraction
repulsion: build/repulsion
pthreads: build/pthreads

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

build/pthreads: src/pthreads_main.c src/pthread_pool.c src/pthread_pool.h $(CORE_SOURCES) $(CORE_HEADERS) starter/data.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(MATIO_CFLAGS) -pthread src/pthreads_main.c src/pthread_pool.c $(CORE_SOURCES) starter/data.c $(MATIO_LIBS) -lm -o $@

step4: build/pthreads
	mkdir -p results/pthreads
	./build/pthreads data/k49_norm_10NN results/pthreads/k49-p$(THREADS) $(THREADS)

build/test-probabilities: tests/test_probabilities.c src/probabilities.c src/probabilities.h src/work.h starter/data.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_probabilities.c src/probabilities.c -lm -o $@

build/test-attraction: tests/test_attraction.c src/attraction.c src/attraction.h src/probabilities.h src/work.h starter/data.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_attraction.c src/attraction.c -lm -o $@

build/test-repulsion: tests/test_repulsion.c src/quadtree.c src/quadtree.h src/repulsion.c src/repulsion.h src/attraction.c src/attraction.h src/probabilities.h src/work.h starter/data.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_repulsion.c src/quadtree.c src/repulsion.c src/attraction.c -lm -o $@

build/test-pthreads: tests/test_pthreads.c src/pthread_pool.c src/pthread_pool.h $(CORE_SOURCES) $(CORE_HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -pthread tests/test_pthreads.c src/pthread_pool.c $(CORE_SOURCES) -lm -o $@

test: build/test-probabilities build/test-attraction build/test-repulsion build/test-pthreads
	./build/test-probabilities
	./build/test-attraction
	./build/test-repulsion
	./build/test-pthreads
