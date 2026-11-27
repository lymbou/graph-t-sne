# Source versions used for this leaf sweep

The leaf sweep was measured before step 9 added the direct-comparison CLI.
Both experiments were first committed together. Only `Makefile` and
`src/parallel_cli.c` from the leaf sweep's source manifest had changed by
that time. This directory preserves their exact measured contents.

These copies were reconstructed by reversing the later step-9 additions.
Their SHA256 digests were checked against the original `source_sha256`
entries in `../metadata.json`; both match exactly. All other files listed
in that manifest match the repository versions in the commit that first
adds this experiment. No original measurement or metadata was rewritten.

To recover the measured leaf-sweep sources, check out that commit in a
separate checkout and overlay these two files at the repository root,
preserving `src/parallel_cli.c`'s relative path. Verify all files using the
original source manifest. Use the dataset and compiler/environment recorded
in the metadata and build log. Hardware timing variation is still expected.
