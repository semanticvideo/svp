# Face capture

Face capture is an optional layer, off by default, that says where and when a
face is on screen and keeps up to three small pictures of it. It stores no names
and no face fingerprints. The machines are in the [overview](README.md).

The accuracy numbers come from a study done in December 2026 to choose the models
and settings. They are copied from its recorded output. The study's pictures and
working files have since been deleted, so repeating it means building a new test
set.

## What it adds to a build

One run each.

| Video | Setup | Off | On | Difference |
| --- | --- | ---: | ---: | ---: |
| 2.5 min, 1080p | One Mac | 220 s | 231 s | +5.0% |
| 27 min webinar, 1080p | Six Macs | 11 min 37 s | 12 min 7 s | +4.3% |

Peak memory on the coordinator was the same with it on and off: 9.1 GB both times
for the webinar.

| Video | Face groups | Pictures | Space for the pictures |
| --- | ---: | ---: | ---: |
| 2.5 min, 1080p | 66 | 168 | 1.4 MB |
| 27 min webinar, 1080p | 486 | 1,248 | 14 MB |
| 15 min lesson, 4K | 64 | 158 | 2.2 MB |

The 4K lesson took 4 min 45 s on six Macs with face capture on. In all three
videos, every moment that was due to be checked for faces was checked, and the
packages passed strict validation. The face files of the 2.5 minute video were
byte-identical on one Mac and on six.

## Is it the same person?

While a build runs, SVP turns each face into a fingerprint to decide whether it
is the same face as in the sample before, then throws the fingerprint away. Two
models were compared on 365 sets of face pictures, each set showing one person in
one recording. That gives 522 pairs of sets that are the same person and 65,908
pairs that are not.

This is a harder test than what SVP does today. It compares people across
different recordings, and SVP only compares faces within one shot.

Each cell is the share of same-person pairs found, followed by the match score
needed. The three columns allow a different number of wrong matches.

| Model and pictures used | No wrong match in this test | 1 wrong in 10,000 | 1 wrong in 1,000 |
| --- | ---: | ---: | ---: |
| **SFace, all pictures** | 93.7% at 0.53 | **96.0% at 0.46** | 98.1% at 0.41 |
| AuraFace, all pictures | 91.0% at 0.50 | 96.0% at 0.45 | 99.0% at 0.37 |
| SFace, best picture only | 86.6% at 0.50 | 92.9% at 0.45 | 96.6% at 0.39 |
| AuraFace, best picture only | 78.7% at 0.48 | 86.4% at 0.42 | 95.4% at 0.34 |
| SFace, best 3 | 93.3% at 0.53 | 95.2% at 0.46 | 97.9% at 0.40 |
| AuraFace, best 3 | 88.9% at 0.49 | 93.9% at 0.45 | 98.9% at 0.36 |
| SFace, best 5 | 94.3% at 0.53 | 96.4% at 0.46 | 97.7% at 0.40 |
| AuraFace, best 5 | 91.0% at 0.50 | 95.6% at 0.45 | 99.0% at 0.37 |

Three pictures do nearly as well as all of them, and SVP keeps up to three.

Two more ways to look at the same test:

| Model and pictures used | Found at 1 wrong in 10,000, averaged per person (48 people) | Best match in another recording is the right person |
| --- | ---: | ---: |
| **SFace, all pictures** | 93.2% | 186 of 187 |
| AuraFace, all pictures | 91.1% | 186 of 187 |
| SFace, best picture only | 94.4% | 186 of 187 |
| AuraFace, best picture only | 87.5% | 186 of 187 |
| SFace, best 3 | 93.1% | 186 of 187 |
| AuraFace, best 3 | 90.9% | 186 of 187 |
| SFace, best 5 | 93.3% | 186 of 187 |
| AuraFace, best 5 | 91.2% | 186 of 187 |

### Small faces

The same test, with all pictures of each person, after shrinking every face to
the size shown.

| Model | Face size | No wrong match in this test | 1 wrong in 10,000 | 1 wrong in 1,000 | Best match right |
| --- | ---: | ---: | ---: | ---: | ---: |
| SFace | 48 px | 89.7% | 94.1% | 96.2% | 183 of 187 |
| AuraFace | 48 px | 77.6% | 90.8% | 97.5% | 186 of 187 |
| SFace | 32 px | 79.9% | 90.4% | 93.5% | 181 of 187 |
| AuraFace | 32 px | 60.3% | 82.2% | 91.0% | 183 of 187 |

