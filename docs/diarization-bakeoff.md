# Diarization Bake-Off Notes

This document tracks diarization attribution experiments against fixed reference
outputs. The goal is to compare implementation candidates without changing the
scoring target or silently tuning behavior to a single sample.

## Current Method: Speakers by Their Own Voice

Its id, `per_piece_clean_voice_relative_match_v1`, is in the build identity that
`--resume` compares and in the `reconciliation_method` that `svp diarize`
prints. No file of a package holds it. The constants, their reasons, and their
measured margins are in
`packages/svp-audio/src/sherpa_diarization/speaker_grouping.hpp`.

Diarization feeds sherpa-onnx 5 s at a time, and every call numbers its
speakers from scratch. The earlier method carried those numbers from one piece
to the next, which joined different people whenever the pauses between them were
short, and then repaired the leftovers with a chain of special rules. The
current method ignores the numbers:

1. Every speaker in every 5 s piece is its own observation. Its voice is
   measured only where nobody else in the piece talks.
2. Observations with 1.5 s of clean speech may start a speaker. When none has
   that much, every observation with a voice may.
3. These are joined by voice, best match first. Two groups join
   only when their match is at least 0.55 of how well each already matches
   itself, so the group that matches itself more decides, and at least 0.25.
   Two that talk at the same time are never the same speaker. Sharing a piece
   is not a reason to keep two apart.
4. A group with 3 s of clean speech in total is a speaker. When none has that
   much, the one with the most speech is the only speaker.
5. Every other observation goes to the closest speaker by voice, its own or
   else what is heard of it under somebody else, so no word is lost. Overlap
   does not keep these apart: one can get the speaker it talks over. With
   neither voice it goes to the speaker closest in time, and to one it talks
   over only when it talks over all of them. When nobody is ever heard alone,
   everything is one speaker.

Nothing else tells speakers apart, so diarization does not run without a
working voice extractor. When the extractor is missing, does not load, or gives
no voice for enough speech, while measuring a piece or later while comparing the
words, the build stops, or with `--allow-fallback-diarization` uses its marked
one-speaker fallback. Too little speech to measure is not a failure.

It replaces the label carry, the largest-gap stitch, the fragmented-secondary
and 95% dominant-speaker collapses, and the spectral fallback. The result does
not depend on the model's numbering, on which Mac ran a window, or on the order
windows finish.

Word-level refinement then checks short phrases, and words near a change of
speaker, against each speaker's voice. When a phrase's voice cannot separate
two speakers by the existing phrase margin (`kUtteranceEmbeddingMinMargin`),
each of its words keeps the speaker of the segment it lies in. A single word is
less of the same sound, so its own voice no longer overrides that, and no later
step moves the word: the sequence decoder leaves it alone, a run of one or two
words holding one is not folded into the speaker around it, and a segment's
speaker is not pulled forward over one that is somebody else's.

Microphone mode keeps every microphone its own speaker, and compares voices
between microphones only to recognize words that are bleed from another one. It
takes those voices from the same grouping, so its bleed removal changed
slightly: on two recordings with three live microphones, 4 of about 700 words
differ, two repeats newly removed and two newly kept. On three short ones
nothing changed. `--force-single-speaker` and the one-speaker fallback run no
diarization and are not affected.

### Scores

Both columns use the same transcripts, so only the speakers differ. Words are
those whose real speaker is known. The rule was designed on the first eleven
recordings. The largest share, 0.55, was settled after the 13 min interview, so
that one is not blind either.

