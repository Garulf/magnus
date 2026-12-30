#!/usr/bin/env python3
"""Builds a folder to copy over a Skyrim install: Magnus and the RTX Remix runtime.

The runtime comes from a Fallout 4 RTX release, which carries the only published build
with the D3D11 host mode Magnus needs. The Fallout 4 files in it are left out.
"""

import argparse
import hashlib
import shutil
import sys
import urllib.request
import zipfile
from fnmatch import fnmatchcase
from pathlib import Path, PurePosixPath

ROOT = Path(__file__).resolve().parent.parent
RUNTIME_URL = (
    "https://github.com/Kim2091/Fallout-4-RTX/releases/download/alpha-1.4.0/"
    "FO4-RTX-Remix-alpha-1.4.0-1-Core.zip"
)
RUNTIME_SHA256 = "1a3b617c287b9070ecabd56c664291676811bd7068a361f07af2c537e1e46522"

FALLOUT_ONLY = (
    "Data/*",
    "README.md",
    "CHANGELOG*",
    "FILES.txt",
    "VERSION.txt",
    "vortex_override_instructions.json",
    "Licenses/FO4RemixPlugin*",
    "Licenses/Models-and-textures*",
    "remix-shaders/fo4_*",
    "rtx-remix/colorgrade/FO4*",
    "rtx-remix/weather/Glowing Sea*",
    "rtx-remix/weather/Rad Storm*",
)
CHUNK = 1 << 20


def is_runtime_file(name):
    return not name.endswith("/") and not any(
        fnmatchcase(name, pattern) for pattern in FALLOUT_ONLY
    )


def safe_target(folder, name):
    path = PurePosixPath(name)
    if path.is_absolute() or ".." in path.parts or "\\" in name or ":" in name:
        raise ValueError(f"unsafe path in the runtime archive: {name}")
    return folder.joinpath(*path.parts)


def read_changes(text):
    changes = {}
    for line in text.splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            key, _, value = line.partition("=")
            changes[key.strip()] = value.strip()
    return changes


def change_config(text, changes):
    kept = [
        line
        for line in text.splitlines()
        if line.partition("=")[0].strip() not in changes
    ]
    added = [f"{key} = {value}" for key, value in changes.items() if value]
    return "\n".join(kept + added) + "\n"


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as file:
        while chunk := file.read(CHUNK):
            digest.update(chunk)
    return digest.hexdigest()


def fetch_runtime(cache):
    cache.mkdir(parents=True, exist_ok=True)
    archive = cache / RUNTIME_URL.rpartition("/")[2]
    if not archive.exists():
        print(f"downloading {RUNTIME_URL}")
        partial = archive.with_suffix(".part")
        with urllib.request.urlopen(RUNTIME_URL) as response, partial.open("wb") as file:
            shutil.copyfileobj(response, file, CHUNK)
        partial.rename(archive)
    if sha256(archive) != RUNTIME_SHA256:
        sys.exit(f"{archive} is not the expected release, delete it and try again")
    return archive


def extract_runtime(archive, folder):
    with zipfile.ZipFile(archive) as package:
        for item in filter(lambda item: is_runtime_file(item.filename), package.infolist()):
            target = safe_target(folder, item.filename)
            target.parent.mkdir(parents=True, exist_ok=True)
            with package.open(item) as source, target.open("wb") as file:
                shutil.copyfileobj(source, file, CHUNK)


def add_plugin(dll, folder):
    plugins = folder / "Data" / "SKSE" / "Plugins"
    plugins.mkdir(parents=True)
    shutil.copy(dll, plugins / "Magnus.dll")
    shutil.copy(ROOT / "package" / "Magnus.ini", plugins)
    licenses = folder / "Licenses"
    licenses.mkdir(exist_ok=True)
    for name in ("LICENSE", "LICENSE-EXCEPTION.md", "THIRD_PARTY_LICENSES.md"):
        shutil.copy(ROOT / name, licenses / f"Magnus-{name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--dll", type=Path, default=ROOT / "build/plugin/Magnus.dll")
    parser.add_argument("--out", type=Path, default=ROOT / "dist/Magnus")
    parser.add_argument("--cache", type=Path, default=ROOT / "build/runtime")
    parser.add_argument(
        "--plugin-only", action="store_true", help="leave the runtime out"
    )
    options = parser.parse_args()

    if not options.dll.is_file():
        sys.exit(f"{options.dll} does not exist, build the plugin first")
    if options.out.exists():
        sys.exit(f"{options.out} exists already, remove it first")

    options.out.mkdir(parents=True)
    if not options.plugin_only:
        extract_runtime(fetch_runtime(options.cache), options.out)
        config = options.out / "rtx.conf"
        changes = read_changes((ROOT / "package/rtx.conf.changes").read_text())
        config.write_text(change_config(config.read_text(), changes))
    add_plugin(options.dll, options.out)
    print(f"copy the contents of {options.out} into the folder that holds SkyrimSE.exe")


if __name__ == "__main__":
    main()
