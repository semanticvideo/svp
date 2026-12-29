"""An installed SVP tool set: the builder and validator under one prefix."""

from dataclasses import dataclass
from pathlib import Path


@dataclass(frozen=True)
class Install:
    root: Path

    @property
    def builder(self) -> Path:
        return self.root / "bin" / "svp-builder"

    @property
    def validator(self) -> Path:
        return self.root / "bin" / "svp-validator"


def open_install(path: str) -> Install:
    install = Install(Path(path).expanduser().resolve())
    for tool in (install.builder, install.validator):
        if not tool.is_file():
            raise FileNotFoundError(f"{tool} does not exist; pass an install prefix that holds bin/")
    return install
