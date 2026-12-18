# Calibration and run-to-run differences

How far apart two builds of the same video can be, and why. Read this before
comparing two single runs. The machines, videos, and method are in the
[overview](README.md).

## Calibration

The first time a version runs on a Mac, SVP measures how much work that Mac can
do at once and saves the answer. Later builds reuse it. Installing another
version means measuring again.

The same version on six Macs, with the saved answers and then with them removed:

| Video | Saved (s) | Measured again (s) | Added (s) |
| --- | ---: | ---: | ---: |
| Person enters and leaves, 11 s | 36.9 (average of 2) | 132.2 | 95.3 |
| Interview, 10 min, all but one measurement saved | 252.5 | 353.0 | 100.5 |
| Interview, 10 min, everything saved | 250.2 | 353.0 | 102.8 |

Of the 132.2 s build, the coordinator spent 63.6 s measuring itself and waited
99.9 s for the workers, partly at the same time. With saved answers the same step
took 0.3 to 0.4 s.

That is why a short video can look slower on a new version if only its first
build is timed, and why the
[main comparison](speed-0.3.0-to-0.4.0.md) uses builds with saved answers.

## The same build, repeated

| Video | Setup | Version | Build times (s) | Widest gap (s) |
| --- | --- | --- | --- | ---: |
| 4K two-shot, 7 s | Six Macs | During the speed work | 46.1, 45.9, 45.2, 45.2 | 0.8 |
| Interview, 10 min | Six Macs | After | 225.5 to 253.0, 8 runs | 27.5 |
| Interview, 13 min | Six Macs | 0.3.0 | 490.9, 491.3 | 0.4 |
| Interview, 13 min | Six Macs | After | 237.7 to 279.6, 6 runs | 41.9 |
| Interview, 20 min | Six Macs | After | 246.8 to 285.4, 7 runs | 38.5 |
| Long talk, 29 min | Six Macs | 0.3.0 | 925.6, 940.5 | 14.9 |
| Long talk, 29 min | Six Macs | After | 516.8 to 580.4, 5 runs | 63.6 |
| 4K whiteboard, 17 min | Six Macs | During the speed work | 625.7, 640.6, 654.1 | 28.4 |
| 4K whiteboard, 17 min | Six Macs | During the speed work, one round later | 556.0, 583.3, 584.8 | 28.7 |
| 4K whiteboard, 17 min | One Mac | During the speed work | 2,452.9, 2,449.5 | 3.4 |
| Interview, 10 min | One Mac | 0.3.0, on different days | 1,713.4, 1,858.3 | 144.9 |
| Interview, 10 min | One Mac | After | 1,118.2 to 1,237.8, 5 runs | 119.6 |

Two things stand out:

- **On six Macs, object tracking causes most of the difference.** In one pair of
  13 minute builds that were 34.5 s apart, 34.3 s of it was tracking.
- **On one Mac, the day matters.** The same version of the 10 minute interview
  moved by almost 145 s between days, but two builds in a row can be 3 s apart.

## Telling a real change from a difference between runs

- Time both versions on the same day, in alternation.
- Let each version calibrate first and leave that build out.
- For a long video on six Macs, do not trust a gap of less than about 30 to 60 s
  from a single pair of builds.
- Look at the stage that was changed as well as the total. A stage can gain
  clearly while the total hides it.
