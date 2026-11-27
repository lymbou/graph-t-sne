# coPapers forecast, before execution

Settings: same machine/compiler flags as the input experiments; leaf=4,
theta=0.5; separate estimates for each backend and worker count. Reading,
validation and file output are excluded, as in the measured phase times.

Primary rule: T(coPapers, phase) = T(Amazon, phase) * cost(coPapers)/cost(Amazon).
Amazon is the primary anchor because it is closer in size and, like coPapers,
has unit edge weights. Each estimate uses the same backend/mode/worker count;
we do not assume perfect thread scaling.

- Probabilities: nnz * log2(1 + mean_degree), mean_degree=nnz/n. Uniform
  rows skip bisection, but symmetrization binary-searches each reverse edge.
  Mean degree is a heuristic proxy for that search cost; it does not capture
  degree skew or the actual edge-weighted distribution. The alternative is
  simple nnz scaling from Amazon. k49's weighted probability timings cannot
  calibrate this uniform-row phase directly.
- Attraction: nnz, assuming similar cost per sparse entry.
- Tree construction and Barnes-Hut walk: n*log2(n), assuming broadly similar
  spatial distributions and effective depth. This is not a worst-case bound.
- Centers of mass: n, assuming the number of tree cells grows with n at the
  fixed capacity. Normalization and gradient: n, reflecting their array loops.

For every phase except probabilities, an alternative estimate uses k49 with
the same cost model. calibration.csv also tests that model from k49 to the
already-measured Amazon. A ratio far from 1 warns that size alone does not
explain the data. These diagnostics are retained, not tuned against coPapers.

The sensitivity low/high values span the two model anchors/scenarios and
the observed source min/max times. They are NOT confidence intervals,
guarantees or formal error bounds; actual coPapers times can lie outside them.
Totals are sums of phase predictions, not measured medians. Differences in
cache/memory behavior, degree skew (coPapers max degree 3299 vs Amazon 549),
load balance, point geometry, duplicate coordinates and synchronization can
invalidate simple scaling. No claim that these factors were measured is made.

predictions.csv is the pre-run forecast to retain unchanged. Later measured
times and prediction errors should go into a separate comparison file. The
script reads only the two recorded source experiments and published graph
dimensions; it never opens coPapers files or runs an algorithm on coPapers.
