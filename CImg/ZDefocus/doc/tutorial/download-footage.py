#!/usr/bin/env python3
"""Downloads the plates of the ZDefocusCImg tutorial (ZDefocus-tutorial.md).

The plates go into the footage/ folder of the tutorial's project, from the
tutorial-assets release of openfx-misc.

The plates are single frames, with their depth, of two public datasets: Spring
(the files sp_*, CC BY 4.0, https://spring-benchmark.org/) and Hypersim (the
files hs_*, CC BY-SA 3.0, https://github.com/apple/ml-hypersim).
zdefocus-credits-v1.txt, downloaded next to them, gives their sources,
authors, licences and the changes made.

Usage: python3 download-footage.py [FOLDER] (py download-footage.py [FOLDER]
on Windows). FOLDER is the folder that holds zdefocus-tutorial.ntp (default:
the current folder). The plates go into FOLDER/footage/<shot>/, about 46 MB. A
file that is already there is not downloaded again. Each file is checked
against its SHA-256 checksum. Needs Python 3.8 or later, and nothing else.
"""

import argparse
import hashlib
import http.client
import os
import sys
import time
import urllib.error
import urllib.request
import zipfile
from pathlib import Path

BASE = (
    "https://github.com/NatronGitHub/openfx-misc/releases/download/"
    "tutorial-assets"
)
ZIP = "zdefocus-plates-v1.zip"
CREDITS = "zdefocus-credits-v1.txt"
CHECKSUMS = {
    ZIP: "847e4473be10c86d4c94838ded661b9f75b87364c5beb18bc045908867fd1fad",
    CREDITS: "1b080b6c7848bc5fb2b1257792e95c4311c72839df927b0011fb5255d5984660",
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


def extract(archive: Path, folder: Path) -> None:
    """Extracts archive into folder, replacing the files already there."""
    with zipfile.ZipFile(archive) as z:
        z.extractall(folder)


def main() -> None:
    """Downloads the plates and the credits, and extracts the plates."""
    parser = argparse.ArgumentParser(
        description="Downloads the plates of the ZDefocusCImg tutorial."
    )
    parser.add_argument(
        "folder",
        nargs="?",
        default=".",
        help="the folder of zdefocus-tutorial.ntp (default: the current"
        " folder)",
    )
    folder = Path(parser.parse_args().folder)
    folder.mkdir(parents=True, exist_ok=True)
    for name, checksum in CHECKSUMS.items():
        get("%s/%s" % (BASE, name), folder / name, checksum)
    extract(folder / ZIP, folder)
    print("the plates are in %s" % (folder / "footage"))


if __name__ == "__main__":
    main()
