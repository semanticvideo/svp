# One Mac against six

How much sooner a build finishes with five workers helping. The machines,
videos, and method are in the [overview](README.md).

## After the speed work

| Video | Length (s) | One Mac (s) | Six Macs (s) | Six Macs are faster by | One Mac, video seconds per second | Six Macs, video seconds per second |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 4K two-shot, 7 s | 7.0 | 54.3 | 45.5 | 1.19× | 0.13× | 0.15× |
| Person enters and leaves, 11 s | 11.0 | 35.6 | 37.2 | 0.96× | 0.31× | 0.30× |
| Captions and fast cuts, 53 s | 53.0 | 114.9 | 49.9 | 2.30× | 0.46× | 1.06× |
| Talking head, 60 s | 60.0 | 93.9 | 42.5 | 2.21× | 0.64× | 1.41× |
| Prices on screen, 90 s | 90.0 | 172.7 | 59.2 | 2.91× | 0.52× | 1.52× |
| 4K outdoor, 90 s | 90.0 | 193.2 | 68.1 | 2.84× | 0.47× | 1.32× |
| Whiteboard and titles, 100 s | 100.0 | 186.1 | 63.9 | 2.91× | 0.54× | 1.56× |
| Interview, 10 min | 620.3 | 1,175.8 | 245.5 | 4.79× | 0.53× | 2.53× |
| Interview, 13 min | 777.6 | 1,286.4 | 248.7 | 5.17× | 0.60× | 3.13× |
| 4K whiteboard, 17 min | 1,031.3 | 1,876.6 | 414.1 | 4.53× | 0.55× | 2.49× |
| Interview, 20 min | 1,179.7 | 1,295.8 | 261.3 | 4.96× | 0.91× | 4.52× |
| Long talk, 29 min | 1,764.9 | 2,973.1 | 562.7 | 5.28× | 0.59× | 3.14× |
| **All** | **5,784.8** | **9,458.2** | **2,098.5** | **4.51×** | **0.61×** | **2.76×** |

Times are medians. The run counts and ranges for the short videos and the 10
minute interview are in [0.3.0 against the speed work](speed-0.3.0-to-0.4.0.md).
The other four long videos were built once on one Mac.

"Video seconds per second" is the length of the video divided by the build time.
Above 1×, the build finishes faster than the video plays.

## On 0.3.0

| Video | Length (s) | One Mac (s) | Six Macs (s) | Six Macs are faster by | One Mac, video seconds per second | Six Macs, video seconds per second |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 4K two-shot, 7 s | 7.0 | 61.5 | 79.6 | 0.77× | 0.11× | 0.09× |
| Person enters and leaves, 11 s | 11.0 | 40.8 | 57.3 | 0.71× | 0.27× | 0.19× |
| Captions and fast cuts, 53 s | 53.0 | 154.8 | 107.7 | 1.44× | 0.34× | 0.49× |
| Talking head, 60 s | 60.0 | 161.8 | 107.5 | 1.50× | 0.37× | 0.56× |
| Prices on screen, 90 s | 90.0 | 207.6 | 114.5 | 1.81× | 0.43× | 0.79× |
| 4K outdoor, 90 s | 90.0 | 215.7 | 127.4 | 1.69× | 0.42× | 0.71× |
| Whiteboard and titles, 100 s | 100.0 | 305.7 | 151.5 | 2.02× | 0.33× | 0.66× |
| Interview, 10 min | 620.3 | 1,785.9 | 401.7 | 4.45× | 0.35× | 1.54× |
| **All** | **1,031.4** | **2,933.6** | **1,147.2** | **2.56×** | **0.35×** | **0.90×** |

On 0.3.0 both of the shortest videos were slower on six Macs than on one. After
the speed work the 7 second video is faster on six, and the 11 second video
takes about the same time either way.

## Why six Macs are not six times faster

- **Fixed setup.** Every six-Mac build checks its models (about 2.6 s), prepares
  the workers (about 5.3 s), and sends them the video (7 to 17 s for the short
  videos). That is a large share of a build that takes 37 to 45 s, and a small
  one on a long video.
- **Work that stays on one Mac.** Writing the package and building the search
  index run only on the coordinator.

## Where the help shows

Stage times in seconds, one Mac → six Macs, after the speed work, one run each
from the back-to-back round.

| Video | Object tracking | On-screen text | Transcript | Evidence crops | Search index | Speakers | Embeddings |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4K two-shot, 7 s | 15.7 → 20.5 | 9.3 → 7.2 | 2.8 → 7.5 | 0.8 → 0.9 | 0.0 → 0.0 | 0.0 → 0.0 | 9.8 → 11.8 |
| Person enters and leaves, 11 s | 11.6 → 16.7 | 7.5 → 8.5 | 1.1 → 3.4 | 0.7 → 1.6 | 0.0 → 0.0 | 0.0 → 0.0 | 3.9 → 5.7 |
| Captions and fast cuts, 53 s | 74.4 → 34.0 | 27.6 → 6.6 | 12.7 → 9.6 | 3.2 → 5.8 | 0.2 → 0.2 | 0.7 → 5.0 | 2.8 → 4.4 |
| Talking head, 60 s | 47.9 → 26.7 | 31.2 → 8.0 | 13.2 → 9.7 | 1.2 → 2.0 | 0.1 → 0.1 | 0.5 → 4.6 | 3.3 → 5.8 |
| Prices on screen, 90 s | 48.0 → 26.7 | 104.0 → 29.0 | 23.2 → 9.6 | 3.1 → 6.7 | 0.6 → 0.6 | 5.3 → 5.0 | 3.9 → 5.4 |
| 4K outdoor, 90 s | 80.4 → 45.0 | 80.6 → 19.9 | 20.3 → 12.4 | 0.9 → 1.4 | 0.2 → 0.2 | 0.7 → 8.2 | 9.0 → 10.8 |
| Whiteboard and titles, 100 s | 95.7 → 44.2 | 66.3 → 22.4 | 20.8 → 8.7 | 6.1 → 9.9 | 0.4 → 0.4 | 0.7 → 0.7 | 4.3 → 5.7 |
| Interview, 10 min | 472.7 → 190.6 | 551.6 → 146.0 | 127.7 → 36.2 | 35.7 → 27.4 | 4.9 → 4.9 | 29.1 → 27.9 | 18.5 → 14.8 |

On the 10 minute interview, tracking drops by 60%, the transcript by 72%, and
on-screen text by 74%. Speakers and the index barely move. On the short videos
some stages take longer on six Macs than on one.

## Two Macs

The 10 minute interview was also built with one worker instead of five, with
every embedding category on.

| Setup | Build time (s) | Peak memory on the coordinator (GiB) | Package (bytes) |
| --- | ---: | ---: | ---: |
| One Mac | 1,332.6 | 2.82 | 708,318,434 |
| Two Macs | 795.5 | 3.32 | 708,318,434 |

Two Macs took 40.3% less time. The two-Mac build also had to calibrate from
nothing during that time, so a normal one would be faster.

## Does the number of Macs change the package?

No. One-Mac and six-Mac packages of the same video were compared in each round
of the speed work that built both, and they matched every time. The face files
were also byte-identical on one Mac and on six ([face capture](face-capture.md)).

## What was not measured

Nothing here was measured with more than six Macs, so these tables do not say
how a larger group would behave.
