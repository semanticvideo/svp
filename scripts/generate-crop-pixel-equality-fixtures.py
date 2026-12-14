#!/usr/bin/env python3
"""Generate the entity-crop pixel-equality fixture media and manifests.

Development tooling, not an SVP runtime dependency. It writes three tiny
synthetic MP4 sources whose every frame carries its own frame number in its
pixels, then replays the builder's two frame-sampling transforms on them and
records which source frame each transform actually delivers:

- the visual entity tracker's fps-filtered window decode
  (packages/svp-vision/src/visual_entity_frame_decoder.cpp), and
- OCR's single-frame sample seek
  (packages/svp-vision/src/canonical_frame_input.cpp, decode_frame_at), which
  the OCR evidence crop seek replays
  (packages/svp-vision/src/evidence_crop_work.cpp, run_crop_extract).

Fixtures:

- vfr_irregular_pts: irregular source PTS, so requested sample times and the
  PTS of the frame each transform delivers disagree.
- nonaligned_seek_long_gop: constant NONALIGNED_RATE, requested times fall
  between frames, and frame 0 is the only keyframe, so the second tracking
  window's seek and its owned frames lie far past it.
- failed_overlap_window: the first tracking window's decode fails, so the
  fold hands the overlap's frames to the second window.

Usage:
  scripts/generate-crop-pixel-equality-fixtures.py [--ffmpeg PATH]
      [--ffprobe PATH] [--output-dir DIR]

FFmpeg resolution matches the CLI's: the installed SVP runtime bundle's
pinned FFmpeg is used when present, otherwise ffmpeg/ffprobe from PATH.
"""

import argparse
import hashlib
import json
import re
import shutil
import subprocess
import sys
from fractions import Fraction
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_OUTPUT_DIR = (
    REPO_ROOT / "packages/svp-vision/tests/fixtures/crop_pixel_equality"
)
RUNTIME_BUNDLE_BIN = Path.home() / ".local/libexec/svp/runtime/bin"
MANIFEST_SCHEMA = "svp.fixture.crop_pixel_equality/1"

# Builder policy mirrored here so the manifest can state the transforms it
# replays. Owners: kCanonicalLongestDisplayDimension in
# packages/svp-media/include/svp/media/canonical_raster.hpp and the medium
# (default) policy in packages/svp-vision/include/svp/vision/
# visual_tracking_quality.hpp.
CANONICAL_LONGEST_DISPLAY_DIMENSION = 640
TRACKING_QUALITY = "medium"
TRACKING_SAMPLE_INTERVAL_US = 333_333
TRACKING_WINDOW_DURATION_US = 20_000_000
TRACKING_WINDOW_OVERLAP_US = 1_000_000
# kOcrMaxFrameDimension: OCR decodes at source size up to this edge.
OCR_MAX_FRAME_DIMENSION = 1920

# Source raster shared by every fixture. 16:9 at 128x72 maps to an exact 5x
# canonical raster (640x360), keeps the media small, and stays under the OCR
# cap, so OCR samples and OCR evidence crops both use the stored source raster.
SOURCE_WIDTH = 128
SOURCE_HEIGHT = 72
CANONICAL_SCALE = CANONICAL_LONGEST_DISPLAY_DIMENSION // max(SOURCE_WIDTH, SOURCE_HEIGHT)

# Identity band: two rows of 16 cells across the top of every frame. Row 0 is
# a 2-cell sync prefix, the 12-bit frame number (MSB first) and a 2-cell sync
# suffix; row 1 is its complement, so a decode is accepted only when every
# cell pair disagrees. 12 bits cover every frame these fixtures can hold.
IDENTITY_BITS = 12
BAND_COLUMNS = 16
BAND_CELL_PX = SOURCE_WIDTH // BAND_COLUMNS
BAND_HEIGHT_PX = 2 * BAND_CELL_PX
SYNC_PREFIX = (1, 0)
SYNC_SUFFIX = (0, 1)

# Moving panel: the entity a spatial crop targets. A 6x3 grid of 8 px cells:
# rows 0 and 1 hold identity bits 11..6 and 5..0, row 2 the complement of
# their XOR. Its origin moves every frame by whole source pixels, so its
# canonical box is integral. The spans keep it inside the body with
# PANEL_MARGIN_PX on every side.
PANEL_COLUMNS = 6
PANEL_ROWS = 3
PANEL_CELL_PX = 8
PANEL_WIDTH_PX = PANEL_COLUMNS * PANEL_CELL_PX
PANEL_HEIGHT_PX = PANEL_ROWS * PANEL_CELL_PX
PANEL_MARGIN_PX = 4
PANEL_X_MIN = PANEL_MARGIN_PX
PANEL_X_STEP = 4
PANEL_X_SPAN = SOURCE_WIDTH - PANEL_WIDTH_PX - 2 * PANEL_MARGIN_PX
PANEL_Y_MIN = BAND_HEIGHT_PX + PANEL_MARGIN_PX
PANEL_Y_STEP = 1
PANEL_Y_SPAN = SOURCE_HEIGHT - PANEL_Y_MIN - PANEL_HEIGHT_PX - PANEL_MARGIN_PX

