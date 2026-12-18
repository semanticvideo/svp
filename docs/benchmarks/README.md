# Benchmarks

Measured build times, package sizes, memory use, and accuracy for SVP, most
of them taken in December 2026. Every number comes from a real build or a real test run. Nothing
here is projected or estimated unless the text says so.

## The short version

| Question | Answer | Details |
| --- | --- | --- |
| How much faster is SVP after the speed work that shipped in 0.4.0? | 44.6% less time on six Macs (12 videos), 30.9% less on one Mac (8 videos) | [0.3.0 against the speed work](speed-0.3.0-to-0.4.0.md) |
| How much do more Macs help? | Six Macs finish 10 to 30 minute videos 4.5 to 5.3 times sooner than one. An 11 second video gains nothing. | [One Mac against six](one-mac-vs-six-macs.md) |
| Which change saved what? | Eleven changes, each with a before and after, plus three ideas that were rejected | [The speed work, round by round](speed-work-rounds.md) |
| What does object tracking cost? | It is the longest stage of most builds. Turning it off cut two test builds by 74% and 49%. | [Object tracking](object-tracking.md) |
| How fast does a video reach the workers? | A 6.15 GB video reaches five workers in about 68 s over gigabit Ethernet | [Sending the video to the workers](source-transfer.md) |
| What do the 0.4.0 embeddings and speaker voices cost? | 5 to 15 s per build in the runs measured | [Embeddings and speaker voices](embeddings-and-voices.md) |
| How good and how costly is face capture? | 96.0% of same-person pairs found with 1 wrong match in 10,000; 4% to 5% more build time | [Face capture](face-capture.md) |
| How much memory and disk does a build need? | 1.5 to 3.7 GiB on the coordinating Mac for the 12 videos, and up to 12.2 GB for long videos with a lot of speech. Packages add about 8 to 16 MB per minute for videos over 50 s. | [Memory and package size](memory-and-package-size.md) |
| How far can two runs of the same build differ? | From under a second to tens of seconds, and 95 to 103 s more when the Macs have to calibrate | [Calibration and run-to-run differences](calibration-and-noise.md) |

Two related documents hold their own measurements:
[speaker detection](../diarization-bakeoff.md) and
[on-screen text](../ocr_performance_notes.md).

## The Macs

| Role | Mac | Processor | Memory |
| --- | --- | --- | --- |
| Coordinator, and the Mac used for every "one Mac" build | Mac mini | M4, 10 cores (4 performance, 6 efficiency) | 16 GiB |
| Four workers | Mac mini | M4, 10 cores | 16 GiB |
| One worker | Mac mini | M4 Pro, 12 cores | 24 GiB |

All six ran macOS 27.0.1 and were joined by gigabit Ethernet.

- **One Mac** means the coordinator alone, with no workers.
- **Six Macs** means the coordinator and all five workers. The build was told to
  require all five.

These are the machines the tests ran on. SVP does not need this setup, and the
package it writes does not depend on how many Macs built it.

## The videos

The documents refer to each video by what it shows and how long it is.

| Name used here | Length | Picture | What is in it |
| --- | ---: | --- | --- |
| 4K two-shot, 7 s | 7.007 s | 4K, 29.97 fps | Two people, one shot, straight from a camera |
| Person enters and leaves, 11 s | 11.011 s | 1080p, 29.97 fps | One person walks in and out, straight from a camera |
| Captions and fast cuts, 53 s | 52.988 s | 1080p, 29.97 fps | Edited, many people, captions, one voice |
| Talking head, 60 s | 60.000 s | 1080p, 25 fps | One person talking to the camera |
| Prices on screen, 90 s | 90.007 s | 1080p, 23.976 fps | Figures on screen, then two people talking |
| 4K outdoor, 90 s | 90.023 s | 4K, 29.97 fps | Several people outdoors, one voice |
| Whiteboard and titles, 100 s | 100.000 s | 1080p, 25 fps | Whiteboard, talking, and a title screen |
| Interview, 10 min | 620.328 s | 1080p, 23.976 fps | Two people, a lot of text on screen |
| Interview, 13 min | 777.640 s | 1080p, 25 fps | Two people, text on screen |
| 4K whiteboard, 17 min | 1,031.264 s | 4K, 29.97 fps | One presenter, 6.15 GB file |
| Interview, 20 min | 1,179.680 s | 1080p, 25 fps | Two people, text on screen |
| Long talk, 29 min | 1,764.863 s | 1080p, 29.97 fps | A long edited talk |

The first seven are the **short videos**, 411 s of footage in total. The last
five are the **long videos**, 5,374 s in total. All are H.264. A few tests used
another video, which is described where it appears.

## The versions

| Name used here | What it is |
| --- | --- |
| 0.3.0 | The released 0.3.0 |
| After the speed work | The finished speed branch, merged as #228 to #234 and released in 0.4.0 |
| With embeddings and voices | The same, plus full embedding coverage and speaker voices (#252 to #264), also in 0.4.0 |

The 12-video comparison was run on the finished speed branch, not on the final
0.4.0 release. [Embeddings and speaker voices](embeddings-and-voices.md) shows
what the later 0.4.0 work added on the videos it was measured on.

## How the builds were run

- Every timed build started from nothing (`--fresh`), with default settings. That
  means object tracking was on, at its default medium quality.
- Times are the builder's own wall-clock total, taken from its run report.
- Each round began with a warm-up build that was left out, except where a
  document says otherwise.
- Where a build was repeated, the table shows the **median**, then the fastest
  and slowest in brackets, then the number of runs. With two runs the median is
  halfway between them.
- Where only one run exists, the table says so or shows a run count of 1.
- Packages were checked with strict validation, and one-Mac and six-Mac packages
  were compared with each other in each round that built both.

## Reading the stage tables

A build does many things at once, so stage times overlap and do not add up to
the build time. A stage can also look longer simply because it now starts
earlier and shares the Mac with other work.
