CC = cc
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -Wpedantic
CPPFLAGS += -Istarter -Isrc
MATIO_CFLAGS := $(shell pkg-config --cflags matio 2>/dev/null)
MATIO_LIBS := $(shell pkg-config --libs matio 2>/dev/null || echo -lmatio)

.PHONY: probabilities attraction step1 step2 test
probabilities: build/probabilities
attraction: build/attraction

build:
	mkdir -p build

build/probabilities: src/step1.c src/probabilities.c src/probabilities.h starter/data.c starter/data.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(MATIO_CFLAGS) src/step1.c src/probabilities.c starter/data.c $(MATIO_LIBS) -lm -o $@

step1: build/probabilities
	mkdir -p results/step1
	./build/probabilities data/k49_norm_10NN results/step1/k49-beta.csv

build/attraction: src/step2.c src/attraction.c src/attraction.h src/probabilities.c src/probabilities.h starter/data.c starter/data.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(MATIO_CFLAGS) src/step2.c src/attraction.c src/probabilities.c starter/data.c $(MATIO_LIBS) -lm -o $@

step2: build/attraction
	mkdir -p results/step2
	./build/attraction data/k49_norm_10NN results/step2/k49-attraction.csv

build/test-probabilities: tests/test_probabilities.c src/probabilities.c src/probabilities.h starter/data.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_probabilities.c src/probabilities.c -lm -o $@

build/test-attraction: tests/test_attraction.c src/attraction.c src/attraction.h src/probabilities.h starter/data.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_attraction.c src/attraction.c -lm -o $@

test: build/test-probabilities build/test-attraction
	./build/test-probabilities
	./build/test-attraction
