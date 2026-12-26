"""Names the packages a benchmark build writes, and whether a build is complete."""

from pathlib import Path

# `--stop-after` values that still build the whole package: `package` is the
# builder's default and `package-skeleton` its older name. No value at all
# means the default.
COMPLETE_BUILD_STOPS = (None, "package", "package-skeleton")


def package_suffix(output_format: str, clip: Path) -> str:
    """The output suffix the builder accepts for this format.

    An embedded SVPI is written back into a copy of the source container, so
    the builder requires the source's own container suffix.
    """
    if output_format == "embedded-svpi":
        return clip.suffix.lower()
    if output_format == "svpi":
        return ".svpi"
    return ".svp"