SFace was chosen because it holds up better with small faces and with few
pictures, and its file is 38.7 MB against 260.7 MB.

## How large should the saved pictures be?

The best picture of each set, saved, opened again, and matched with SFace. The
study kept a wider border around the face than SVP does, so SVP's files differ
in size.

| Longest side | Format | Average size | 1 wrong in 10,000 | 1 wrong in 1,000 | Best match right |
| ---: | --- | ---: | ---: | ---: | ---: |
| 160 px | JPEG, quality 90 | 6.3 KB | 89.7% | 95.0% | 187 of 187 |
| 160 px | PNG | 29.3 KB | 91.0% | 95.6% | 186 of 187 |
| **256 px** | **JPEG, quality 90** | **11.9 KB** | **91.8%** | **96.2%** | **187 of 187** |
| 256 px | PNG | 61.1 KB | 91.8% | 96.0% | 187 of 187 |
| 384 px | JPEG, quality 90 | 20.7 KB | 92.5% | 96.0% | 186 of 187 |
| 384 px | PNG | 112.6 KB | 92.3% | 96.4% | 186 of 187 |

At 256 px, JPEG matched as well as PNG at a fifth of the size.

## Does it find the faces?

Nobody marked every face by hand. A face counts as real here when at least two of
four detector settings found it, so this shows how the settings agree, not how
many faces were truly missed.

| Face height | Faces | YuNet 2023, 640 px | YuNet 2026, 640 px | YuNet 2026, 1280 px | YuNet 2026, 1920 px |
| --- | ---: | ---: | ---: | ---: | ---: |
| 16 to 24 px | 91 | 3% | 3% | 100% | 100% |
| 24 to 40 px | 371 | 53% | 53% | 97% | 96% |
| 40 to 80 px | 2,433 | 90% | 90% | 97% | 97% |
| 80 px and up | 4,463 | 97% | 97% | 97% | 97% |

The size is the longest side of the frame given to the detector. SVP uses the
2026 version at 1280 px and keeps faces 40 px or taller. Looking at one frame took
about 35 ms.

## Does it keep two people apart?

Within one shot, a face is joined to the same face in the next sample. A wrong
join would mix two people. The table compares how often to look and how strict to
be. A join is "doubtful" when the other model, AuraFace, gave the faces a score
under 0.2. "Extra pieces" are groups that another group of the same person picks
up from, so one person ends up split.

| Looks per second | Rule for joining | Faces | Groups | Extra pieces | Doubtful joins |
| ---: | --- | ---: | ---: | ---: | ---: |
| 5.0 | Position only | 36,426 | 3,709 | 1,395 | 263 |
| 5.0 | Position and match of 0.2 | 36,426 | 3,837 | 1,461 | 197 |
| 5.0 | Position and match of 0.3 | 36,426 | 3,970 | 1,494 | 154 |
| 5.0 | Position and match of 0.4 | 36,426 | 4,169 | 1,544 | 103 |
| 1.7 | Position only | 12,120 | 2,711 | 1,204 | 140 |
| 1.7 | Position and match of 0.2 | 12,120 | 2,751 | 1,222 | 112 |
| 1.7 | Position and match of 0.3 | 12,120 | 2,826 | 1,243 | 80 |
| **1.7** | **Position and match of 0.4** | **12,120** | **2,934** | **1,266** | **46** |
| 1.0 | Position only | 7,282 | 2,209 | 953 | 90 |
| 1.0 | Position and match of 0.2 | 7,282 | 2,244 | 967 | 70 |
| 1.0 | Position and match of 0.3 | 7,282 | 2,292 | 982 | 50 |
| 1.0 | Position and match of 0.4 | 7,282 | 2,362 | 1,000 | 29 |

The bold row uses the sampling rate and match score SVP uses. All 46 of its
doubtful joins were checked by eye: none was a clear mix-up, and 2 were too blurry
to judge. The cost is that one person is often split into several groups, most of
all in crowds.

## The models

| Model | Job | Size |
| --- | --- | ---: |
| YuNet (2026) | Finds faces | 229,738 bytes |
| SFace | Compares faces during the build | 38,696,353 bytes |

The finished code was compared with the study's version on 300 pictures and found
the same faces in all 300.
