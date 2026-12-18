"""Check samples at decoder EOF, including requests that reach past the last sample."""
from decimal import Decimal
from fractions import Fraction
import hashlib
import json
from zipfile import ZipFile

from common import command, require

# FFmpeg timestamps use seconds; SVP sampling and stream timing use microseconds.
MICROSECONDS_PER_SECOND = 1_000_000
RGB24_BYTES_PER_PIXEL = 3
TRACKER_PROCESSOR = "proc_visual_entity_tracker_0001"
EOF_RULE = "exclusive_after_rounding_to_nearest_sample"


def seconds(microseconds):
    return f"{Decimal(microseconds) / MICROSECONDS_PER_SECOND:.6f}"


def decoder_window(ffmpeg, video, raster, start, interval, timestamps):
    if not timestamps:
        return {"decoded": [], "missing": [], "rgb24_sha256": hashlib.sha256().hexdigest()}
    duration = timestamps[-1] - start + interval
    fps = f"{MICROSECONDS_PER_SECOND / interval:.12g}"
    width, height = raster["width"], raster["height"]
    raw = command([ffmpeg, "-v", "error", "-ss", seconds(start), "-i", video, "-t", seconds(duration),
                   "-map", "0:v:0", "-vf", f"fps={fps},scale={width}:{height}", "-frames:v", len(timestamps),
                   "-f", "rawvideo", "-pix_fmt", "rgb24", "pipe:1"])
    count, remainder = divmod(len(raw), width * height * RGB24_BYTES_PER_PIXEL)
    require(not remainder and count <= len(timestamps), "invalid EOF decoder frame count")
    return {"decoded": timestamps[:count], "missing": timestamps[count:],
            "rgb24_sha256": hashlib.sha256(raw).hexdigest()}


def evidence(package, video, tools):
    ffmpeg, ffprobe = (tools[name]["path"] for name in ("ffmpeg", "ffprobe"))
    metadata = json.loads(command([ffprobe, "-v", "error", "-select_streams", "v:0",
                                    "-show_entries", "stream=duration_ts,time_base:format=duration",
                                    "-of", "json", video]))
    stream = metadata["streams"][0]
    if "duration_ts" in stream and stream.get("time_base") not in (None, "0/0"):
        duration = round(int(stream["duration_ts"]) * Fraction(stream["time_base"]) * MICROSECONDS_PER_SECOND)
    else:
        duration = round(Decimal(metadata["format"]["duration"]) * MICROSECONDS_PER_SECOND)
    with ZipFile(package) as archive:
        processors = [json.loads(line) for line in archive.read("provenance/processors.jsonl").splitlines()]
        tracker = next((row for row in processors if row["id"] == TRACKER_PROCESSOR), None)
        raster = json.loads(archive.read("manifest.json")).get("canonical_analysis_raster")
    result = {"source_duration_us": duration, "windows": [], "tracking": tracker is not None}
    if tracker is None:
        return result
    sampling = tracker["parameters"]["visual_entity_sampling"]
    require(sampling["end_of_video"] == EOF_RULE, "unexpected tracking EOF policy")
    interval, window = sampling["sample_interval_us"], sampling["window_duration_us"]
    stride = window - sampling["window_overlap_us"]
    require(duration > 0 and stride > 0 and interval > 0 and raster, "invalid tracking EOF inputs")
    for index, start in enumerate(range(0, duration, stride)):
        end = min(start + window, duration)
        requested = list(range(start, end + 1, interval))
        decodable = list(range(start, min(end, duration - (interval + 1) // 2) + 1, interval))
        if requested != decodable:
            inclusive = decoder_window(ffmpeg, video, raster, start, interval, requested)
            exclusive = decoder_window(ffmpeg, video, raster, start, interval, decodable)
            confirmed = (bool(inclusive["missing"]) and not exclusive["missing"] and
                         inclusive["decoded"] == exclusive["decoded"] and
                         inclusive["rgb24_sha256"] == exclusive["rgb24_sha256"])
            require(confirmed, f"decoder EOF comparison could not confirm window {index}")
            result["windows"].append({"ordinal": index, "inclusive": inclusive,
                                      "exclusive": exclusive, "confirmed": confirmed})
        if end == duration:
            break
    return result


def compare_eof(before, after):
    if before != after:
        return "different"
    return "equal" if after["windows"] else "untested"
