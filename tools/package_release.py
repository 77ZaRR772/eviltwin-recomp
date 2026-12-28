#!/usr/bin/env python3
"""Makes the release zip: the program and its settings, and nothing of the original game.

    python tools/package_release.py <eviltwin_modern.exe> <SDL LICENSE.txt> <version> [out folder]
"""
import pathlib
import sys
import zipfile

root = pathlib.Path(__file__).resolve().parent.parent
exe, sdl_license, version = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), sys.argv[3]
out = pathlib.Path(sys.argv[4] if len(sys.argv) > 4 else ".")

# Only what is named here goes in: a folder that was played in holds saves, logs and music.
files = {
    "eviltwin_modern.exe": exe,
    "eviltwin_modern.ini": root / "config" / "eviltwin_modern.ini",
    "config.ini": root / "config" / "config.ini",
    "recomplauncher.json": root / "release" / "recomplauncher.json",
    "README.txt": root / "release" / "README.txt",
    "LICENSE.txt": root / "LICENSE",
    "licenses/SDL2.txt": sdl_license,
    "licenses/SMAA.txt": root / "third_party" / "smaa" / "LICENSE.txt",
    "licenses/zlib-puff.txt": root / "third_party" / "puff" / "puff.h",
    "licenses/minimp3.txt": root / "third_party" / "minimp3" / "README.txt",
}
out.mkdir(parents=True, exist_ok=True)
target = out / f"EvilTwinModern-{version}-Windows-x64.zip"
with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as z:
    for name, source in files.items():
        z.write(source, name)
print(target)
