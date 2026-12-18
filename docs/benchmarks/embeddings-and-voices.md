# Embeddings and speaker voices

0.4.0 writes embeddings for every transcript chunk, scene, frame, object, and
speaker voice. This is what they cost. The machines, videos, and method are in
the [overview](README.md).

## Build time

"Before" is the finished speed work without the new embeddings. Every row is one
run with saved calibration.

| Video | Setup | Before (s) | All embeddings (s) | With crops shared between Macs (s) |
| --- | --- | ---: | ---: | ---: |
| Interview, 10 min | Six Macs | 252.5 | 253.4 | 243.9 |
| Whiteboard and titles, 100 s | Six Macs | 63.1 | 68.8 | – |
| Whiteboard and titles, 100 s | One Mac | 181.9 | 186.4 | 187.0 |
| Long talk, 29 min | Six Macs | – | – | 530.7 |
| Webinar, 5.6 min, 720p, six people | Six Macs | – | 112.3 | – |

The last column is how 0.4.0 works (#263).

Runs of the same build differ by more than most of these gaps. Eight six-Mac
builds of the 10 minute interview without the new embeddings took between 225.5
and 253.0 s. The time of the embeddings stage itself is the better measure.

## The embeddings stage

| Video | Setup | All embeddings (s) | With crops shared between Macs (s) |
| --- | --- | ---: | ---: |
| Interview, 10 min | Six Macs | 23.3 | 8.0 |
| Long talk, 29 min | Six Macs | – | 14.9 |
| Whiteboard and titles, 100 s | Six Macs | 7.1 | – |
| Whiteboard and titles, 100 s | One Mac | 6.2 | 4.9 |
| Webinar, 5.6 min, 720p, six people | Six Macs | 12.0 | – |

## Package size

| Video | Without (bytes) | With all embeddings (bytes) | Difference |
| --- | ---: | ---: | ---: |
| Interview, 10 min | 696,048,867 | 708,318,487 | +12.3 MB (+1.8%) |
| Whiteboard and titles, 100 s | 54,791,405 | 58,902,619 | +4.1 MB (+7.5%) |
| Long talk, 29 min | 2,739,066,281 | 2,753,326,648 | +14.3 MB (+0.5%) |

The 5.6 minute webinar, a 27.4 MB file, made an 84.2 MB package with all
embeddings.

## Peak memory on the coordinator

With crops shared between Macs: 3.69 GiB for the 29 minute talk on six Macs, 2.85
GiB for the 10 minute interview on six Macs, and 2.67 GiB for the 100 second
video on one Mac.

## Long stretches of text

A long text needs far more memory than a short one, so since #257 SVP keeps long
texts within what the Mac has. On a 16 GB Mac working alone with tracking off:

| Video | Peak memory |
| --- | ---: |
| One person talking in a single scene, 30 min | 8.9 GB |
| The same, 60 min | 12.2 GB |

The most memory one process needed to embed a single text, by its length:

| Tokens | 64 | 512 | 1,024 | 2,048 | 3,072 | 4,096 | 6,144 | 8,192 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| MiB | 699 | 734 | 862 | 1,436 | 2,314 | 3,490 | 6,709 | 11,211 |

Two or three texts of 8,192 tokens one after the other needed 18,397 MiB.

The same after 40 other texts of mixed lengths, which is closer to a real build:

| Tokens | 400 | 700 | 800 | 900 | 1,049 | 1,400 | 2,048 | 3,072 | 4,096 | 5,120 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| MiB | 736 | 894 | 971 | 1,053 | 1,163 | 1,536 | 2,343 | 4,528 | 6,099 | 9,823 |

## Telling speakers apart

Speaker voices depend on getting the speakers right, so that work came first
(#258). Every recording and its score is in the
[speaker detection notes](../diarization-bakeoff.md). In short:

| Test | Before | After |
| --- | ---: | ---: |
| Words credited to the right speaker, 15 recordings | 73.4% | 99.5% (14,726 of 14,799) |
| Recordings with the right number of speakers | 4 of 15 | 15 of 15 |

The rule was tuned on those recordings. On three webinars and interviews it had
not seen, with the answers written down first:

| Recording | Speakers found | Words right |
| --- | ---: | ---: |
| Webinar questions, 336 s | 6 of 6 | 874 of 916 (95.4%) |
| Webinar questions, 326 s | 6 of 6 | 910 of 931 (97.7%) |
| Outdoor interview, 180 s | 2 of 2 | not scored |

Time to tell speakers apart, on one thread of an M4:

| Video | Before (s) | After (s) |
| --- | ---: | ---: |
| Prices on screen, 90 s | 3.5 | 3.6 |
| Interview, 10 min | 19.4 | 30.1 |
| Long talk, 29 min | 42.1 | 70.3 |

That is up to about one more second for each minute of video. On the 10 minute
interview the memory for this step fell from 595 to 354 MB.

Recordings with more than six speakers, children, several similar women's
voices, or a language other than English were not tested.