| Recording | Real | Earlier method | Current method |
| --- | ---: | ---: | ---: |
| Stage panel, 157 s | 4 | 1, 40% | 4, 449/451 (99.6%) |
| Four people at an inn, 108 s | 4 | 3, 39% | 4, 279/289 (96.5%) |
| Two people outdoors, 90 s | 2 | 3, 48% | 2, 300/301 (99.7%) |
| House walk, 90 s | 2 | 5, 56% | 2, 240/244 (98.4%) |
| Video-call interview, 90 s | 2 | 4, 58% | 2, 301/302 (99.7%) |
| Phone call, 90 s | 2 | 5, 75% | 2, 309/310 (99.7%) |
| Presenter, 60 s | 1 | 1, 100% | 1, 185/185 (100%) |
| Presenter and a second voice, 90 s | 2 | 5, 95% | 2, 306/309 (99.0%) |
| Presenter, 100 s | 1 | 1, 100% | 1, 325/325 (100%) |
| Interview, 10 min | 2 | 5, 91% | 2, 2128/2143 (99.3%) |
| Presenter with two microphones, 17 min | 1 | 4, 58% | 1, 3242/3242 (100%) |
| Presenter in a car, 53 s | 1 | 1, 100% | 1, 194/194 (100%) |
| Presenter outdoors, 90 s | 1 | 1, 100% | 1, 292/292 (100%) |
| Interview, 20 min | 2 | 7, 63% | 2, 3704/3731 (99.3%) |
| Interview, 13 min | 2 | 1, 97% | 2, 2472/2481 (99.6%) |
| All words | | 73.4% | 14726/14799 (99.5%) |

The house walk has two voices: its narrator is the host.
The fixtures in `fixtures/audio/sherpa-diarization` keep their expected counts.
In the four with known turns, every word inside a turn goes to the right
person, the similar-timbre one included.

Three more recordings were run once, with the rule frozen and the expected
speakers written down first. These are the results of that run, before the rule
for phrases whose voice cannot separate two speakers was added; adding it
changed no word of the webinars. For the webinars, the real speaker of each word is
the call service's own record of who was talking:

| Recording | Real | Current method |
| --- | ---: | ---: |
| Webinar questions, 336 s | 6 | 6, 874/916 (95.4%) |
| Webinar questions, 326 s | 6 | 6, 910/931 (97.7%) |
| Outdoor interview, 180 s | 2 | 2, words not scored |

### Cost

CPU time of the whole audio stage, measured on a busy machine:

| Recording | Earlier method | Current method |
| --- | ---: | ---: |
| Video-call interview, 90 s | 45.3 s | 45.8 s |
| Interview, 10 min | 328 s | 319 s |

Grouping alone, on made-up voices at 900 observations an hour, takes 0.07 s for
1 hour, 0.7 s for 3 hours and 9 s for 10 hours, and at most 15 MB on top of the
observations.

### Margins

Measured on 19 recordings, the fifteen above and four of the sherpa fixtures:

| Constant | Value | What was seen |
| --- | --- | --- |
| Share of own match | 0.55 | One person's joins reached 0.61 or more, two people's 0.52 or less. 0.525 to 0.60 gets every count right; 0.50 joins two people on one recording, 0.625 splits people on two. |
| Lowest match | 0.25 | 0.20 to 0.30 change no count; 0.35 splits one person. |
| Speech to start a speaker | 1.5 s | With 2.4 to 4 s one threshold tells same from different 97% of the time, with 0.9 to 1.5 s 86 to 88%. |
| Speech to be a speaker | 3 s | Groups that were no person held at most 2.1 s; the quietest real speaker held 3.9 s. |

What can still go wrong:

- Two very alike voices can join, and one person on two very different
  microphones can split. The measured gap is 0.52 to 0.61.
- Somebody with less than 3 s of clean speech is folded into the closest voice.
- Another voice model needs these numbers measured again.

## The First Bake-Off

The sections below record the bake-off that came before the current method. Its
scores and implementation notes describe the code of that time; the targets and
constraints still hold. Of its recordings, only the similar-timbre fixture has
been scored with the current method.

## Scoring Targets

The bake-off target is 100% word-level speaker attribution where a reference is
available. The minimum acceptable target for the two-speaker real sample is 95%.

Required count expectations:

| Sample | Expected speakers | Notes |
| --- | ---: | --- |
| intro.mp4 | 1 | Must remain stable. |
| MONIQUE.mp4 | 2 | Premiere CSV is the current attribution reference. |
| test-30.mp4 | 1 | Must remain stable. |
| new-gator.mp4 | 20 accepted | Roughly 17 true speakers; current 20 is acceptable. |
| Existing fixtures | Existing expected counts | Must remain stable. |

## Current Scope

The current bake-off scope is to improve speaker attribution while preserving
the product shape of a quiet local background builder.

