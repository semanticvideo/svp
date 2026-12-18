# Object tracking

Object tracking follows people and things from frame to frame. It is on by
default, at medium quality, and it is the longest stage of most builds. The
machines, videos, and method are in the [overview](README.md). How tracking works
is in [Visual entity tracking](../visual_entity_tracking.md).

Except for the GPU section, which is noted there, these measurements were taken
on one Mac before outlines were refined in parallel. Tracking is faster now:
[0.3.0 against the speed work](speed-0.3.0-to-0.4.0.md) has the current times.
The comparison between quality levels and the list of what takes time are still
the only ones measured.

## What each quality level costs

One build for each level.

| Video | Quality | Frames looked at | Outlines refined | Depth checks | Tracking stage (s) | Whole build (s) |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Captions and fast cuts, 53 s | off | 0 | 0 | 0 | 0 | 42.8 |
| | low | 112 | 309 | 102 | 86.9 | 132.2 |
| | medium | 167 | 491 | 113 | 116.2 | 162.4 |
| | high | 277 | 790 | 144 | 166.5 | 214.0 |
| 4K outdoor, 90 s | off | 0 | 0 | 0 | 0 | 114.0 |
| | low | 192 | 474 | 141 | 93.6 | 208.7 |
| | medium | 286 | 754 | 93 | 105.8 | 224.0 |
| | high | 474 | 1,281 | 170 | 164.1 | 282.7 |

Low, medium, and high look at about two, three, and five frames per second.

- Against medium, **off** made the whole build 73.6% shorter on the first video
  and 49.1% shorter on the second.
- **Low** made the tracking stage 25% and 12% shorter.
- **High** made it 43% and 55% longer.

On the second video, low needed more depth checks than medium (141 against 93),
because of how its frames lined up with the depth schedule. That used up part of
what it saved.

## Where the time goes

Seconds spent following objects at medium quality, split by what the tracker was
doing. This leaves out reading frames, finding objects, and measuring depth,
which happen before it.

| Video | Refining outlines | Comparing looks | Motion | Depth | Everything else | Total |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 4K two-shot, 7 s | 9.6 | 4.1 | 0.5 | 0.4 | 0.1 | 14.7 |
| Person enters and leaves, 11 s | 6.4 | 3.2 | 0.8 | 0.2 | 0.1 | 10.6 |
| Captions and fast cuts, 53 s | 53.2 | 19.6 | 4.2 | 2.0 | 0.3 | 79.4 |
| Talking head, 60 s | 89.7 | 3.8 | 4.2 | 0.3 | 0.2 | 98.2 |
| Prices on screen, 90 s | 31.2 | 7.4 | 6.3 | 0.1 | 0.3 | 45.2 |
| 4K outdoor, 90 s | 32.6 | 13.5 | 6.6 | 1.3 | 0.4 | 54.3 |
| Whiteboard and titles, 100 s | 150.2 | 11.6 | 7.2 | 0.7 | 0.4 | 170.1 |
| **All** | **372.9** | **63.2** | **29.7** | **4.9** | **1.7** | **472.4** |

Refining outlines was 79% of the total. It ran on one processor core while the
Mac as a whole was a median 70% idle and the GPU was a median 0% busy. That is
what led to refining outlines in parallel.

## What is in the picture matters more than its size

| Video | Frame pairs | Objects found per pair | Outlines refined per pair | Tracking per pair (ms) | Reading per frame (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| 4K two-shot, 7 s | 20 | 14.30 | 7.10 | 733 | 99.4 |
| Person enters and leaves, 11 s | 32 | 8.00 | 2.94 | 332 | 29.6 |
| Captions and fast cuts, 53 s | 164 | 8.77 | 2.99 | 484 | 5.3 |
| Talking head, 60 s | 188 | 6.83 | 2.06 | 523 | 8.1 |
| Prices on screen, 90 s | 281 | 6.69 | 2.39 | 161 | 4.4 |
| 4K outdoor, 90 s | 281 | 5.85 | 2.68 | 193 | 43.6 |
| Whiteboard and titles, 100 s | 314 | 8.36 | 3.60 | 542 | 6.0 |

The tracker shrinks every frame to 640 × 360 first, so a 4K video only costs more
while it is being read. The number of outlines to refine, and how large the
objects are, decide the rest.

## The models

Time per call on the processor, one Mac, medium quality, all seven short videos.

| Model | What it does | Calls | Average (ms) | Fastest to slowest (ms) |
| --- | --- | ---: | ---: | ---: |
| RF-DETR Nano | Finds objects | 1,305 | 57.8 | 46.0–100.1 |
| Depth Anything V2 Small | Measures depth | 330 | 225.7 | 199.9–298.4 |
| Nomic Embed Vision v1.5 | Compares how objects look | 975 | 64.7 | 54.3–109.6 |

## Why the models stay on the processor

The three models were also tried through Apple's CoreML, after outlines were made
parallel, on the 7 second video.

| Model | Processor (ms) | CoreML, best setup (ms) | Time to load with CoreML (s) |
| --- | ---: | ---: | ---: |
| RF-DETR Nano | 53.9 | 32.6 | 31.3 |
| Depth Anything V2 Small | 224.7 | 57.1 | 27.3 |
| Nomic Embed Vision v1.5 | 65.3 | 59.3 | 126.8 |

Repeat calls were faster, but loading all three took 185 s, against 0.36 s on the
processor. All 105 test calls also returned slightly different numbers, and the
detector and depth differences reached the finished package. The other CoreML
setups tried were slower than the processor on every model.
