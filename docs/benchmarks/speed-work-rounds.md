# The speed work, round by round

Each change between 0.3.0 and 0.4.0 was built and timed before the next one
started. This document lists them in order, including the ideas that did not
work. The machines, videos, and method are in the [overview](README.md).

## The short videos after each change

Build times in seconds, one run each unless the row says otherwise. Every
six-Mac build here used saved calibration.

### Six Macs

| After this change | 4K two-shot, 7 s | Person enters and leaves, 11 s | Captions and fast cuts, 53 s | Talking head, 60 s | Prices on screen, 90 s | 4K outdoor, 90 s | Whiteboard and titles, 100 s | All seven | Against 0.3.0 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0.3.0 | 79.6 | 57.3 | 108.3 | 107.1 | 114.5 | 128.0 | 151.5 | **746.3** | – |
| Last-frame fix, idle Mac first | 78.8 | 57.3 | 83.9 | 82.1 | 90.6 | 114.0 | 136.5 | **643.1** | −13.8% |
| Transcript batches spread out | 79.2 | 57.2 | 83.2 | 80.7 | 89.0 | 113.9 | 136.3 | **639.5** | −14.3% |
| Outlines refined in parallel | 74.5 | 55.0 | 73.6 | 64.5 | 84.3 | 108.9 | 126.3 | **587.2** | −21.3% |
| Same code, repeated | 73.9 | 54.4 | 73.5 | 64.2 | 81.5 | 107.2 | 125.1 | **579.9** | −22.3% |
| Live transcript costs | 75.0 | 55.1 | 71.2 | 63.8 | 79.0 | 106.7 | 123.2 | **574.1** | −23.1% |
| Work starts while the source travels | 64.5 | 48.1 | 69.3 | 59.0 | 77.6 | 92.6 | 117.2 | **528.2** | −29.2% |
| Faster source relay | 64.3 | 47.0 | 69.4 | 58.9 | 77.5 | 93.1 | 118.5 | **528.8** | −29.1% |
| One video write per package | 64.4 | 46.7 | 70.0 | 59.4 | 78.6 | 95.5 | 117.5 | **532.0** | −28.7% |
| Index fix, and tracking starts early | 46.1 | 37.8 | 55.6 | 47.0 | 62.9 | 69.8 | 89.8 | **409.1** | −45.2% |
| Shared outline queue | 46.4 | 36.8 | 49.4 | 43.0 | 58.5 | 67.3 | 68.6 | **370.0** | −50.4% |
| Finished speed work (median) | 45.5 | 37.2 | 49.9 | 42.5 | 59.2 | 68.1 | 63.9 | **366.3** | −50.9% |

### One Mac

| After this change | 4K two-shot, 7 s | Person enters and leaves, 11 s | Captions and fast cuts, 53 s | Talking head, 60 s | Prices on screen, 90 s | 4K outdoor, 90 s | Whiteboard and titles, 100 s | All seven | Against 0.3.0 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0.3.0 | 61.7 | 41.5 | 160.4 | 163.7 | 211.7 | 219.2 | 310.6 | **1,168.9** | – |
| Last-frame fix, idle Mac first | 61.3 | 41.2 | 161.3 | 164.4 | 212.1 | 220.6 | 310.4 | **1,171.2** | +0.2% |
| Transcript batches spread out | 61.4 | 41.1 | 160.2 | 164.4 | 214.2 | 220.2 | 309.6 | **1,171.1** | +0.2% |
| Outlines refined in parallel | 57.8 | 38.6 | 136.0 | 112.1 | 199.4 | 204.3 | 256.6 | **1,004.9** | −14.0% |
| Same code, repeated | 57.1 | 38.0 | 135.8 | 111.5 | 197.8 | 203.9 | 256.1 | **1,000.3** | −14.4% |
| Live transcript costs | 57.3 | 37.9 | 137.3 | 111.7 | 199.0 | 204.1 | 257.0 | **1,004.3** | −14.1% |
| Work starts while the source travels | 56.3 | 37.6 | 133.4 | 110.2 | 195.6 | 200.5 | 252.4 | **986.1** | −15.6% |
| Faster source relay | 55.9 | 37.5 | 133.9 | 110.6 | 196.1 | 201.7 | 252.8 | **988.5** | −15.4% |
| One video write per package | 56.2 | 37.1 | 138.7 | 112.9 | 204.3 | 206.1 | 262.0 | **1,017.3** | −13.0% |
| Finished speed work (median) | 54.3 | 35.6 | 114.9 | 93.9 | 172.7 | 193.2 | 186.1 | **850.6** | −27.2% |

"Same code, repeated" shows the normal difference between two runs: 1.2% on six
Macs and 0.5% on one.