# Body background cycles through 12 well-separated colors, so any two frames
# fewer than 12 apart differ at every body pixel, not only in the code cells.
PALETTE = (
    (200, 60, 60), (60, 160, 60), (60, 80, 200), (200, 180, 40),
    (160, 60, 180), (40, 170, 170), (220, 120, 40), (120, 120, 120),
    (100, 200, 120), (200, 100, 150), (90, 60, 30), (150, 150, 220),
)
CELL_ON = (255, 255, 255)
CELL_OFF = (0, 0, 0)
# A cell reads as 1 when the mean luma of its central half exceeds the
# midpoint of the on/off levels. The central half keeps sampling away from
# chroma-subsampling and block-edge bleed at any scale.
CELL_LUMA_THRESHOLD = 128

# Constant-quantizer MPEG-4 Part 2 is available in the pinned LGPL FFmpeg,
# bit-exact and single-threaded, so the generator reproduces identical bytes.
ENCODER_QUANTIZER = 12

# vfr_irregular_pts: one 7-frame cycle of irregular intervals in 1/60000 s
# ticks (16.7, 66.7, 33.4, 116.7, 25, 50.1 and 91.7 ms). 60000 keeps the
# timebase inside MPEG-4 Part 2's 16-bit time resolution and makes most PTS
# non-integral microseconds.
VFR_TIMEBASE_DEN = 60000
VFR_INTERVALS_TICKS = (1001, 4000, 2002, 7000, 1500, 3003, 5500)
VFR_CYCLES = 15

# nonaligned_seek_long_gop: half-NTSC rate. 315 frames (21.021 s) reach past
# the second tracking window's start (19 s), which lands between frames. The
# GOP spans the whole clip, so frame 0 is the only keyframe and every seek
# and owned frame of the second window decodes from it; the manifest records
# the computed distances.
NONALIGNED_RATE = Fraction(15000, 1001)
NONALIGNED_FRAMES = 315
NONALIGNED_GOP = NONALIGNED_FRAMES

# failed_overlap_window: 5 fps for 22 s gives two tracking windows. A
# keyframe is forced at the second window's start and every packet before it
# is zeroed, so only the first window reads damaged data.
FAILED_RATE = 5
FAILED_FRAMES = 110
FAILED_TIMESCALE = 10000


def seconds(us):
    # Same text the decoders pass to -ss and -t.
    return f"{us // 1_000_000}.{us % 1_000_000:06d}"


def pts_to_us(pts, timebase):
    # RC2 section 7 rules 9-11: exact rational, round half to even.
    return round(pts * timebase * 1_000_000)


def band_bits(identity):
    bits = [(identity >> shift) & 1 for shift in range(IDENTITY_BITS - 1, -1, -1)]
    row0 = list(SYNC_PREFIX) + bits + list(SYNC_SUFFIX)
    return row0, [1 - bit for bit in row0]


def panel_bits(identity):
    bits = [(identity >> shift) & 1 for shift in range(IDENTITY_BITS - 1, -1, -1)]
    row0, row1 = bits[:PANEL_COLUMNS], bits[PANEL_COLUMNS:]
    return [row0, row1, [1 - (a ^ b) for a, b in zip(row0, row1)]]


def panel_origin(identity):
    x = PANEL_X_MIN + (identity * PANEL_X_STEP) % PANEL_X_SPAN
    y = PANEL_Y_MIN + (identity * PANEL_Y_STEP) % PANEL_Y_SPAN
    return x, y


def panel_box(identity, scale):
    x, y = panel_origin(identity)
    return [x * scale, y * scale, (x + PANEL_WIDTH_PX) * scale,
            (y + PANEL_HEIGHT_PX) * scale]


