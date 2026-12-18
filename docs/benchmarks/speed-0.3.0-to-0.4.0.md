# 0.3.0 against the speed work in 0.4.0

How long the same videos take to build with the released 0.3.0 and with the
finished speed work that shipped in 0.4.0. The machines, videos, and method are
in the [overview](README.md).

## Six Macs

Every build in this table used calibration results the Macs had already saved,
which is the normal state after the first build.

| Video | 0.3.0 (s) | Runs | After the speed work (s) | Runs | Change |
| --- | ---: | ---: | ---: | ---: | ---: |
| 4K two-shot, 7 s | 79.6 | 1 | 45.5 (44.8–45.8) | 4 | −42.9% |
| Person enters and leaves, 11 s | 57.3 | 1 | 37.2 (34.7–38.9) | 7 | −35.1% |
| Captions and fast cuts, 53 s | 107.7 (107.0–108.3) | 2 | 49.9 (48.7–51.2) | 2 | −53.6% |
| Talking head, 60 s | 107.5 (107.1–107.9) | 2 | 42.5 (42.5–42.5) | 2 | −60.5% |
| Prices on screen, 90 s | 114.5 | 1 | 59.2 (57.1–60.1) | 5 | −48.3% |
| 4K outdoor, 90 s | 127.4 (126.8–128.0) | 2 | 68.1 (64.6–71.6) | 2 | −46.6% |
| Whiteboard and titles, 100 s | 151.5 | 1 | 63.9 (62.9–69.3) | 6 | −57.8% |
| Interview, 10 min | 401.7 | 1 | 245.5 (225.5–253.0) | 8 | −38.9% |
| Interview, 13 min | 491.1 (490.9–491.3) | 2 | 248.7 (237.7–279.6) | 6 | −49.4% |
| 4K whiteboard, 17 min | 711.9 (674.1–749.8) | 2 | 414.1 (404.2–432.8) | 3 | −41.8% |
| Interview, 20 min | 502.8 | 1 | 261.3 (246.8–285.4) | 7 | −48.0% |
| Long talk, 29 min | 933.1 (925.6–940.5) | 2 | 562.7 (516.8–580.4) | 5 | −39.7% |
| **All** | **3,786.1** |  | **2,098.5** |  | **−44.6%** |

The seven short videos together went from 745.5 to 366.3 s (−50.9%). The five long
videos went from 3,040.6 to 1,732.2 s (−43.0%).

## One Mac

| Video | 0.3.0 (s) | Runs | After the speed work (s) | Runs | Change |
| --- | ---: | ---: | ---: | ---: | ---: |
| 4K two-shot, 7 s | 61.5 (61.3–61.7) | 2 | 54.3 (53.7–54.8) | 2 | −11.8% |
| Person enters and leaves, 11 s | 40.8 (40.0–41.5) | 2 | 35.6 (33.4–38.3) | 9 | −12.8% |
| Captions and fast cuts, 53 s | 154.8 (154.8–160.4) | 3 | 114.9 (113.6–120.3) | 3 | −25.8% |
| Talking head, 60 s | 161.8 (159.9–163.7) | 2 | 93.9 (91.8–96.0) | 2 | −42.0% |
| Prices on screen, 90 s | 207.6 (203.5–211.7) | 2 | 172.7 (168.2–177.1) | 2 | −16.8% |
| 4K outdoor, 90 s | 215.7 (212.2–219.2) | 2 | 193.2 (188.9–197.6) | 2 | −10.4% |
| Whiteboard and titles, 100 s | 305.7 (300.8–310.6) | 2 | 186.1 (181.9–190.3) | 2 | −39.1% |
| Interview, 10 min | 1,785.9 (1,713.4–1,858.3) | 2 | 1,175.8 (1,118.2–1,237.8) | 5 | −34.2% |
| **All** | **2,933.6** |  | **2,026.4** |  | **−30.9%** |

0.3.0 was never timed on one Mac for the other four long videos, so they are
not in this comparison. Their one-Mac times after the speed work are in
[One Mac against six](one-mac-vs-six-macs.md).

### What these two tables include