Required behavior:

- Preserve the current good speaker-count behavior.
- Improve the two-speaker real sample attribution to at least 95% against the
  Premiere CSV reference, ideally closer to 100%.
- Keep the similar-timbre two-speaker fixture at 100% word-level attribution
  against its Premiere reference.
- Keep all named sample counts and existing fixture expectations stable.
- Do not use the rejected model-swap contestants as the production path.
- Do not run a hidden second speaker-embedding/refinement phase after the
  diarization progress has completed.
- Any speaker attribution refinement that is part of diarization must happen
  before the existing diarization stage is marked complete. The progress UI
  does not need a redesign; the existing 0-100% stage must simply account for
  all diarization work.
- Do not add a surprise fallback path. If refinement cannot run, produce honest
  segment-overlap assignments and record the limitation rather than doing
  unaccounted work later.
- Keep normal `svp build` local-only, cross-platform viable, and free of a
  Python runtime requirement.
- Keep concerns separated; avoid adding more responsibility to already-large
  files when a separate decoder/refinement owner is clearer.

Memory acceptance framing:

- There is no hard 2 GB cap.
- Lower and predictable memory is strongly preferred because the product should
  run quietly in the background.
- A higher footprint is acceptable only when it buys meaningful quality and does
  not create avoidable late-stage spikes.
- Paths around a few GB are directionally acceptable if quality is strong.
- Paths around 7-9 GB for equal or worse quality are not acceptable.
- Avoid duplicate model/extractor passes and avoid rereading the full audio for
  hidden late speaker refinement.

## Reference Inputs

| Reference | Path | Purpose |
| --- | --- | --- |
| Two-speaker real sample reference | `/Users/domesposito/Projects/samples/Premiere Info/Monique/MONIQUE.csv` | Premiere Pro diarization reference for word attribution scoring. |
| Similar-timbre fixture reference | `/Users/domesposito/Projects/samples/Premiere Info/Monique/speakers.csv` | Premiere Pro reference for the similar-timbre two-speaker fixture. |
| Similar-timbre fixture source | `/Users/domesposito/Projects/svp/fixtures/audio/sherpa-diarization/similar-timbre-two-speaker.wav` | Full audio/ASR/diarization path fixture source. |
| Gator diagnostic audio | `/Users/domesposito/Projects/svp/build/diagnostics/gator-analysis-mono-16k.wav` | Existing extracted diagnostic audio for long gator sample. |

## First Bake-Off Baseline

Branch at baseline recording time:

```text
codex/fix-two-speaker-diarization
```

Implementation summary at that time:

- Collapsed a dominant speaker plus fragmented secondary tracks into two
  speakers using a general reconciliation policy, since replaced.
- Added sustained non-dominant utterance expansion in transcript writing.
- Added local voice fingerprint refinement using diarization embeddings and
  bounded final speaker IDs.

Attribution scores measured then:

| Case | Score | Detail |
| --- | ---: | --- |
| Two-speaker real sample | 94.2925% | 1586 correct, 96 wrong, 1 unmapped/no match. |
| Similar-timbre two-speaker fixture | 100% | 52/52 words matched expected attribution. |

Two-speaker real sample confusion summary:

| Reference speaker | Output speaker | Count |
| --- | --- | ---: |
| Speaker 1 | Speaker 1 | 1148 |
| Speaker 1 | Speaker 2 | 58 |
| Speaker 2 | Speaker 2 | 438 |
| Speaker 2 | Speaker 1 | 38 |

Derived recall/precision:

| Metric | Value |
| --- | ---: |
| Speaker 1 recall | 95.19% |
| Speaker 2 recall | 92.02% |
| Speaker 2 precision | 88.31% |

## Bake-Off Candidates

| Candidate | Purpose | Production constraints |
| --- | --- | --- |
| Current embeddings plus sequence decoder | Tests whether decision logic is the main remaining problem. | Must stay local and avoid sample-specific thresholds. |
| 3D-Speaker / CAM++ ONNX fingerprinting | Tests a stronger local speaker embedding path with a clean Apache-2.0-oriented story. | Must be packageable as an SVP model bundle with exact license, notice, revision, and hashes. |
| WeSpeaker ONNX fingerprinting | Tests an alternate ONNX speaker embedding path. | Exact model-weight license and attribution requirements must be recorded before production use. |

