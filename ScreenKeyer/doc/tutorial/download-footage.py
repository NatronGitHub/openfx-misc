#!/usr/bin/env python3
"""Downloads the plates of the ScreenKeyer tutorial (ScreenKeyer-tutorial.md).

The plates are Tears of Steel footage, downloaded from their origin, Xiph.org's
media server, into the footage/ folder of the tutorial's project.

Tears of Steel, (CC) Blender Foundation | mango.blender.org, licensed under the
Creative Commons Attribution 3.0 licence
(https://creativecommons.org/licenses/by/3.0/; see
https://media.xiph.org/tearsofsteel/README.txt).

Usage: python3 download-footage.py [FOLDER] (py download-footage.py [FOLDER]
on Windows). FOLDER is the folder that holds screenkeyer-tutorial.ntp (default:
the current folder). The plates go into FOLDER/footage/02_3a,
FOLDER/footage/02_3c, FOLDER/footage/04_2a and FOLDER/footage/04_5a, about
30 MB in all. A plate that is already there is not downloaded again. Each file
is checked against its SHA-256 checksum. Needs Python 3.8 or later, and nothing
else.
"""

import argparse
import hashlib
import http.client
import os
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

BASE = "https://media.xiph.org/tearsofsteel"
# Frame 00010 of the ungraded camera footage of four green-screen shots
# (1920x1012, half-float OpenEXR, scene-linear).
FRAME = "00010"
SHOTS = {
    "02_3a": "b2497a95d78a689b3795a4fa6fcca305a2729f61b8e6b4f7589e01aa188bcf25",
    "02_3c": "15f565231dd918f8b8236739fb9aa2d2fc9f727bb8d1a56e337f5598b3516d4e",
    "04_2a": "088e338344807e7de09e3282512b04f4bf427c850c94937d287f7255b3b6c7d0",
    "04_5a": "c8772bcdfdadc86406c755105b694feec643efafcfa2c81567084394eaa112c3",
}
ATTEMPTS = 3  # tries per file, for network errors and server errors (HTTP 5xx)
TIMEOUT = 60  # seconds without data before a try fails


def sha256(path: Path) -> str:
    """Returns the SHA-256 checksum of a file, in hexadecimal."""
    digest = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def fetch(url: str, part: Path) -> None:
    """Downloads url into part, retrying network and server errors.

    Raises:
        OSError: The download failed (urllib.error.URLError is an OSError).
        http.client.HTTPException: The response was cut short or malformed.
    """
    for attempt in range(1, ATTEMPTS + 1):
        try:
            with urllib.request.urlopen(url, timeout=TIMEOUT) as response:
                with part.open("wb") as out:
                    for block in iter(lambda: response.read(1 << 20), b""):
                        out.write(block)
            return
        except urllib.error.HTTPError as e:
            if e.code < 500 or attempt == ATTEMPTS:
                raise
        except (OSError, http.client.HTTPException):
            if attempt == ATTEMPTS:
                raise
        time.sleep(attempt)


def get(url: str, file: Path, expected: str) -> None:
    """Checks file if it exists, else downloads url, checks it and keeps it.

    The download goes to file.part, which takes the name of file only once its
    checksum is right, and is removed otherwise, also when the script is
    interrupted. A file already there with the wrong checksum is deleted, so
    that the next run downloads it again.

    Raises:
        SystemExit: The file has the wrong checksum, or the download failed.
    """
    if file.exists():
        actual = sha256(file)
        if actual != expected:
            file.unlink()
            sys.exit(
                "error: %s had the checksum %s, expected %s; "
                "it was deleted: run the script again"
                % (file, actual, expected)
            )
        return
    print("downloading %s" % url, flush=True)
    part = file.with_name(file.name + ".part")
    try:
        try:
            fetch(url, part)
        except (OSError, http.client.HTTPException) as e:
            sys.exit("error: cannot download %s: %s" % (url, e))
        actual = sha256(part)
        if actual != expected:
            sys.exit(
                "error: %s: the download has the checksum %s, expected %s"
                % (url, actual, expected)
            )
        os.replace(part, file)
    finally:
        part.unlink(missing_ok=True)


def main() -> None:
    """Downloads the plates that are missing into FOLDER/footage/<shot>/."""
    parser = argparse.ArgumentParser(
        description="Downloads the plates of the ScreenKeyer tutorial."
    )
    parser.add_argument(
        "folder",
        nargs="?",
        default=".",
        help="the folder of screenkeyer-tutorial.ntp (default: the current"
        " folder)",
    )
    folder = Path(parser.parse_args().folder)
    for shot, checksum in SHOTS.items():
        name = "%s_%s.exr" % (shot, FRAME)
        shot_folder = folder / "footage" / shot
        shot_folder.mkdir(parents=True, exist_ok=True)
        url = "%s/tearsofsteel-footage-exr/%s/linear_hd/%s" % (BASE, shot, name)
        get(url, shot_folder / name, checksum)
    print("the plates are in %s" % (folder / "footage"))


if __name__ == "__main__":
    main()