- All saved, successful, full builds of each video on each version, from several
  days between December 11 and 14.
- For the version after the speed work, some of the builds also printed timing
  lines. The build code was otherwise the same, and the times fall in the same
  range.
- Some six-Mac builds after the speed work ran with one tracking slot fewer
  across the workers, and some wrote the package to an external drive. They are
  kept in, so the ranges show them.
- The one-Mac runs of the 53 second video include the warm-up build of each
  version. One Mac has no worker calibration, so those builds are normal ones.
- Another app was running on the Macs during some of the builds.

## The single back-to-back round

One round on December 13 built both versions one after the other, with that
other app paused. Each build ran once. Its totals are 42.0% less time on six
Macs and 31.4% less on one Mac.

**Use the six-Mac totals above, not single rows from this table.** Saved
calibration belongs to one version. Switching versions between builds made one
of the two calibrate again for every video, which adds 95 to 103 s
([measured here](calibration-and-noise.md)). The last column says which one paid
for it. That is why three short videos look slower after the speed work and the
others look faster than they are.

### Six Macs, one run each

| Video | 0.3.0 (s) | After (s) | Change | Which one had to calibrate |
| --- | ---: | ---: | ---: | ---: |
| 4K two-shot, 7 s | 177.4 | 44.8 | −74.8% | 0.3.0 |
| Person enters and leaves, 11 s | 157.2 | 34.7 | −77.9% | 0.3.0 |
| Captions and fast cuts, 53 s | 107.0 | 142.4 | +33.0% | After |
| Talking head, 60 s | 107.9 | 132.2 | +22.5% | After |
| Prices on screen, 90 s | 227.3 | 57.1 | −74.9% | 0.3.0 |
| 4K outdoor, 90 s | 126.8 | 155.6 | +22.7% | After |
| Whiteboard and titles, 100 s | 249.6 | 63.1 | −74.7% | 0.3.0 |
| Interview, 10 min | 495.0 | 237.3 | −52.1% | 0.3.0 |
| Interview, 13 min | 490.9 | 329.6 | −32.9% | After |
| 4K whiteboard, 17 min | 674.1 | 443.8 | −34.2% | After |
| Interview, 20 min | 582.3 | 261.3 | −55.1% | 0.3.0 |
| Long talk, 29 min | 925.6 | 604.5 | −34.7% | After |
| **All** | **4,321.2** | **2,506.2** | **−42.0%** |  |

### One Mac, one run each

One Mac has no worker calibration, so these rows compare directly.

| Video | 0.3.0 (s) | After (s) | Change |
| --- | ---: | ---: | ---: |
| 4K two-shot, 7 s | 61.3 | 53.7 | −12.3% |
| Person enters and leaves, 11 s | 40.0 | 33.4 | −16.4% |
| Captions and fast cuts, 53 s | 154.8 | 114.9 | −25.8% |
| Talking head, 60 s | 159.9 | 91.8 | −42.6% |
| Prices on screen, 90 s | 203.5 | 168.2 | −17.3% |
| 4K outdoor, 90 s | 212.2 | 188.9 | −11.0% |
| Whiteboard and titles, 100 s | 300.8 | 181.9 | −39.5% |
| Interview, 10 min | 1,713.4 | 1,118.2 | −34.7% |
| **All** | **2,845.8** | **1,951.1** | **−31.4%** |

## Where the time went

Stage times in seconds, 0.3.0 → after the speed work, from the back-to-back
round. Stages overlap, so they do not add up to the build time.

### Six Macs