## Contestant Results

The first model-swap contestants were tested without production code changes by
using diagnostic model-cache roots that keep the existing sherpa segmentation
model and place each candidate speaker embedding model at the filename expected
by the current implementation.

| Contestant | Model cache entry | MONIQUE speaker count | MONIQUE attribution | Result |
| --- | --- | ---: | ---: | --- |
| Current baseline | `/Users/domesposito/Projects/svp-model-cache/model_sherpa_onnx_diarization` | 2 | 94.2925% | Baseline to beat. |
| 3D-Speaker CAM++ VoxCeleb | `/Users/domesposito/Projects/svp-model-cache/model_3dspeaker_campplus_sv_en_voxceleb_16k` | 8 | 71.7004% best-effort majority map | Fails count gate and attribution. |
| 3D-Speaker ERes2NetV2 zh-cn common | `/Users/domesposito/Projects/svp-model-cache/model_3dspeaker_eres2netv2_sv_zh_cn_16k_common` | 5 | 94.2331% best-effort majority map | Fails count gate and is slightly worse than baseline. |
| WeSpeaker CAM++ VoxCeleb | `/Users/domesposito/Projects/svp-model-cache/model_wespeaker_campp_sv_en_voxceleb_16k` | 5 | 71.7004% best-effort majority map | Fails count gate and attribution. |

Diagnostic output roots:

| Contestant | Output root |
| --- | --- |
| 3D-Speaker CAM++ VoxCeleb | `/Users/domesposito/Projects/svp/build/diagnostics/diarization-bakeoff/campplus-monique` |
| 3D-Speaker ERes2NetV2 zh-cn common | `/Users/domesposito/Projects/svp/build/diagnostics/diarization-bakeoff/eres2netv2-monique` |
| WeSpeaker CAM++ VoxCeleb | `/Users/domesposito/Projects/svp/build/diagnostics/diarization-bakeoff/wespeaker-campp-monique` |

Initial conclusion: direct embedding model swaps do not beat the current
baseline under the existing reconciliation and word-refinement logic. The next
contestant should be a decoder/assignment change over the current embedding
path, not another blind model swap.

Observed memory notes from manual Activity Monitor/watch during the initial
model-swap runs:

| Contestant | Observed peak footprint | Note |
| --- | ---: | --- |
| Current baseline | Within desired current range | Baseline branch behavior remains the memory target. |
| 3D-Speaker CAM++ VoxCeleb | Roughly 4-5 GB | Higher than desired and did not beat baseline quality. |
| 3D-Speaker ERes2NetV2 zh-cn common | Roughly 8-9 GB | Too high for the target environment and did not beat baseline quality. |
| WeSpeaker CAM++ VoxCeleb | Roughly 3 GB | Lower than the 3D-Speaker swaps but still failed count and attribution gates. |

These memory observations were not captured by automated diagnostics. If a
future contestant looks promising on quality, rerun it with memory diagnostics
enabled before considering it production-worthy.

## First Bake-Off Checkpoint: Segment-Lock Plus One-Speaker Gap Fix

Recorded on branch:

```text
codex/fix-two-speaker-diarization
```

Implementation shape at this checkpoint:

- Keeps selective word-local fingerprinting for unstable words and boundaries.
- Aggregates clear segment overlap by speaker before using it as a lock.
- Locks strong direct segment evidence in 3+ speaker media so later
  fingerprint/decoder smoothing cannot collapse distinct speakers when the
  diarization segments are already decisive.
- Treats real one-speaker diarization as one speaker even when ASR words fall
  outside segment coverage, instead of creating `speaker_unknown` as a second
  transcript speaker.

Measured results at that checkpoint:

