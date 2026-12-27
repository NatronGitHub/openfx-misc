#!/usr/bin/env python3
"""Downloads the frames of the MatchGrade tutorial (MatchGrade-tutorial.md).

The frames are Tears of Steel images, downloaded from their origin, Xiph.org's
media server, into the footage/ folder of the tutorial's project.

Tears of Steel, (CC) Blender Foundation | mango.blender.org, licensed under the
Creative Commons Attribution 3.0 licence
(https://creativecommons.org/licenses/by/3.0/; see
https://media.xiph.org/tearsofsteel/tearsofsteel-footage-exr/README.txt).

Usage: python3 download-footage.py [FOLDER] (py download-footage.py [FOLDER]
on Windows). FOLDER is the folder that holds matchgrade-tutorial.ntp (default:
the current folder). The frames go into FOLDER/footage/2012,
FOLDER/footage/2013 and FOLDER/footage/01_2a, about 34 MB in all. A frame that
is already there is not downloaded again. Each file is checked against its
SHA-256 checksum. Needs Python 3.8 or later, and nothing else.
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
# The 2012 release and the 2013 regrade (1920x800, 8-bit PNG), and the
# ungraded camera footage of shot 01_2a (1920x1012, half-float OpenEXR,
# scene-linear): (URL below BASE, file below FOLDER/footage, SHA-256).
FILES = (
    (
        "tearsofsteel-1080-png/graded_edit_final_03700.png",
        "2012/graded_edit_final_03700.png",
        "a2d96594f3bde692484f16704869551d2f3d5bebbcb3f060e34916f4ff02dc15",
    ),
    (
        "tearsofsteel-1080bis-png/03700.png",
        "2013/03700.png",
        "83db1ac8a6a05964c049bf7160df4b9173316c1b79a71d69c1ff35f5bc0cf56a",
    ),
    (
        "tearsofsteel-1080-png/graded_edit_final_03850.png",
        "2012/graded_edit_final_03850.png",
        "284a005086783225faf8fcb076b11d6d72bae135c7747a42045cb49705330d2b",
    ),
    (
        "tearsofsteel-1080bis-png/03850.png",
        "2013/03850.png",
        "7537f2ed09d70f94359c601fd97b8ea27e1b26f525a3f4ab13aafa3c51e75f84",
    ),
    (
        "tearsofsteel-1080-png/graded_edit_final_03855.png",
        "2012/graded_edit_final_03855.png",
        "1c282aefc8884e64598edbb1c8ead2f7d8ac0208dece713820010fa2363969a7",
    ),
    (
        "tearsofsteel-1080bis-png/03855.png",
        "2013/03855.png",
        "03b14a2a0b65574cb8d879e21e0eb24b022c78de9b2171d08ddceb695ae7bb9e",
    ),
    (
        "tearsofsteel-1080-png/graded_edit_final_04000.png",
        "2012/graded_edit_final_04000.png",
        "535ad4232dbde31193cdaba285539ff56bd61aa1f86f5be2e217b3c0146bfdef",
    ),
    (
        "tearsofsteel-1080bis-png/04000.png",
        "2013/04000.png",
        "e0abceab8f033fc4079435d23cb30b14a3d7a0549892c57256e338339f8f6706",
    ),
    (
        "tearsofsteel-footage-exr/01_2a/linear_hd/01_2a_00100.exr",
        "01_2a/01_2a_00100.exr",
        "3dd8f2b7ade0129c4c84ca814c65cd82a0b1a13a2c48320d68670cbfc871eab2",
    ),
    (
        "tearsofsteel-footage-exr/01_2a/linear_hd/01_2a_00300.exr",
        "01_2a/01_2a_00300.exr",
        "ff31ef368dce8945f15a5128c47c117c564a4ec7d0bb8015b146a5f547bc465f",
    ),
    (
        "tearsofsteel-footage-exr/01_2a/linear_hd/01_2a_00500.exr",
        "01_2a/01_2a_00500.exr",
        "4ce3fffbbcdf08e6d858235e67c71f8deca7b414d9e221357fd51b4e22e4cef8",
    ),
)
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
    """Downloads the frames that are missing into FOLDER/footage/."""
    parser = argparse.ArgumentParser(
        description="Downloads the frames of the MatchGrade tutorial."
    )
    parser.add_argument(
        "folder",
        nargs="?",
        default=".",
        help="the folder of matchgrade-tutorial.ntp (default: the current"
        " folder)",
    )
    footage = Path(parser.parse_args().folder) / "footage"
    for sub in ("2012", "2013", "01_2a"):
        (footage / sub).mkdir(parents=True, exist_ok=True)
    for url, name, checksum in FILES:
        get("%s/%s" % (BASE, url), footage / name, checksum)
    print("the frames are in %s" % footage)


if __name__ == "__main__":
    main()