| Video | Object tracking | On-screen text | Transcript | Evidence crops | Search index | Speakers | Embeddings | Relationships | Package write | Add validation report |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4K two-shot, 7 s | 22.0 → 20.5 | 7.4 → 7.2 | 6.0 → 7.5 | 0.9 → 0.9 | 0.5 → 0.0 | 0.0 → 0.0 | 11.5 → 11.8 | 0.1 → 0.2 | 0.9 → 0.9 | 0.9 → 0.0 |
| Person enters and leaves, 11 s | 16.8 → 16.7 | 4.9 → 8.5 | 4.5 → 3.4 | 1.8 → 1.6 | 0.4 → 0.0 | 0.0 → 0.0 | 5.7 → 5.7 | 0.1 → 0.1 | 1.1 → 1.1 | 1.1 → 0.0 |
| Captions and fast cuts, 53 s | 67.0 → 34.0 | 5.5 → 6.6 | 12.1 → 9.6 | 8.5 → 5.8 | 2.1 → 0.2 | 4.6 → 5.0 | 4.6 → 4.4 | 0.5 → 0.5 | 0.2 → 0.2 | 0.2 → 0.1 |
| Talking head, 60 s | 67.9 → 26.7 | 6.8 → 8.0 | 12.5 → 9.7 | 2.8 → 2.0 | 1.8 → 0.1 | 6.6 → 4.6 | 6.5 → 5.8 | 0.3 → 0.3 | 0.3 → 0.3 | 0.3 → 0.0 |
| Prices on screen, 90 s | 58.6 → 26.7 | 21.3 → 29.0 | 20.8 → 9.6 | 14.1 → 6.7 | 7.5 → 0.6 | 9.5 → 5.0 | 5.4 → 5.4 | 0.6 → 0.7 | 0.3 → 0.3 | 0.3 → 0.1 |
| 4K outdoor, 90 s | 55.3 → 45.0 | 20.1 → 19.9 | 19.1 → 12.4 | 1.4 → 1.4 | 2.5 → 0.2 | 0.6 → 8.2 | 10.8 → 10.8 | 0.5 → 0.6 | 0.8 → 0.8 | 0.8 → 0.1 |
| Whiteboard and titles, 100 s | 81.2 → 44.2 | 16.1 → 22.4 | 21.0 → 8.7 | 20.8 → 9.9 | 4.7 → 0.4 | 5.8 → 0.7 | 5.7 → 5.7 | 1.0 → 1.1 | 0.5 → 0.4 | 0.4 → 0.1 |
| Interview, 10 min | 147.2 → 190.6 | 90.1 → 146.0 | 38.0 → 36.2 | 29.5 → 27.4 | 58.6 → 4.9 | 31.2 → 27.9 | 13.8 → 14.8 | 11.2 → 11.1 | 3.1 → 3.1 | 3.0 → 0.9 |
| Interview, 13 min | 230.7 → 194.0 | 74.7 → 101.7 | 35.6 → 42.3 | 30.8 → 28.4 | 77.2 → 6.2 | 2.8 → 8.9 | 13.8 → 20.4 | 8.4 → 8.2 | 4.7 → 4.6 | 5.0 → 1.0 |
| 4K whiteboard, 17 min | 196.7 → 271.4 | 124.1 → 172.0 | 38.4 → 56.4 | 77.8 → 67.8 | 71.0 → 6.0 | 26.9 → 33.4 | 19.4 → 19.9 | 10.4 → 10.5 | 29.1 → 27.9 | 41.0 → 1.2 |
| Interview, 20 min | 298.8 → 206.1 | 54.5 → 91.2 | 48.5 → 59.8 | 15.1 → 16.4 | 46.0 → 3.8 | 37.6 → 31.2 | 7.3 → 6.6 | 7.9 → 8.2 | 6.9 → 6.7 | 7.2 → 0.8 |
| Long talk, 29 min | 646.9 → 447.7 | 41.2 → 72.9 | 55.6 → 78.7 | 37.4 → 33.1 | 87.5 → 7.2 | 48.5 → 52.7 | 8.5 → 9.2 | 15.7 → 16.4 | 11.9 → 11.6 | 19.2 → 1.4 |
| **All** | **1,889.0 → 1,523.5** | **466.8 → 685.3** | **312.1 → 334.2** | **240.8 → 201.5** | **360.0 → 29.6** | **174.1 → 177.4** | **113.1 → 120.4** | **56.7 → 57.7** | **59.7 → 57.9** | **79.4 → 5.6** |

### One Mac