def render_frame(identity):
    def run(color, count):
        return bytes(color) * count

    def cells(bits, size):
        return b"".join(run(CELL_ON if bit else CELL_OFF, size) for bit in bits)

    row0, row1 = band_bits(identity)
    out = bytearray(cells(row0, BAND_CELL_PX) * BAND_CELL_PX)
    out += cells(row1, BAND_CELL_PX) * BAND_CELL_PX
    background = PALETTE[identity % len(PALETTE)]
    px, py = panel_origin(identity)
    panel_rows = [
        run(background, px) + cells(bits, PANEL_CELL_PX)
        + run(background, SOURCE_WIDTH - px - PANEL_WIDTH_PX)
        for bits in panel_bits(identity)
    ]
    plain = run(background, SOURCE_WIDTH)
    for y in range(BAND_HEIGHT_PX, SOURCE_HEIGHT):
        inside = py <= y < py + PANEL_HEIGHT_PX
        out += panel_rows[(y - py) // PANEL_CELL_PX] if inside else plain
    return bytes(out)


def read_cell(raw, width, height, left, top, size):
    # left/top/size are source pixels; sample the central half at the
    # decoded raster's scale.
    sx, sy = width / SOURCE_WIDTH, height / SOURCE_HEIGHT
    x0, x1 = int((left + size / 4) * sx), int((left + 3 * size / 4) * sx)
    y0, y1 = int((top + size / 4) * sy), int((top + 3 * size / 4) * sy)
    total = count = 0
    for y in range(y0, y1):
        base = (y * width + x0) * 3
        for i in range(base, base + (x1 - x0) * 3, 3):
            total += 299 * raw[i] + 587 * raw[i + 1] + 114 * raw[i + 2]
            count += 1
    return 1 if total / (count * 1000) > CELL_LUMA_THRESHOLD else 0


def decode_identity(raw, width, height):
    """Frame number from the identity band and the panel, or None."""
    rows = [[read_cell(raw, width, height, c * BAND_CELL_PX, r * BAND_CELL_PX,
                       BAND_CELL_PX) for c in range(BAND_COLUMNS)]
            for r in range(2)]
    if any(a == b for a, b in zip(rows[0], rows[1])):
        return None
    if tuple(rows[0][:2]) != SYNC_PREFIX or tuple(rows[0][-2:]) != SYNC_SUFFIX:
        return None
    identity = int("".join(map(str, rows[0][2:-2])), 2)
    px, py = panel_origin(identity)
    panel = [[read_cell(raw, width, height, px + c * PANEL_CELL_PX,
                        py + r * PANEL_CELL_PX, PANEL_CELL_PX)
              for c in range(PANEL_COLUMNS)] for r in range(PANEL_ROWS)]
    return identity if panel == panel_bits(identity) else None


def resolve_tool(name, explicit):
    if explicit:
        return Path(explicit), "explicit"
    bundled = RUNTIME_BUNDLE_BIN / name
    if bundled.is_file():
        return bundled, "svp_runtime_bundle"
    found = shutil.which(name)
    if not found:
        sys.exit(f"{name} not found in the runtime bundle or on PATH")
    return Path(found), "PATH"


def ffprobe_json(ffprobe, source, *arguments):
    result = subprocess.run(
        [str(ffprobe), "-v", "error", *arguments, "-of", "json", str(source)],
        check=True, capture_output=True, text=True)
    return json.loads(result.stdout)


def encode(ffmpeg, output, frame_count, input_rate, extra_filter, codec_args):
    command = [
        str(ffmpeg), "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24",
        "-s", f"{SOURCE_WIDTH}x{SOURCE_HEIGHT}", "-framerate", input_rate,
        "-i", "pipe:0",
    ]
    if extra_filter:
        command += ["-vf", extra_filter]
    command += [
        "-fps_mode", "passthrough", "-c:v", "mpeg4", "-q:v",
        str(ENCODER_QUANTIZER), "-bf", "0", "-threads", "1",
        "-pix_fmt", "yuv420p", *codec_args, "-map_metadata", "-1",
        "-flags", "+bitexact", "-fflags", "+bitexact", "-y", str(output),
    ]
    process = subprocess.Popen(command, stdin=subprocess.PIPE)
    for identity in range(frame_count):
        process.stdin.write(render_frame(identity))
    process.stdin.close()
    if process.wait() != 0:
        sys.exit(f"encoding {output.name} failed")
    return command


def zero_packets_before(ffprobe, source, timebase, end_us):
    packets = ffprobe_json(ffprobe, source, "-select_streams", "v:0",
                           "-show_entries", "packet=pts,pos,size")["packets"]
    zeroed = []
    with source.open("r+b") as handle:
        for packet in packets:
            if pts_to_us(int(packet["pts"]), timebase) >= end_us:
                continue
            handle.seek(int(packet["pos"]))
            handle.write(bytes(int(packet["size"])))
            zeroed.append(int(packet["pts"]))
    return zeroed


def tracking_plan(duration_us):
    # make_visual_entity_sampling_plan (visual_entity_sampling.cpp).
    interval = TRACKING_SAMPLE_INTERVAL_US
    advance = TRACKING_WINDOW_DURATION_US - TRACKING_WINDOW_OVERLAP_US
    last_decodable = duration_us - (interval // 2 + interval % 2)
    windows, start = [], 0
    while start < duration_us:
        end = start + min(duration_us - start, TRACKING_WINDOW_DURATION_US)
        stop = min(end, last_decodable)
        timestamps, t = [], start
        while t <= stop:
            timestamps.append(t)
            if stop - t < interval:
                break
            t += interval
        if timestamps:
            windows.append({"start_us": start, "end_us": end,
                            "timestamps_us": timestamps})
        if end == duration_us:
            break
        start += advance
    return windows


def tracker_command(ffmpeg, source, timestamps, width, height):
    # decode_visual_entity_window (visual_entity_frame_decoder.cpp:111-118).
    start = timestamps[0]
    step = timestamps[1] - timestamps[0] if len(timestamps) > 1 else 0
    duration = timestamps[-1] - start + step if step else 1
    rate = 1_000_000 / step if step else 1.0
    return [str(ffmpeg), "-v", "error", "-ss", seconds(start), "-i", str(source),
            "-t", seconds(duration), "-vf", f"fps={rate:.12g},scale={width}:{height}",
            "-frames:v", str(len(timestamps)), "-f", "rawvideo", "-pix_fmt",
            "rgb24", "pipe:1"]


def ocr_command(ffmpeg, source, seek_us, width, height):
    # decode_frame_at (canonical_frame_input.cpp:78-96).
    return [str(ffmpeg), "-v", "error", "-ss", seconds(seek_us), "-i", str(source),
            "-vf", f"scale={width}:{height}", "-vframes", "1", "-f", "rawvideo",
            "-pix_fmt", "rgb24", "pipe:1"]


def portable(command, ffmpeg, source):
    return ["{ffmpeg}" if part == str(ffmpeg) else
            "{source}" if part == str(source) else part for part in command]


def stderr_tail(stderr, lines=3):
    # Pointer addresses change per run; drop them and repeated lines so the
    # manifest is reproducible.
    seen = []
    for line in stderr.decode(errors="replace").splitlines():
        line = re.sub(r" @ 0x[0-9a-f]+", "", line).rstrip()
        if line and line not in seen:
            seen.append(line)
    return seen[-lines:]


def split_frames(raw, width, height):
    size = width * height * 3
    return [raw[i:i + size] for i in range(0, len(raw) - size + 1, size)]


def replay_tracker(ffmpeg, source, windows, canonical, identity_pts_us):
    """Run each window's exact decoder command and fold ownership."""
    width, height = canonical
    replays, previous_end = [], -1
    for index, window in enumerate(windows):
        timestamps = window["timestamps_us"]
        command = tracker_command(ffmpeg, source, timestamps, width, height)
        result = subprocess.run(command, capture_output=True)
        frames = split_frames(result.stdout, width, height)
        decoded = len(frames) == len(timestamps)
        # visual_entity_window.cpp:249-259: a nonzero exit, any short read or
        # fewer than two frames fails the window before tracking.
        tracked = result.returncode == 0 and decoded and len(frames) >= 2
        ordinals = []
        for ordinal, requested in enumerate(timestamps):
            identity = (decode_identity(frames[ordinal], width, height)
                        if ordinal < len(frames) else None)
            ordinals.append({
                "ordinal": ordinal,
                "requested_us": requested,
                "decoded_identity": identity,
                "decoded_source_pts_us": identity_pts_us.get(identity),
                # Fold rule: a tracked window emits regions strictly after the
                # previous tracked window's end (visual_entity_window_fold.cpp
                # :156-162, visual_entity_window_assembler.cpp:386).
                "owned": tracked and requested > previous_end,
            })
        replays.append({
            "window_index": index,
            "start_us": window["start_us"],
            "end_us": window["end_us"],
            "frame_count": len(timestamps),
            "command": portable(command, ffmpeg, source),
            "observed": {
                "exit_status": result.returncode,
                "frames_read": len(frames),
                "stderr_tail": stderr_tail(result.stderr),
                "status": "tracked" if tracked else "decode_failed",
            },
            "emit_after_us": previous_end,
            "ordinals": ordinals,
        })
        if tracked:
            previous_end = window["end_us"]
    return replays


def owned_if_all_tracked(windows, window_index, requested):
    previous_end = windows[window_index - 1]["end_us"] if window_index else -1
    return requested > previous_end


def replay_ocr(ffmpeg, source, seeks, raster, identity_pts_us):
    width, height = raster
    samples = []
    for seek in seeks:
        command = ocr_command(ffmpeg, source, seek, width, height)
        result = subprocess.run(command, capture_output=True)
        frames = split_frames(result.stdout, width, height)
        identity = (decode_identity(frames[0], width, height)
                    if result.returncode == 0 and frames else None)
        samples.append({"seek_us": seek, "exit_status": result.returncode,
                        "decoded_identity": identity,
                        "decoded_source_pts_us": identity_pts_us.get(identity)})
    return samples


def probe_media(ffprobe, source):
    stream = ffprobe_json(
        ffprobe, source, "-select_streams", "v:0", "-show_entries",
        "stream=codec_name,profile,pix_fmt,width,height,time_base,r_frame_rate,"
        "avg_frame_rate,start_pts,duration_ts,duration,nb_frames,has_b_frames:"
        "format=format_name,duration,size")
    packets = ffprobe_json(ffprobe, source, "-select_streams", "v:0",
                           "-show_entries", "packet=pts,dts,duration,flags")["packets"]
    return stream, packets


def verify_source_frames(ffmpeg, ffprobe, source):
    """Decode every frame at source size and pair it with its decoded PTS."""
    frames = ffprobe_json(ffprobe, source, "-select_streams", "v:0",
                          "-show_entries", "frame=pts,key_frame,pict_type")["frames"]
    result = subprocess.run(
        [str(ffmpeg), "-v", "error", "-i", str(source), "-fps_mode", "passthrough",
         "-f", "rawvideo", "-pix_fmt", "rgb24", "pipe:1"], capture_output=True)
    raw = split_frames(result.stdout, SOURCE_WIDTH, SOURCE_HEIGHT)
    if len(raw) != len(frames):
        sys.exit(f"{source.name}: ffmpeg decoded {len(raw)} frames, ffprobe {len(frames)}")
    return {int(frame["pts"]): decode_identity(pixels, SOURCE_WIDTH, SOURCE_HEIGHT)
            for frame, pixels in zip(frames, raw)}


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def compact(value, indent=0):
    """JSON with one line per table row, so per-frame tables stay readable."""
    pad, inner = "  " * indent, "  " * (indent + 1)
    if isinstance(value, dict) and value and not all(
            isinstance(v, (str, int, float, bool, type(None))) or
            (isinstance(v, list) and all(not isinstance(x, (dict, list)) for x in v))
            for v in value.values()):
        items = [f"{inner}{json.dumps(k)}: {compact(v, indent + 1)}"
                 for k, v in value.items()]
        return "{\n" + ",\n".join(items) + "\n" + pad + "}"
    if isinstance(value, list) and any(isinstance(x, (dict, list)) for x in value):
        items = [f"{inner}{compact(x, indent + 1)}" for x in value]
        return "[\n" + ",\n".join(items) + "\n" + pad + "]"
    return json.dumps(value, separators=(", ", ": "))


def build_fixture(spec, ffmpeg, ffprobe, tool_facts, output_dir):
    source = output_dir / f"{spec['name']}.mp4"
    encode_command = encode(ffmpeg, source, spec["frame_count"], spec["input_rate"],
                            spec.get("filter"), spec["codec_args"])
    stream_probe, packets = probe_media(ffprobe, source)
    stream = stream_probe["streams"][0]
    timebase = Fraction(stream["time_base"])
    zeroed = []
    if spec.get("zero_before_us") is not None:
        zeroed = zero_packets_before(ffprobe, source, timebase, spec["zero_before_us"])

    decoded_by_pts = verify_source_frames(ffmpeg, ffprobe, source)
    frames, identity_pts_us = [], {}
    for index, packet in enumerate(packets):
        pts = int(packet["pts"])
        pts_us = pts_to_us(pts, timebase)
        identity = decoded_by_pts.get(pts)
        if identity is not None and identity != index:
            sys.exit(f"{source.name}: frame {index} decoded as identity {identity}")
        if identity is None and pts not in zeroed:
            sys.exit(f"{source.name}: frame {index} identity did not verify")
        identity_pts_us[index] = pts_us
        row = {"index": index, "pts": pts, "pts_us": pts_us,
               "keyframe": "K" in packet["flags"],
               "identity_verified": identity == index}
        if zeroed:
            row["payload_zeroed"] = pts in zeroed
        frames.append(row)

    duration_us = pts_to_us(int(stream["duration_ts"]), timebase)
    width, height = SOURCE_WIDTH, SOURCE_HEIGHT
    scale = CANONICAL_SCALE
    canonical = (width * scale, height * scale)
    windows = tracking_plan(duration_us)
    tracker = replay_tracker(ffmpeg, source, windows, canonical, identity_pts_us)
    for replay in tracker:
        for row in replay["ordinals"]:
            row["owned_if_all_windows_tracked"] = owned_if_all_tracked(
                windows, replay["window_index"], row["requested_us"])
    ocr_seeks = sorted({t for w in windows for t in w["timestamps_us"]
                        if t >= spec.get("ocr_seek_from_us", 0)})
    ocr = replay_ocr(ffmpeg, source, ocr_seeks, (width, height), identity_pts_us)
    ocr_by_seek = {s["seek_us"]: s["decoded_identity"] for s in ocr}
    for replay in tracker:
        for row in replay["ordinals"]:
            seek_identity = ocr_by_seek.get(row["requested_us"])
            row["ocr_seek_identity_at_requested_us"] = seek_identity
    owners = {}
    for replay in tracker:
        for row in replay["ordinals"]:
            if row["owned"]:
                owners[row["requested_us"]] = (replay["window_index"], row)

    keyframes = [f["index"] for f in frames if f["keyframe"]]
    evidence = {
        "ffprobe_commands": [
            "ffprobe -v error -select_streams v:0 -show_entries stream=codec_name,"
            "profile,pix_fmt,width,height,time_base,r_frame_rate,avg_frame_rate,"
            "start_pts,duration_ts,duration,nb_frames,has_b_frames:format="
            "format_name,duration,size -of json {source}",
            "ffprobe -v error -select_streams v:0 -show_entries "
            "packet=pts,dts,duration,flags -of json {source}",
            "ffprobe -v error -select_streams v:0 -show_entries "
            "frame=pts,key_frame,pict_type -of json {source}",
        ],
        "stream": stream,
        "format": stream_probe["format"],
        "packet_count": len(packets),
        "pts_equals_dts": all(p["pts"] == p["dts"] for p in packets),
        "keyframe_indices": keyframes,
        "decodable_frames": len(decoded_by_pts),
        "identity_verified_frames": sum(f["identity_verified"] for f in frames),
    }
    manifest = {
        "schema": MANIFEST_SCHEMA,
        "fixture": spec["name"],
        "media": source.name,
        "media_sha256": sha256(source),
        "media_bytes": source.stat().st_size,
        "risk": spec["risk"],
        "generator": {
            "script": "scripts/generate-crop-pixel-equality-fixtures.py",
            "ffmpeg": tool_facts["ffmpeg"],
            "ffprobe": tool_facts["ffprobe"],
            "encode_command": portable(encode_command, ffmpeg, source),
            "encode_filter_note": spec.get("filter_note"),
            "post_encode": spec.get("post_encode"),
        },
        "rasters": {
            "source": [width, height],
            "canonical": list(canonical),
            "canonical_scale_from_source": scale,
            "ocr": [width, height],
            "ocr_note": "Source edges are at most kOcrMaxFrameDimension "
                        f"({OCR_MAX_FRAME_DIMENSION}), so OCR samples and OCR "
                        "evidence crops use the stored source raster.",
        },
        "timing": {
            "timebase": [timebase.numerator, timebase.denominator],
            "duration_ts": int(stream["duration_ts"]),
            "duration_us": duration_us,
            "pts_us_rule": "pts * timebase * 1e6, exact rational, round half to even",
        },
        "codec": {
            "codec_name": stream["codec_name"],
            "profile": stream.get("profile"),
            "pix_fmt": stream["pix_fmt"],
            "b_frames": stream.get("has_b_frames"),
            "gop": spec["gop_note"],
            "keyframe_indices": keyframes,
        },
        "identity_encoding": {
            "source_raster": [SOURCE_WIDTH, SOURCE_HEIGHT],
            "identity_bits": IDENTITY_BITS,
            "identity_is_source_frame_index": True,
            "band": {
                "rows": 2, "columns": BAND_COLUMNS, "cell_px": BAND_CELL_PX,
                "row0": "sync [1,0] + identity bits MSB first + sync [0,1]",
                "row1": "bitwise complement of row0",
            },
            "panel": {
                "columns": PANEL_COLUMNS, "rows": PANEL_ROWS,
                "cell_px": PANEL_CELL_PX,
                "size_px": [PANEL_WIDTH_PX, PANEL_HEIGHT_PX],
                "origin_x": f"{PANEL_X_MIN} + (identity * {PANEL_X_STEP}) mod {PANEL_X_SPAN}",
                "origin_y": f"{PANEL_Y_MIN} + (identity * {PANEL_Y_STEP}) mod {PANEL_Y_SPAN}",
                "row0": "identity bits 11..6", "row1": "identity bits 5..0",
                "row2": "complement of row0 XOR row1",
            },
            "cell_on_rgb": list(CELL_ON), "cell_off_rgb": list(CELL_OFF),
            "read_rule": "mean BT.601 luma of the cell's central half (scaled "
                         f"to the decoded raster) > {CELL_LUMA_THRESHOLD} reads 1; "
                         "accept only if band rows are complementary, syncs "
                         "match and the panel at the decoded identity's origin "
                         "matches",
            "body_rgb_palette": [list(c) for c in PALETTE],
            "body_rule": "pixels below the band outside the panel use "
                         "body_rgb_palette[identity mod 12]",
        },
        "tracking_policy": {
            "quality": TRACKING_QUALITY,
            "sample_interval_us": TRACKING_SAMPLE_INTERVAL_US,
            "window_duration_us": TRACKING_WINDOW_DURATION_US,
            "window_overlap_us": TRACKING_WINDOW_OVERLAP_US,
            "plan_source": "make_visual_entity_sampling_plan over timing.duration_us",
        },
        "cases": spec["cases"](tracker, ocr, owners, frames),
        "ffprobe_evidence": evidence,
        "tracker_replay": tracker,
        "ocr_replay": {
            "path": "decode_frame_at single-frame seek at the OCR raster; the "
                    "OCR evidence crop seek (run_crop_extract) uses the same "
                    "-ss value on the same source raster",
            "command": [("{seek_seconds}" if i == 4 else part) for i, part in
                        enumerate(portable(ocr_command(ffmpeg, source, 0, width, height),
                                           ffmpeg, source))],
            "seek_times_note": spec.get("ocr_note",
                                        "Seek times are the tracker's requested "
                                        "times, supplied to OCR through its "
                                        "diagnostic timestamp override."),
            "samples": ocr,
        },
        "frames": frames,
    }
    (output_dir / f"{spec['name']}.manifest.json").write_text(compact(manifest) + "\n")
    return manifest


def disagreements(tracker):
    rows = []
    for replay in tracker:
        for row in replay["ordinals"]:
            if not row["owned"]:
                continue
            requested = row["requested_us"]
            rows.append({
                "window_index": replay["window_index"],
                "ordinal": row["ordinal"],
                "requested_us": requested,
                "tracker_identity": row["decoded_identity"],
                "tracker_source_pts_us": row["decoded_source_pts_us"],
                "ocr_seek_identity": row["ocr_seek_identity_at_requested_us"],
            })
    return rows


def vfr_cases(tracker, ocr, owners, frames):
    rows = disagreements(tracker)
    pts_mismatch = [r for r in rows if r["tracker_source_pts_us"] != r["requested_us"]]
    path_mismatch = [r for r in rows if r["tracker_identity"] != r["ocr_seek_identity"]]
    return [
        {
            "case": "spatial_crop_vfr",
            "path": "tracker window replay",
            "targets": "every owned (window_index, ordinal) in tracker_replay",
            "expectation": "Replay window window_index's command and take output "
                           "ordinal; the crop at any canonical box equals the "
                           "evidence frame at that box. Inside panel_box_canonical "
                           "the crop reads decoded_identity. The frame's source PTS "
                           "is decoded_source_pts_us, not requested_us.",
            "requested_vs_source_pts_disagree": len(pts_mismatch),
            "owned_ordinals": len(rows),
        },
        {
            "case": "text_crop_vfr",
            "path": "OCR sample seek replay",
            "targets": "every sample in ocr_replay",
            "expectation": "Seek -ss seek_us at the OCR raster; the crop equals "
                           "the OCR sample at the same box and reads "
                           "decoded_identity, which is not the tracker identity "
                           "at the same requested time where they differ.",
            "tracker_vs_ocr_identity_disagree": len(path_mismatch),
            "disagreeing_requested_us": [r["requested_us"] for r in path_mismatch],
        },
    ]


def nonaligned_cases(tracker, ocr, owners, frames):
    rows = disagreements(tracker)
    path_mismatch = [r for r in rows if r["tracker_identity"] != r["ocr_seek_identity"]]
    second = tracker[1]
    start = second["start_us"]
    keyframes = [f for f in frames if f["keyframe"]]

    def keyframe_before(pts_us):
        return max((f for f in keyframes if f["pts_us"] <= pts_us),
                   key=lambda f: f["pts_us"])

    before = max((f for f in frames if f["pts_us"] <= start), key=lambda f: f["pts_us"])
    after = min((f for f in frames if f["pts_us"] > start), key=lambda f: f["pts_us"])
    seek_key = keyframe_before(start)
    owned = []
    for row in second["ordinals"]:
        if not row["owned"]:
            continue
        pts_us = row["decoded_source_pts_us"]
        key = keyframe_before(pts_us)
        owned.append({"ordinal": row["ordinal"], "requested_us": row["requested_us"],
                      "decoded_identity": row["decoded_identity"],
                      "decoded_source_pts_us": pts_us,
                      "nearest_prior_keyframe": key["index"],
                      "us_past_nearest_prior_keyframe": pts_us - key["pts_us"],
                      "panel_box_canonical": panel_box(row["decoded_identity"],
                                                       CANONICAL_SCALE)})
    return [
        {
            "case": "spatial_crop_off_keyframe_window",
            "path": "tracker window replay",
            "window_index": 1,
            "seek": seconds(start),
            "seek_between_frames": [before["index"], after["index"]],
            "keyframe_indices": [f["index"] for f in keyframes],
            "seek_nearest_prior_keyframe": seek_key["index"],
            "seek_us_past_nearest_prior_keyframe": start - seek_key["pts_us"],
            "owned_ordinals": owned,
            "expectation": f"Window 1 seeks -ss {seconds(start)}, between frames "
                           f"{before['index']} and {after['index']} and "
                           f"{start - seek_key['pts_us']} us past keyframe "
                           f"{seek_key['index']}, the nearest keyframe at or before "
                           "it, so its decode runs from that keyframe through every "
                           "frame up to its owned ordinals. Replaying it from its "
                           "start yields decoded_identity at each owned ordinal; "
                           "the crop equals the evidence frame pixels.",
        },
        {
            "case": "tracker_vs_seek_between_frames",
            "path": "tracker window replay versus OCR sample seek",
            "expectation": "Requested times lie between frames, so the fps "
                           "filter and an independent -ss seek can deliver "
                           "different source frames for the same requested time. "
                           "A spatial crop must never use the seek path.",
            "tracker_vs_ocr_identity_disagree": len(path_mismatch),
            "owned_ordinals": len(rows),
            "disagreeing_requested_us": [r["requested_us"] for r in path_mismatch],
        },
    ]


def failed_cases(tracker, ocr, owners, frames):
    first, second = tracker[0], tracker[1]
    handed = [r for r in second["ordinals"]
              if r["owned"] and not r["owned_if_all_windows_tracked"]]
    zeroed_last = max(f["index"] for f in frames if f["payload_zeroed"])
    read_identities = [r["decoded_identity"] for r in first["ordinals"]
                       [:first["observed"]["frames_read"]]]
    return [
        {
            "case": "spatial_crop_after_failed_window",
            "path": "tracker window replay",
            "failed_window": {
                "window_index": 0, "start_us": first["start_us"],
                "end_us": first["end_us"], "observed": first["observed"],
                "why": f"Every packet with PTS before 19 s (frames 0-{zeroed_last}, "
                       "including the keyframe at 0) has its payload zeroed after "
                       "encoding. Window 0 seeks -ss 0.000000, so it decodes only "
                       "damaged packets until the keyframe forced at 19 s. The fps "
                       "filter's first output is therefore a frame after 19 s: the "
                       f"pipe delivers {first['observed']['frames_read']} of "
                       f"{first['frame_count']} planned frames (identities "
                       f"{read_identities}), and FFmpeg exits "
                       f"{first['observed']['exit_status']} because the decode "
                       "error rate exceeds its default maximum (stderr_tail). "
                       "Either the short read or the nonzero exit marks the "
                       "window decode_failed (visual_entity_window.cpp:249-259), "
                       "and the fold skips it without advancing the ownership "
                       "boundary (visual_entity_window_fold.cpp:156-162).",
            },
            "neighbour_window": {
                "window_index": 1, "start_us": second["start_us"],
                "end_us": second["end_us"], "observed": second["observed"],
                "why": "Window 1 seeks -ss 19.000000 onto the forced keyframe "
                       f"and exits {second['observed']['exit_status']} with "
                       f"{second['observed']['frames_read']} of "
                       f"{second['frame_count']} frames. Its 'header damaged' "
                       "lines come from FFmpeg probing the start of the file "
                       "when it opens the input; opening the file with "
                       "-frames:v 0 logs the same lines.",
            },
            "ownership": "With window 0 failed the boundary stays at -1, so "
                         "window 1 owns all of its ordinals, including the "
                         "overlap ordinals at or before 20 s that window 0 "
                         "would own had it tracked.",
            "handed_over": [{"window_index": 1, "ordinal": r["ordinal"],
                             "requested_us": r["requested_us"],
                             "decoded_identity": r["decoded_identity"],
                             "decoded_source_pts_us": r["decoded_source_pts_us"],
                             "panel_box_canonical": panel_box(r["decoded_identity"], CANONICAL_SCALE)}
                            for r in handed],
            "expectation": "A crop for a handed-over region replays window 1 at "
                           "the listed ordinal, never window 0 and never a "
                           "window recomputed from the requested time; its "
                           "pixels equal the evidence frame and read "
                           "decoded_identity.",
        },
    ]


FIXTURES = [
    {
        "name": "vfr_irregular_pts",
        "risk": "variable frame rate: irregular source PTS, so requested "
                "sample times and the delivered frames' PTS disagree",
        "frame_count": len(VFR_INTERVALS_TICKS) * VFR_CYCLES,
        "input_rate": str(VFR_TIMEBASE_DEN),
        "filter": None,  # set below from VFR_INTERVALS_TICKS
        "codec_args": ["-enc_time_base", f"1/{VFR_TIMEBASE_DEN}",
                       "-video_track_timescale", str(VFR_TIMEBASE_DEN),
                       "-g", str(len(VFR_INTERVALS_TICKS) * VFR_CYCLES)],
        "gop_note": "single keyframe at frame 0",
        "cases": vfr_cases,
    },
    {
        "name": "nonaligned_seek_long_gop",
        "risk": f"nonaligned seek: constant {NONALIGNED_RATE.numerator}/"
                f"{NONALIGNED_RATE.denominator} rate, requested times between "
                "frames, and frame 0 as the only keyframe, so the second "
                "window's seek and owned frames decode far past it",
        "frame_count": NONALIGNED_FRAMES,
        "input_rate": f"{NONALIGNED_RATE.numerator}/{NONALIGNED_RATE.denominator}",
        "codec_args": ["-video_track_timescale", str(NONALIGNED_RATE.numerator),
                       "-g", str(NONALIGNED_GOP)],
        "gop_note": f"{NONALIGNED_GOP}-frame GOP spanning the clip: frame 0 is "
                    "the only keyframe",
        "cases": nonaligned_cases,
    },
    {
        "name": "failed_overlap_window",
        "risk": "failed overlap window: window 0's decode fails, so window 1 "
                "owns the overlap's frames",
        "frame_count": FAILED_FRAMES,
        "input_rate": str(FAILED_RATE),
        "codec_args": ["-video_track_timescale", str(FAILED_TIMESCALE),
                       "-g", str(FAILED_FRAMES), "-force_key_frames",
                       seconds(TRACKING_WINDOW_DURATION_US - TRACKING_WINDOW_OVERLAP_US)],
        "gop_note": "keyframes only at frame 0 and forced at the second window's start",
        "zero_before_us": TRACKING_WINDOW_DURATION_US - TRACKING_WINDOW_OVERLAP_US,
        "post_encode": "payload bytes of every packet with PTS before 19 s are "
                       "overwritten with zeros, leaving container tables intact",
        "ocr_seek_from_us": TRACKING_WINDOW_DURATION_US - TRACKING_WINDOW_OVERLAP_US,
        "ocr_note": "Seek times are the tracker's requested times at or after "
                    "19 s, supplied through OCR's diagnostic timestamp "
                    "override; earlier times address damaged packets.",
        "cases": failed_cases,
    },
]


def vfr_setpts():
    prefix, total = [], 0
    for interval in VFR_INTERVALS_TICKS:
        prefix.append(total)
        total += interval
    period = len(VFR_INTERVALS_TICKS)
    offset = "0"
    for phase in range(period - 1, 0, -1):
        offset = f"if(eq(mod(N\\,{period})\\,{phase})\\,{prefix[phase]}\\,{offset})"
    return f"setpts=floor(N/{period})*{total}+{offset}"


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--ffmpeg")
    parser.add_argument("--ffprobe")
    parser.add_argument("--output-dir", type=Path, default=DEFAULT_OUTPUT_DIR)
    args = parser.parse_args()
    ffmpeg, ffmpeg_origin = resolve_tool("ffmpeg", args.ffmpeg)
    ffprobe, ffprobe_origin = resolve_tool("ffprobe", args.ffprobe)

    def version(tool, origin):
        line = subprocess.run([str(tool), "-version"], check=True, capture_output=True,
                              text=True).stdout.splitlines()[0]
        return {"origin": origin, "version": line.split(" Copyright")[0]}

    tool_facts = {"ffmpeg": version(ffmpeg, ffmpeg_origin),
                  "ffprobe": version(ffprobe, ffprobe_origin)}
    FIXTURES[0]["filter"] = vfr_setpts()
    FIXTURES[0]["filter_note"] = (
        "PTS in 1/60000 ticks: floor(N/7)*24006 + prefix[N mod 7], prefix = "
        "cumulative intervals " + str(list(VFR_INTERVALS_TICKS)))
    args.output_dir.mkdir(parents=True, exist_ok=True)
    for spec in FIXTURES:
        manifest = build_fixture(spec, ffmpeg, ffprobe, tool_facts, args.output_dir)
        print(f"{manifest['media']}: {manifest['media_bytes']} bytes, "
              f"{manifest['ffprobe_evidence']['packet_count']} frames, "
              f"sha256 {manifest['media_sha256']}")


if __name__ == "__main__":
    main()
