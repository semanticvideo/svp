# Sending the video to the workers

Before a worker can help, it needs the video. These are the times for getting it
there. The machines and videos are in the [overview](README.md).

## A large video over gigabit Ethernet

The 17 minute 4K video is 6.15 GB. The coordinator sends it to the first worker,
which passes it on to the next, and so on.

| How it was sent | Workers | All workers ready (s) | Speed of each hop |
| --- | ---: | ---: | ---: |
| Straight from the coordinator to each worker | 5 | 283 and 286 | about 108 MB/s in total |
| First relay (#208) | 3 | 75 | – |
| Relay before the speed work | 5 | 123.6 to 125.2 | 59.1 MB/s |
| Relay after the speed work (#230) | 5 | 67.3 to 67.8 | 110.6 MB/s |

- The first relay was measured with three workers and the others with five, so
  its 75 s does not compare directly.
- With three workers, the relay sent 6.6 GB from the coordinator instead of
  18.5 GB.
- 110.6 MB/s is about 88% of what gigabit Ethernet can carry. A worker now
  passes one piece on while the next one arrives, where it used to take turns.

## Where the first worker's time went

Seconds on the first worker in the chain, for the same video.

| | Passing it on | Writing it to disk | Checking the finished file | Putting it in the cache |
| --- | ---: | ---: | ---: | ---: |
| Before | 96.9 | 1.6 | 3.4 | 7.7 |
| After, run 1 | 55.7 | 1.1 | 2.9 | under 0.001 |
| After, run 2 | 55.7 | 1.1 | 3.0 | under 0.001 |
| After, run 3 | 55.6 | 1.1 | 2.9 | under 0.001 |

## Every video

How long the supply stage took on six Macs in the round that built both versions
back to back.

| Video | Source size (MB) | 0.3.0 (s) | After the speed work (s) |
| --- | ---: | ---: | ---: |
| 4K two-shot, 7 s | 134.5 | 10.3 | 10.8 |
| Person enters and leaves, 11 s | 134.5 | 10.7 | 10.1 |
| Captions and fast cuts, 53 s | 16.3 | 7.9 | 7.9 |
| Talking head, 60 s | 39.3 | 8.9 | 8.5 |
| Prices on screen, 90 s | 16.8 | 7.4 | 8.0 |
| 4K outdoor, 90 s | 417.9 | 13.4 | 12.7 |
| Whiteboard and titles, 100 s | 36.8 | 8.7 | 8.9 |
| Interview, 10 min | 565.4 | 14.9 | 14.5 |
| Interview, 13 min | 954.7 | 18.1 | 18.4 |
| 4K whiteboard, 17 min | 6,151.0 | 68.5 | 68.2 |
| Interview, 20 min | 1,487.0 | 23.8 | 23.8 |
| Long talk, 29 min | 2,369.3 | 31.4 | 32.2 |
| **All** |  | **224.0** | **223.9** |

Both versions show almost the same times because the service on the workers does
the relaying, and in this round that service came from the speed branch for both.
With its own worker service, 0.3.0 took 123.6 s to supply the 17 minute 4K video.

The new version also starts work while the video is still on its way. On the 17
minute 4K video, the first piece of work started at 13.8 s instead of 137.1 s.

## Thunderbolt

Measured for #201, between two Macs, without a build running.

| Route | Before | After |
| --- | ---: | ---: |
| Thunderbolt, coordinator to worker | about 1 MB/s | 1.2 to 1.6 GB/s |
| Thunderbolt, worker to coordinator | 29 to 37 MB/s | 99 to 137 MB/s |
| Gigabit Ethernet | 106 to 118 MB/s | 114 to 118 MB/s |

How macOS prioritizes the worker service matters as well. The same transfer ran
at 94 to 102 MB/s as an interactive service, 29 to 44 MB/s as a standard one, and
7 MB/s as a background one.

No complete build has been timed over Thunderbolt.

## Resuming a build

A resumed build sends the video again. For the 6.15 GB video that took about
118 s when it was measured, before the faster relay (#220).