On one Mac, "One video write per package" looks slower than the round before it.
That was checked by building both versions twice in alternation: 1,051.9 and
1,046.2 s for the older one, 1,043.3 and 1,043.2 s for the newer one. The Mac was
busier that day, and the code was not slower.

The last change for one Mac, shared reads for evidence crops, was not run on all
seven short videos by itself. It is included in the last row.

## What each change did

### Stop at the last frame, and use an idle Mac first (#228, #229)

0.3.0 could ask for a tracking sample just after the last real frame. The worker
failed to read it and the piece was tried again somewhere else. In a diagnostic
round that cost 13 failed attempts, one of which wasted 35.9 s. Workers also
received a second piece while other Macs had none.

Six Macs went from 746.3 to 643.1 s on the short videos (−13.8%). Failed
attempts went to zero.

### Spread the transcript batches (#229)

The transcript stage across the short videos went from 95.2 to 48.9 s on six
Macs. On the 100 second video it went from 19.3 to 8.6 s. The whole set only
gained 3.6 s, because the transcript runs next to tracking and tracking still
decided when the build ended.

A later round replaced the fixed cost guesses with values measured on each Mac:
1.9 to 2.6 s to start, then 6.9 to 15.8 ms for each batch. The transcript stage
was then 56.6 s on six Macs and 99.0 s on one, 42.9% less.

### Refine object outlines in parallel

Measuring tracking showed that refining outlines took 372 of the 472 s spent
following objects on one Mac, all on one processor core
([details](object-tracking.md)). Running them in parallel groups cut that time
by 48.8% on one Mac and 48.3% on six. The short videos went from 1,171.1 to
1,004.9 s on one Mac (−14.2%) and from 639.5 to 587.2 s on six (−8.2%).

### Start work while the video is still traveling (#230)

A worker can now process the part of the video it already has. On the 17 minute
4K video, the first piece of work started at 13.8 s instead of 137.1 s. The short
videos went from 574.1 to 528.2 s on six Macs (−8.0%).

The 17 minute video itself did not finish sooner that time, at 716.0 s against
707.5 s, because writing the package took 42 s longer in that run. The cause was
not found, and the next two rounds worked on sending and writing.

### Send the video faster (#230)

The time to get the 6.15 GB video to all five workers went from 125.1 to 67.3 to
67.8 s ([details](source-transfer.md)). Its six-Mac build took 625.7, 640.6, and
654.1 s in three runs, against 716.0 s before.

### Write the video into the package once (#231)

The builder used to write the package, check it, and then write all of it again
to add the check's report. It now keeps the first copy and adds the report to
the end.

| 17 minute 4K video | Before (s) | After (s) |
| --- | ---: | ---: |
| Adding the report | 37.9 to 85.1 | 1.24 to 1.25 |
| Both writes together, six Macs, median of 3 | 113.1 | 22.7 |
| Whole build, six Macs, median of 3 | 640.6 | 583.3 |
| Whole build, one Mac | 2,442.6 | 2,452.9 and 2,449.5 |

That step now writes 36.5 MB instead of another 6.15 GB. The saving needs a disk
that can share unchanged data between files, as APFS does. The drive also had
more free space in the second round, so not all of the gain is the code.

### Check on videos not used during the work

Up to here the work had used the short videos and the 17 minute one. Four other
videos, built on six Macs, showed how much carried over.

| Video | 0.3.0 (s) | At this point (s) | Change |
| --- | ---: | ---: | ---: |
| Interview, 10 min | 401.7 | 374.5 | −6.8% |
| Interview, 13 min | 491.3 | 433.4 | −11.8% |
| Interview, 20 min | 502.8 | 365.1 | −27.4% |
| Long talk, 29 min | 940.5 | 733.1 | −22.1% |
| **All** | **2,336.3** | **1,906.1** | **−18.4%** |

On one Mac the 10 minute interview went from 1,858.3 to 1,592.6 s (−14.3%).

Long videos gained less than the short ones had, so the next rounds measured
long videos directly.

### Write the search index without rewriting it (#231)

The index of a long video wrote 32.2 GB to disk to make a 56 MB file.

| Video | Index before (s) | Index after (s) | Build before (s) | Build after (s) |
| --- | ---: | ---: | ---: | ---: |
| Long talk, 29 min, six Macs | 98.24 | 7.25 | 734.3 | 641.0 |
| Interview, 10 min, six Macs | 68.59 | 4.95 | 372.3 | 313.9 |
| Interview, 10 min, one Mac | 68.17 | 4.95 | 1,595.0 | 1,530.4 |

Disk writes for the 29 minute video's index fell from 32.23 to 0.11 GB. A faster
version that saved 3 to 4 s more was left out because it changed bytes in the
finished file.

### Start tracking earlier (#232)

