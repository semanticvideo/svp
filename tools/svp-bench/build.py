"""Incremental CMake build and dead-stripped Mach-O task reachability."""
from pathlib import Path
import re
import shlex
import tempfile

from common import command, digest, require

# These registered callbacks have private linkage. Root the same kernels at
# their named registration or execution function in the linked builder.
LEAF_ROOTS = {
    "track.window": "register_track_window_task",
    "ocr.frame_batch": "register_ocr_frame_batch_task",
    "ocr.crop_batch": "register_ocr_crop_batch_task",
    "asr.chunk_batch": "execute_asr_chunk_batch",
    "diarize.window": "execute_diarize_window",
    "embed.keyframe_batch": "execute_embed_keyframe_batch",
    "embed.text_batch": "execute_embed_text_batch",
    "depth.frame_batch": "execute_depth_frame_batch",
}
CONTROL_ROOTS = {
    "scheduler": "run",
    "stage_planner": "plan_stage_tasks",
    "graph_planner": "make_split_build_task_graph",
    "tracking_planner": "plan_tracking_work",
    "ocr_planner": "plan_ocr_work",
}


def build(config, log):
    targets = ["svp-builder", "svp-validator", *(f"svp-bench-{name}" for name in ("capture", "tasks", "replay"))]
    args = ["cmake", "--build", config.build, "--target", *targets]
    # CMake/Make default to one build job unless the developer requests more.
    if config.jobs:
        args += ["--parallel", config.jobs]
    with log.open("xb") as stream:
        command(args, stdout=stream, stderr=stream)


def stage_roots(checkout):
    engine = checkout / "tools/svp-builder/src/engine"
    types = (engine / "stage_task_plan.cpp").read_text().split("std::string_view stage_task_type(", 1)[1]
    types = dict(re.findall(r'case StageTaskKind::(\w+):\s*return "([^"]+)";', types))
    registry = (engine / "stage_task_registry.cpp").read_text()
    return {types[kind]: function for kind, function in re.findall(
        r"case StageTaskKind::(\w+):\s*return (run_\w+_task)\(environment\);", registry)}


def sources(checkout):
    candidates = command(["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"],
                         cwd=checkout).decode().rstrip("\0").split("\0")
    # Track the production build surface separately from the benchmark itself.
    included = (Path("packages"), Path("tools"), Path("cmake"), Path("spec"))
    excluded = ("tests", "test", "fixtures", "README.md")
    result = {}
    for name in sorted(set(candidates)):
        path = Path(name)
        if name not in ("CMakeLists.txt", "vcpkg.json") and (
            not path.parts or Path(path.parts[0]) not in included or
            path.is_relative_to("tools/svp-bench") or set(path.parts).intersection(excluded)
        ):
            continue
        if (checkout / path).is_file():
            result[name] = digest(checkout / path)
    return result


def compiler_inputs(build, checkout, libraries, link_dir):
    """Map actual archive members to the source and header paths Clang read."""
    members = {}
    for item in dict.fromkeys(libraries):
        if not item.endswith(".a"):
            continue
        archive = (link_dir / item).resolve()
        if not archive.is_relative_to(build):
            continue
        target = archive.parent / "CMakeFiles" / f"{archive.stem.removeprefix('lib')}.dir"
        for deps in target.rglob("*.o.d"):
            key = (archive.name, deps.name.removesuffix(".d"))
            require(key not in members, f"ambiguous archive member: {key}")
            dependencies = shlex.split(deps.read_text().replace("\\\n", " "))
            members[key] = sorted({
                str(Path(path).relative_to(checkout)) for path in dependencies[1:]
                if Path(path).is_relative_to(checkout) and not Path(path).is_relative_to(build)
            })
    return members


def live_inputs(linker_map, members):
    live = linker_map.read_text().split("# Dead Stripped Symbols:", 1)[0]
    indexes = set(re.findall(r"^0x[0-9a-fA-F]+\s+0x[0-9a-fA-F]+\s+\[\s*(\d+)\]", live, re.M))
    paths = set()
    for index, archive, member in re.findall(r"^\[\s*(\d+)\] +.*?([^/ ]+\.a)\(([^)]+)\)$", live, re.M):
        if index in indexes:
            key = (archive, member)
            if archive.startswith("libsvp-"):
                require(key in members, f"unresolved archive member: {key}")
            paths.update(members.get(key, ()))
    return sorted(paths)


def reach(config):
    app = config.binary("svp-builder").parent
    link_text = app / "CMakeFiles/svp-builder.dir/link.txt"
    require(link_text.is_file(), "reachability requires the Unix Makefiles CMake generator")
    link = shlex.split(link_text.read_text())
    output = link.index("-o")
    libraries = link[output + 2:]
    require(libraries, "cannot find production libraries in the builder link")
    # Capture the builder's configured architecture and SDK, if specified.
    compiler = [link[0]]
    for flag in ("-arch", "-isysroot", "-target"):
        if flag in link:
            compiler.extend(link[link.index(flag):link.index(flag) + 2])
    symbols = command(["nm", "-gUj", config.binary("svp-builder")]).decode().splitlines()
    entries = stage_roots(config.checkout) | LEAF_ROOTS | CONTROL_ROOTS
    members = compiler_inputs(config.build, config.checkout, libraries, app)
    result = {}
    with tempfile.TemporaryDirectory(dir=config.scratch, prefix="reach-") as tmp:
        temp = Path(tmp)
        main = temp / "entry.o"
        command([*compiler, "-x", "c++", "-c", "-", "-o", main], input=b"int main() { return 0; }\n")
        probe = temp / "entry"
        linker_map = temp / "entry.map"
        for task, entry in entries.items():
            matches = [name for name in symbols if f"{len(entry)}{entry}E" in name and
                       ("Scheduler3runE" in name if task == "scheduler" else "3svp" in name)]
            require(len(matches) == 1, f"cannot resolve the builder entry for {task}: {matches}")
            # These links are only inspected. Omit linker-generated identity
            # and private symbol names so they do not mark unchanged code.
            command([*compiler, "-Wl,-dead_strip,-x,-no_uuid,-no_adhoc_codesign",
                     "-Wl,-u," + matches[0], "-Wl,-map," + str(linker_map),
                     main, *libraries, "-o", probe], cwd=app)
            result[task] = {"sha256": digest(probe), "inputs": live_inputs(linker_map, members)}
    return result


def impact(baseline, candidate, baseline_sources, candidate_sources):
    changed = {key for key in baseline_sources.keys() | candidate_sources.keys()
               if baseline_sources.get(key) != candidate_sources.get(key)}
    unsupported = {name for name in changed if Path(name).suffix not in
                   {".cpp", ".hpp", ".c", ".h", ".mm", ".inc"} and
                   # A stage can add a translation unit to an existing target.
                   Path(name).name != "CMakeLists.txt"}
    require(not unsupported, f"production inputs require a fresh capture: {sorted(unsupported)}")
    all_live = {name for root in (baseline, candidate) for probe in root.values() for name in probe["inputs"]}
    unmatched = {name for name in changed if name not in all_live and Path(name).name != "CMakeLists.txt"}
    return {
        "files": sorted(changed),
        "unmapped_files": sorted(unmatched),
        "affected": sorted(key for key in candidate if candidate[key] != baseline.get(key)),
        "added": sorted(candidate.keys() - baseline.keys()),
        "removed": sorted(baseline.keys() - candidate.keys()),
    }
