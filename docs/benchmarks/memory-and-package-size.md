# Memory and package size

How much memory the coordinating Mac needs and how large the packages are. The
machines, videos, and method are in the [overview](README.md).

## Peak memory

The most memory the builder held at once on the coordinator, in GiB. One run
each, from the round that built both versions back to back. Memory on the workers
is not included.

| Video | One Mac, 0.3.0 | One Mac, after | Six Macs, 0.3.0 | Six Macs, after |
| --- | ---: | ---: | ---: | ---: |
| 4K two-shot, 7 s | 1.96 | 1.97 | 2.33 | 1.91 |
| Person enters and leaves, 11 s | 1.55 | 1.63 | 2.34 | 1.95 |
| Captions and fast cuts, 53 s | 2.56 | 2.72 | 2.65 | 2.62 |
| Talking head, 60 s | 2.75 | 2.63 | 3.02 | 2.67 |
| Prices on screen, 90 s | 2.65 | 2.84 | 2.93 | 2.67 |
| 4K outdoor, 90 s | 2.44 | 2.40 | 2.42 | 2.23 |
| Whiteboard and titles, 100 s | 2.65 | 2.45 | 3.18 | 2.50 |
| Interview, 10 min | 2.91 | 2.64 | 2.88 | 2.79 |
| Interview, 13 min | – | – | 3.02 | 3.10 |
| 4K whiteboard, 17 min | – | – | 2.98 | 2.81 |
| Interview, 20 min | – | – | 3.14 | 3.07 |
| Long talk, 29 min | – | – | 3.06 | 2.97 |

A video that is twice as long does not need twice the memory. The 17 to 29 minute
videos stayed at about 3 GiB.

With the embeddings added in 0.4.0, the 29 minute talk peaked at 3.69 GiB and the
10 minute interview at 2.85 GiB. Long single-scene videos with a lot of speech
need more, up to 12.2 GB for an hour. Both are in
[Embeddings and speaker voices](embeddings-and-voices.md). A 27 minute webinar
peaked at 9.1 GB, with [face capture](face-capture.md) on or off.

## Package size

A package holds the original video unchanged, so most of its size is the video.
These were built on six Macs, before the embeddings added in 0.4.0.

| Video | Source (MB) | Package (MB) | Added (MB) | Added per minute of video (MB) |
| --- | ---: | ---: | ---: | ---: |
| 4K two-shot, 7 s | 134.5 | 139.7 | 5.2 | 44.7 |
| Person enters and leaves, 11 s | 134.5 | 139.0 | 4.5 | 24.3 |
| Captions and fast cuts, 53 s | 16.3 | 29.9 | 13.5 | 15.3 |
| Talking head, 60 s | 39.3 | 48.9 | 9.6 | 9.6 |
| Prices on screen, 90 s | 16.8 | 35.2 | 18.4 | 12.3 |
| 4K outdoor, 90 s | 417.9 | 436.1 | 18.2 | 12.1 |
| Whiteboard and titles, 100 s | 36.8 | 54.8 | 18.0 | 10.8 |
| Interview, 10 min | 565.4 | 696.0 | 130.7 | 12.6 |
| Interview, 13 min | 954.7 | 1,114.7 | 159.9 | 12.3 |
| 4K whiteboard, 17 min | 6,151.0 | 6,421.8 | 270.8 | 15.8 |
| Interview, 20 min | 1,487.0 | 1,651.1 | 164.1 | 8.3 |
| Long talk, 29 min | 2,369.3 | 2,739.1 | 369.7 | 12.6 |

The speed work did not change the size in any way that matters. The packages from
0.3.0 and from after it differ by at most 4,052 bytes.

With the 0.4.0 embeddings:

| Video | Package (MB) | Added to the source (MB) |
| --- | ---: | ---: |
| Whiteboard and titles, 100 s | 58.9 | 22.1 |
| Interview, 10 min | 708.3 | 142.9 |
| Long talk, 29 min | 2,753.3 | 384.0 |

## Disk writes while building

0.3.0 wrote the video to disk twice for every package and rewrote the search index
many times. After the speed work, on a disk that can share unchanged data between
files:

| What | 0.3.0 | After |
| --- | ---: | ---: |
| Adding the validation report, 17 minute 4K video | 6.15 GB | 36.5 MB |
| Building the index, 29 minute talk | 32.23 GB | 0.11 GB |

The finished index of the 29 minute talk is 56 MB.

## Checking a package

The validator's peak memory on files deliberately made to exhaust it fell from
2,040 to 25 MB (#261). A normal short package needs 20 MB.
