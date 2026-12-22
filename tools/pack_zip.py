"""pack.ps1's zip step. The game's files are compressed once, into game-data.zip beside the packs;
each pack is a copy of that with the build's files added.

pack_zip.py <repository> <build folder> <C++ runtime folder> <new zip>
"""
import os
import re
import shutil
import sys
import time
import zipfile
from pathlib import Path

root, build, crt, target = (Path(a) for a in sys.argv[1:])
PACK = dict(compression=zipfile.ZIP_DEFLATED, compresslevel=1)


def partial(path):
    return path.with_name(path.name + ".partial")


def tree(folder, entry):
    return {f"reNut/{entry}/{p.relative_to(folder).as_posix()}": p for p in folder.rglob("*") if p.is_file()}


def game_data():
    # game and game/update are where reNut looks when it has no renut.cfg.
    files = tree(root / "assets", "game") | tree(root / "out/update", "game/update")
    return {n: p for n, p in files.items() if not n.startswith("reNut/game/$SystemUpdate/")}


def is_current(base, files):
    def stamp(info):
        return info.filename, info.file_size, info.date_time[:5]  # zip times are coarse

    if not base.exists():
        return False
    with zipfile.ZipFile(base) as z:
        return {stamp(i) for i in z.infolist()} == {stamp(zipfile.ZipInfo.from_file(p, n)) for n, p in files.items()}


def program():
    # A list of what to ship, so saves, the online account's token and logs can't get in.
    files = [build / n for n in ("renut.exe", "rexcrashreporter.exe", "sentry-crash.exe")]
    files += [*build.glob("*.dll"), *crt.glob("*.dll"), *(root / "out/sdk12/win-amd64/bin").glob("rexglue-*.txt")]
    return {f"reNut/{p.name}": p for p in files} | {"reNut/lua_api/renut.lua": build / "lua_api/renut.lua"}


def settings():
    """The settings in use, less this PC's folders."""
    path = root / "out/build/win-amd64-release/renut.toml"
    if not path.exists():
        return None
    text = re.sub(r"^\[(app|title)\].*?(?=^\s*\[|\Z)", "", path.read_text("utf-8"), flags=re.M | re.S)
    if re.search(r"[A-Za-z]:[\\/]", text):
        sys.exit(f"{path} still names a folder of this PC")
    return text


start = time.time()
base = target.with_name("game-data.zip")
files = game_data()
if "reNut/game/default.xex" not in files or not any(n.startswith("reNut/game/update/") for n in files):
    sys.exit(f"The game's files are missing from {root}")
if not is_current(base, files):
    print("Compressing the game's files (only when they change)", flush=True)
    with zipfile.ZipFile(partial(base), "w", **PACK) as z:
        for name, path in files.items():
            z.write(path, name)
    os.replace(partial(base), base)

shutil.copyfile(base, partial(target))
with zipfile.ZipFile(partial(target), "a", **PACK) as z:
    for name, path in program().items():
        z.write(path, name)
    if text := settings():
        z.writestr("reNut/renut.toml", text)
os.rename(partial(target), target)  # fails rather than replace a pack
print(f"Packed {target} ({target.stat().st_size / 1e9:.1f} GB) in {time.time() - start:.0f} s")
