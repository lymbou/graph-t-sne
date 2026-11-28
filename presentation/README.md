# Five-slide presentation

- [PowerPoint with speaker notes](../output/presentation/graph-tsne-presentation-9525.pptx)
- [PDF of the five slides](../output/pdf/graph-tsne-presentation-9525.pdf)
- [Four-page report](../output/pdf/graph-tsne-report-9525.pdf)
- [Greek rehearsal script and background for questions](rehearsal.txt)

The presentation targets 3 minutes 40 seconds. Time a rehearsal before class.
Only the rehearsal paragraphs count toward this target; the extra explanations
and sources in the speaker notes are for questions.

| Slide | Topic | Target |
| --- | --- | --- |
| 1 | Task and implementations | 25 seconds |
| 2 | Attraction, repulsion and parallel work | 55 seconds |
| 3 | Scaling on the three graphs | 50 seconds |
| 4 | Prediction versus coPapers measurements | 45 seconds |
| 5 | Pthreads tree-construction improvement | 45 seconds |

The original scaling measurements and the later paired queue experiment are
separate. The last slide reports the tree-construction improvement, not a
3.23x improvement in the entire program. Power-source differences and the
uncertainty in total-time improvement remain visible.

`notes.json` contains the scripts, background explanations and source links.
`data.json` contains the exact numbers used in the charts. `deck-snapshot.json`
is the complete saved presentation model, including the cover and all notes.
`deck.mjs` records the authoring callback for the four content slides following
the cover. `artifact.json` records the saved model and delivered-file hashes.
The PowerPoint is the portable editable version; the PDF shows the slides only.

The deck was exported from the saved presentation, checked for five slides,
native charts and complete notes, and rendered for visual review. No numerical
experiments were rerun or changed for this export.
