# Four-page report

Author: Χριστόδουλος Λυμπουρίδης, ΑΕΜ 9525. Language: Greek.

The report is `../output/pdf/graph-tsne-report-9525.pdf`.

1. Method, data structures, parallel work distribution, correctness and machine.
2. Scaling on all three graphs, phase timings and interpretation.
3. Leaf capacity, direct/Barnes-Hut crossover and the original coPapers forecast.
4. The Pthreads queue problem, paired before/after experiment, conclusions and AI disclosure.

## Rebuild

From the repository root, install the document dependencies once:

```sh
make report-setup
```

Then rebuild the figures and report:

```sh
make step15
```

The setup uses the existing `.venv-plots`, creating it through `make plots-setup`
if needed. The report uses ReportLab and pypdf; its Greek fonts are the STIX General
TrueType files bundled with Matplotlib in that environment. Another Python
with ReportLab/pypdf installed may be supplied as `REPORT_PYTHON=/path/to/python`.
The delivered PDF was generated with the bundled Codex Python runtime using
this override. Reading the PDF requires no setup.

The layout uses a traditional serif typeface, black headings and horizontal
table rules. Charts retain the original blue/orange/green backend colors,
with distinct markers and line styles; phase shares use blue/cyan/gray.
The author's name and AEM appear on the first page only; subsequent
pages contain just the page number, without a running name header.

`scripts/build_report.py` contains the prose and table layout;
`scripts/report_figures.py` makes the three compact figures. The generated
`report-text.txt` is a text export with layout markup, not the authoritative
editable source. Edit the Python source and rebuild to change the PDF.

## Evidence and checks

The build reads the existing five-repeat experiments only. It does not run
new numerical experiments, change the historical forecast or replace the
original implementation. `plot_results.load_data()` verifies the original
timings, summaries and forecast provenance. The queue comparison is checked
against its paired raw timings. Figures and their inputs are hash-checked
before PDF generation. The PDF build checks exactly four pages and the
student's identity. After layout changes, render and inspect all four pages:

```sh
mkdir -p tmp/pdfs/report
pdftoppm -scale-to 1500 -png output/pdf/graph-tsne-report-9525.pdf tmp/pdfs/report/page
```

The initial scaling/forecast tables use the original code. The queue-fix table
uses the separate paired comparison and clearly labels its different sample.
Power-source differences and the noisy coPapers total-time improvement are
reported explicitly.

`report-manifest.json` records the baseline source commit, the exact input,
generator, table and figure-manifest hashes, and the delivered PDF hash.
`figure-manifest.json` lists every chart input and image hash. `tables/`
contains the exact displayed tables; full precision data and all repetitions
remain under `results/`. PDF metadata may change on regeneration, so byte-level
identity across builds is not required.

Before upload on November 28, 2026, the existing numerical, parallel,
queue, analysis and prediction test suites were run again. The report
was rebuilt and its stored-data hashes and saved numerical solutions
were checked. Results and the complete test output are in `validation.txt`.
These checks cover the supplied data and tested cases, not a proof for
every possible graph or execution schedule.