| Video | Object tracking | On-screen text | Transcript | Evidence crops | Search index | Speakers | Embeddings | Relationships | Package write | Add validation report |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4K two-shot, 7 s | 21.8 → 15.7 | 9.3 → 9.3 | 2.9 → 2.8 | 0.8 → 0.8 | 0.5 → 0.0 | 0.0 → 0.0 | 9.8 → 9.8 | 0.1 → 0.1 | 0.9 → 0.9 | 0.8 → 0.0 |
| Person enters and leaves, 11 s | 16.0 → 11.6 | 7.4 → 7.5 | 1.0 → 1.1 | 1.6 → 0.7 | 0.4 → 0.0 | 0.0 → 0.0 | 3.9 → 3.9 | 0.1 → 0.1 | 1.1 → 1.1 | 1.1 → 0.0 |
| Captions and fast cuts, 53 s | 111.3 → 74.4 | 26.0 → 27.6 | 11.7 → 12.7 | 5.6 → 3.2 | 2.0 → 0.2 | 0.5 → 0.7 | 2.9 → 2.8 | 0.5 → 0.5 | 0.2 → 0.2 | 0.2 → 0.1 |
| Talking head, 60 s | 113.5 → 47.9 | 31.1 → 31.2 | 12.8 → 13.2 | 1.9 → 1.2 | 1.8 → 0.1 | 0.6 → 0.5 | 3.4 → 3.3 | 0.3 → 0.3 | 0.3 → 0.3 | 0.3 → 0.0 |
| Prices on screen, 90 s | 67.7 → 48.0 | 103.4 → 104.0 | 22.6 → 23.2 | 12.4 → 3.1 | 7.3 → 0.6 | 5.7 → 5.3 | 3.9 → 3.9 | 0.6 → 0.7 | 0.3 → 0.3 | 0.3 → 0.1 |
| 4K outdoor, 90 s | 100.4 → 80.4 | 80.2 → 80.6 | 20.3 → 20.3 | 1.3 → 0.9 | 2.6 → 0.2 | 0.7 → 0.7 | 9.1 → 9.0 | 0.5 → 0.6 | 0.9 → 0.9 | 0.8 → 0.1 |
| Whiteboard and titles, 100 s | 193.9 → 95.7 | 66.5 → 66.3 | 21.1 → 20.8 | 21.9 → 6.1 | 4.8 → 0.4 | 0.7 → 0.7 | 4.3 → 4.3 | 1.0 → 1.1 | 0.5 → 0.5 | 0.5 → 0.1 |
| Interview, 10 min | 825.3 → 472.7 | 551.5 → 551.6 | 127.8 → 127.7 | 221.5 → 35.7 | 58.2 → 4.9 | 28.9 → 29.1 | 19.3 → 18.5 | 11.2 → 11.0 | 3.4 → 3.2 | 3.1 → 0.9 |
| **All** | **1,449.8 → 846.3** | **875.4 → 878.2** | **220.3 → 221.9** | **267.1 → 51.8** | **77.5 → 6.4** | **37.1 → 37.1** | **56.6 → 55.6** | **14.3 → 14.3** | **7.5 → 7.3** | **7.1 → 1.3** |

What changed the most:

- **Object tracking** on one Mac fell by 41.6%, because object outlines are now
  refined in parallel.
- **The search index** fell by about 92% in both setups, because it no longer
  rewrites the same pages to disk over and over.
- **Evidence crops** on one Mac fell by 80.6%, because crops from the same
  moment now share one read of the video.
- **Adding the validation report** on six Macs fell by 92.9%, because the video
  is no longer copied a second time.
- **On-screen text** on six Macs looks 46.8% longer. Tracking now starts while
  text is still being read, so the two share the Macs. The whole build is
  shorter for it.

## Was the output still right?

- All 44 packages in the back-to-back round passed strict validation.
- All 20 comparisons between the two versions matched, apart from one intended
  change: 0.3.0 could ask for a tracking sample just past the last frame of a
  video, and the new version does not.
- All 8 comparisons between one Mac and six Macs on the new version matched.
- On 0.3.0, four of the six-Mac builds had worker attempts fail and be retried:
  5 on the 20 minute interview, 4 on the talking head, 3 on the 4K outdoor
  video, and 1 on prices on screen. The packages were still valid.