Tracking used to wait for on-screen text to finish. Now it starts as soon as a
worker has the video.

| Video, six Macs | Tracking starts (s) | Build (s) |
| --- | ---: | ---: |
| Long talk, 29 min | 129.3 → 40.1 | 641.0 → 603.7 |
| Interview, 10 min | 169.0 → 22.0 | 313.9 → 270.6 |
| 4K two-shot, 7 s | 44.1 → 17.2 | 64.4 → 46.1 |
| Person enters and leaves, 11 s | 30.2 → 17.5 | 46.7 → 37.8 |
| Captions and fast cuts, 53 s | 32.2 → 15.7 | 70.0 → 55.6 |
| Talking head, 60 s | 30.7 → 16.2 | 59.4 → 47.0 |
| Prices on screen, 90 s | 49.0 → 15.1 | 78.6 → 62.9 |
| 4K outdoor, 90 s | 55.2 → 19.7 | 95.5 → 69.8 |
| Whiteboard and titles, 100 s | 48.3 → 16.0 | 117.5 → 89.8 |

For the short videos, the "before" builds are from before the index fix, so
their gain includes both changes. One Mac is unchanged by design: the 10 minute
interview took 1,530.4 s before and 1,533.4 s after.

### Share the outline work in one queue (#232)

| Video | Outline time (s) | Tracking (s) | Build (s) |
| --- | ---: | ---: | ---: |
| Long talk, 29 min, six Macs | 1,572.5 → 867.7 | 517.2 → 433.2 | 603.7 → 519.3 |
| Interview, 10 min, six Macs | 507.2 → 322.0 | 222.4 → 192.6 | 270.6 → 241.1 |
| Interview, 10 min, one Mac | 319.1 → 187.9 | 632.5 → 501.2 | 1,533.4 → 1,400.2 |
| 4K two-shot, 7 s, six Macs | 4.4 → 3.4 | 21.9 → 21.1 | 46.1 → 46.4 |
| Person enters and leaves, 11 s, six Macs | 3.3 → 2.2 | 18.8 → 17.6 | 37.8 → 36.8 |
| Captions and fast cuts, 53 s, six Macs | 26.9 → 15.8 | 38.3 → 32.5 | 55.6 → 49.4 |
| Talking head, 60 s, six Macs | 36.0 → 23.1 | 29.3 → 25.4 | 47.0 → 43.0 |
| Prices on screen, 90 s, six Macs | 21.3 → 13.8 | 28.5 → 27.3 | 62.9 → 58.5 |
| 4K outdoor, 90 s, six Macs | 15.1 → 12.7 | 47.5 → 44.5 | 69.8 → 67.3 |
| Whiteboard and titles, 100 s, six Macs | 96.5 → 54.7 | 70.8 → 49.8 | 89.8 → 68.6 |

Outline time is added up over all Macs, so on six Macs it can be longer than the
build.

### Share reads of the video between evidence crops (#233)

Saving the picture of each piece of on-screen text used to open the video again
for every crop. On one Mac the 10 minute interview started 3,272 FFmpeg
processes for 124 different moments.

| Video | Crop stage (s) | Build (s) |
| --- | ---: | ---: |
| Interview, 10 min, one Mac | 234.7 → 41.8 | 1,426.4 → 1,230.7 |
| Interview, 10 min, six Macs | 37.7 → 23.3 | 240.4 → 224.5 |
| Long talk, 29 min, six Macs | 28.3 → 31.3 | 515.8 → 517.0 |
| Prices on screen, 90 s, one Mac | 13.2 → 3.3 | 196.2 → 182.9 |
| Captions and fast cuts, 53 s, one Mac | 6.1 → 3.6 | 127.7 → 124.4 |

The 29 minute video lost 3 s in this stage. All 3,883 pictures were
byte-identical to the ones made before.

## Tried and left out

- **Vision models on the GPU.** Single calls were faster, but loading the models
  took 185 s instead of 0.36 s and the results changed. The numbers are in
  [Object tracking](object-tracking.md).
- **Overlapping tracking with other work on one Mac.** The 10 minute interview
  got slower, from 1,217.4 to 1,251.2 s. The 90 second prices video went from
  184.3 to 197.9 s, and the 53 second one from 124.9 to 126.3 s. Only the 100
  second video gained, from 197.0 to 185.1 s.
- **Writing the index in one step.** It saved 3 to 4 s more but changed bytes in
  the finished file, as described above.

## Before the speed work

Moving from ONNX Runtime 1.23.2 to 1.27.1 (#207) had already taken
one test video on one Mac from 4 min 16 s to 2 min 37 s, and its processor time
from 1,036 to 568 s. The on-screen text work from the same period is in
[OCR performance notes](../ocr_performance_notes.md).
