#!/usr/bin/env python3
"""Downloads the footage of the lens tutorial (LensDistortion-tutorial.md).

The footage is two photographs of the Sprinkenhof, an office building in
Hamburg, taken a few minutes apart with the same camera and lens. They are
downloaded from Wikimedia Commons into the footage/ folder of the tutorial's
project, where they are the frames 1 and 2 of a sequence.

"Hamburg - Sprinkenhof (7)" and "Hamburg - Sprinkenhof", (c) 2016 Fred Romero,
licensed under the Creative Commons Attribution 2.0 licence
(https://creativecommons.org/licenses/by/2.0/):
https://commons.wikimedia.org/wiki/File:Hamburg_-_Sprinkenhof_(7).jpg
https://commons.wikimedia.org/wiki/File:Hamburg_-_Sprinkenhof.jpg

Usage: python3 download-footage.py [FOLDER] (py download-footage.py [FOLDER]
on Windows). FOLDER is the folder that holds lensdistortion-tutorial.ntp
(default: the current folder). The photographs go into FOLDER/footage, 23 MB
in all. A file that is already there is not downloaded again. Each file is
checked against its SHA-256 checksum. Needs Python 3.8 or later, and nothing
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

BASE = "https://upload.wikimedia.org/wikipedia/commons"
# The photographs: the name of the file here, its path on Wikimedia Commons
# and its checksum. They are 5184 x 3456 JPEG images.
FILES = (
    (
        "sprinkenhof_1.jpg",
        "e/ef/Hamburg_-_Sprinkenhof_%287%29.jpg",
        "821378b59ca0fa2954bd2569bd34257468b94bd549b6fed90963cd5dfded14ce",
    ),
    (
        "sprinkenhof_2.jpg",
        "1/18/Hamburg_-_Sprinkenhof.jpg",
        "b72f4de357b767310c1a19f29492c8dcb76915240414f213e443eb6b005c357d",
    ),
)
# Wikimedia refuses requests without a User-Agent of their own.
USER_AGENT = "openfx-misc-tutorial-footage/1.0"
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
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    for attempt in range(1, ATTEMPTS + 1):
        try:
            with urllib.request.urlopen(request, timeout=TIMEOUT) as response:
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


def get(url: str, file: Path, expected: str, count: str) -> None:
    """Checks file if it exists, else downloads url, checks it and keeps it.

    The download goes to file.part, which takes the name of file only once its
    checksum is right, and is removed otherwise, also when the script is
    interrupted. A file already there with the wrong checksum is deleted, so
    that the next run downloads it again. The message that says that url is
    downloaded starts with count.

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
    print("%s: downloading %s" % (count, url), flush=True)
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
    """Downloads the photographs that are missing into FOLDER/footage/."""
    parser = argparse.ArgumentParser(
        description="Downloads the footage of the lens tutorial."
    )
    parser.add_argument(
        "folder",
        nargs="?",
        default=".",
        help="the folder of lensdistortion-tutorial.ntp (default: the"
        " current folder)",
    )
    footage = Path(parser.parse_args().folder) / "footage"
    footage.mkdir(parents=True, exist_ok=True)
    for i, (name, path, checksum) in enumerate(FILES, 1):
        get(
            "%s/%s" % (BASE, path),
            footage / name,
            checksum,
            "%d/%d" % (i, len(FILES)),
        )
    print("the footage is in %s" % footage)


if __name__ == "__main__":
    main()
