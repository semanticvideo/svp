# svp-bench

Compares two SVP installs by building the same clips with each, then reports
whether each build stage got faster or slower and whether the packages still
match. It is a developer tool: normal `svp-builder` use never needs it or
Python.

## Run it

Install the reference code and the changed code into separate prefixes
(`cmake --install <build-dir> --prefix <prefix>`), then:

```sh
python3 -B tools/svp-bench/svp-bench.py \
  --baseline <reference-prefix> --candidate <changed-prefix> \
  --clip <video> [--clip <video> ...] --out <new-directory>
```

Arguments after `--` are passed to every `svp-builder build`:

- `-- --stop-after foundation-color` times only the stages up to that point,
  for a faster loop on early-stage work. Partial builds skip validation and
  package comparison.
- `-- --distributed` builds across this Mac's paired workers. Peak memory
  and CPU time cover this Mac only; worker Macs' time is reported separately
  as busy time.
- `-- --output-format svpi` builds sidecars instead of full packages, and
  `embedded-svpi` writes into a copy of each clip under the clip's own suffix.

Only one benchmark or build should run on a Mac at a time: a second one
changes the timings of both.

## What it does

1. For each clip, runs one unmeasured warm-up build per install (`--warmups`),
   so first-build cache filling does not count.
2. Runs the measured builds in ABBA order (baseline, candidate, candidate,
   baseline, ...), so a slow drift of the machine during the session lands on
   both installs equally.
3. Reads each build's run report (`--run-report`) for per-stage wall time,
   this Mac's peak memory and CPU time, and worker Macs' busy time.
4. Validates every measured package in strict mode.
5. Compares packages with `svp-validator validate --equivalent
   --ignore-build-metadata`: the candidate against the baseline, and the
   baseline against its own repeat.

## How to read the summary

`summary.md` and `summary.json` are written to the output directory.

- A stage is **faster** or **slower** only when every run of one install
  beats every run of the other, and identical code would split that cleanly
  less than 5% of the time. The default of four measured builds per install
  is the fewest at which that is possible; with fewer, a clean split reads
  **too few repeats to decide**. Anything else is **within noise**.
- Each row is judged on its own, so with many stages an occasional row can
  split by chance. The total and the stage the change touches are the rows to
  trust.
- **Noise** is the widest spread between one install's repeats; it shows how
  much the same code varies on this machine.
- **Output unchanged** means the candidate differs from the baseline in
  exactly the entries and rules the baseline differs from its own repeat.
  Repeat builds are not always byte-identical because the index and manifest
  record build details. **Output unknown** means a package comparison did not
  run; its detail line says why.

## Tests

```sh
python3 -B -m unittest discover -s tools/svp-bench/tests
```