| Case | Expected | Current result | Quality / count | Memory measured |
| --- | ---: | ---: | --- | ---: |
| Real ASR fixture: one speaker | 1 | Pass | Real ASR + diarization attribution test passes. | Not separately logged |
| Real ASR fixture: two speakers | 2 | Pass | Real ASR + diarization attribution test passes. | Not separately logged |
| Real ASR fixture: three speakers | 3 | Pass | Real ASR + diarization attribution test passes. | Not separately logged |
| Similar-timbre fixture | 2 | 2 | Speaker-side attribution remains 52/52 correct. | 0.576 GB peak RSS / 0.555 GB footprint |
| MONIQUE.mp4 | 2 | 2 | 95.8509% against `MONIQUE.csv` quick comparison; 1594 correct, 69 wrong, 20 unmapped by strict CSV span. | 7.687 GB peak RSS / 7.571 GB footprint |
| new-gator.mp4 | Roughly 17; 20 accepted | 20 | Count remains acceptable; no per-speaker reference yet. | 8.700 GB peak RSS / 85.717 GB footprint |
| intro.mp4 | 1 | 1 | 51/51 words assigned to `speaker_0001`. | Not captured |
| test-30.mp4 | 1 | 1 | 58/58 words assigned to `speaker_0001`. | Not captured |

Fresh diagnostic output roots:

| Case | Output root |
| --- | --- |
| MONIQUE replay | `/Users/domesposito/Projects/svp/build/diagnostics/current-segment-lock-monique-v1` |
| Similar-timbre replay | `/Users/domesposito/Projects/svp/build/diagnostics/current-segment-lock-similar-v1` |
| Gator replay | `/Users/domesposito/Projects/svp/build/diagnostics/current-segment-lock-gator-v1` |
| intro automatic audio stage | `/Users/domesposito/Projects/svp/build/diagnostics/current-single-speaker-intro-v2` |
| test-30 automatic audio stage | `/Users/domesposito/Projects/svp/build/diagnostics/current-single-speaker-test30-v2` |

Commands run for this checkpoint:

```text
SVP_SHERPA_DIARIZATION_MODEL_DIR=/Users/domesposito/Projects/svp-model-cache/model_sherpa_onnx_diarization \
  ctest --test-dir build --output-on-failure -R svp-audio-tests

SVP_MODEL_CACHE_DIR=/Users/domesposito/Projects/svp-model-cache \
SVP_SHERPA_DIARIZATION_MODEL_DIR=/Users/domesposito/Projects/svp-model-cache/model_sherpa_onnx_diarization \
  ctest --test-dir build --output-on-failure -R svp-audio-tests
```

Both test runs passed. The real-model run exercises the one/two/three fixture
attribution path using real fixture WAVs, real Whisper ASR, and real Sherpa
diarization.

Difference from the recorded baseline:

| Metric | Baseline | Current checkpoint | Change |
| --- | ---: | ---: | ---: |
| MONIQUE attribution | 94.2925% | 95.8509% | +1.5584 percentage points |
| MONIQUE correct words | 1586 | 1594 | +8 |
| MONIQUE wrong words | 96 | 69 | -27 |
| MONIQUE Speaker 1 recall | 95.19% | 97.57% | +2.38 points |
| MONIQUE Speaker 2 recall | 92.02% | 91.45% | -0.57 points |
| MONIQUE Speaker 2 precision | 88.31% | 93.65% | +5.34 points |
| Similar-timbre attribution | 52/52 | 52/52 | No regression |
| Gator accepted speaker count | 20 | 20 | No regression |

Caveats at that checkpoint:

- The MONIQUE percentage uses the current quick CSV comparison. It is useful
  for branch-to-branch comparison, but the 20 unmapped words are strict CSV-span
  misses and should not be treated as speaker-attribution errors without
  reviewing their boundaries.
- Gator footprint remains high in the diagnostic replay even though peak RSS is
  lower than the earlier 12.33 GB replay measurement.
- intro.mp4 and test-30.mp4 were corrected after this checkpoint exposed that
  one-speaker segment gaps could create `speaker_unknown` as a second transcript
  speaker.

## Distribution Constraints

Any winning candidate must be:

- local-only for normal `svp build`;
- viable across macOS, Windows, and Linux;
- usable from the C++/ONNX runtime path without requiring Python at runtime;
- packageable as an SVP model bundle with exact revision, license text, notice
  text, and file hashes;
- scored with the same reference inputs and scorer used for the other
  contestants.
