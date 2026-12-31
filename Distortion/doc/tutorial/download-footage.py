#!/usr/bin/env python3
"""Downloads the footage of the GridWarp tutorial (GridWarp-tutorial.md).

The footage is three pieces of the short film Big Buck Bunny, 25 frames each,
downloaded from Xiph.org's media server into the footage/ folder of the
tutorial's project.

Big Buck Bunny, (c) copyright 2008, Blender Foundation / www.bigbuckbunny.org,
licensed under the Creative Commons Attribution 3.0 licence
(https://creativecommons.org/licenses/by/3.0/; see
https://peach.blender.org/about/).

Usage: python3 download-footage.py [FOLDER] (py download-footage.py [FOLDER]
on Windows). FOLDER is the folder that holds gridwarp-tutorial.ntp (default:
the current folder). The frames go into FOLDER/footage/turn,
FOLDER/footage/glare and FOLDER/footage/squirrel, about 19 MB in all. A frame
that is already there is not downloaded again. Each file is checked against its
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

BASE = "https://media.xiph.org/BBB/BBB-360-png"
# The shots: the number in the film of the first frame of each one, a 640x360
# PNG image, then the checksums of its frames, in order.
SHOTS = {
    "turn": (
        1504,
        [
            "02a9fdb3f06fb26b26f9842e3285c5599c1d8ad174d9b1579d9f6562ffeaba49",
            "fcbf20af1d6ff406b6e2cd825b1a8c8f0fa95e2b2ff57baddd6bcdc60a8a509d",
            "319d976cac792a7334772a7ba31f575e03ef8be03519c215107e7d07be20e8b7",
            "2c42736a2147a7a752004c2a83970a160595a2498124a11b49c8b078b0cbe967",
            "b5d60ab5b4b1b8ac2ea028b6815941d9be710c4985a85605b67aebf193e1447b",
            "491befec21dc953117abb61dfcdf61d5a91cd5abfcccd502e66ef80817aeebd7",
            "7de28a0b86c1431f52b1b2f0ce19a2f306c92ce5ced70c33e6e9ed4453960669",
            "6f5a1755687ff3be5ab59b9d06527219b37bacb426db3c2074c53629d502595f",
            "dd45a2f5d89cd9aeaf479d73b44441acb7d3d10f0090a0ef9b3f5e7217906b27",
            "aef073abcd5ad3117526fc64688f0d8cca0f296ab9b9b66e0c27f34506571e8f",
            "2f995aecbe4f074b57833d0fced1a3d2fdf3cde4c9f2c417c106132a820b869b",
            "9bd8d76698c3bfcf8353840d3f97e4df5ea70478ccfce6ed8cd52f0f4fe0fbe5",
            "c91ac5708940e6af66c36043c79413257f81b97b7f27b610607b7cbb63e2eebb",
            "a57a333a59edde13157e5bb0ae0d1ab5e7cd19782ba838ad8160452483c7a89f",
            "efeac40edf62454877733bc4e8c205d4ca60f1d099cd8506b97b74c7e54b1919",
            "61e4998ac20af87a8c67fb1791e89e468139eb19faa1689a2ffcd6b262a2e706",
            "8b9c06452d6bb4a2b40fe1411594eb2cf784d6b984480a35e953c1d44ebb26a1",
            "7cc5893871fc4045ff64fe2cb8bc2d49817a57faee71ceb26b8c6eb7df693520",
            "d8faa4238173b24c037902a4dfb1b09896ec1c0a7457935cab363b8eee0b505c",
            "73fb1373e9fe3c8d85a8587ef12ba14878b1ba01bf1549c82d0e62c2c94d1248",
            "807519b59aa1f15d11449a53000aa154b35ee9ddb12680ca56f8da28746bf58c",
            "b09930ae6f9ce3a02be679f2ba02badb85d0998ef69c6df329b7590e324b2435",
            "cbe6f07f5864f12373e40cee98182fd0cbcc8fdd3b6416f2c7b7f3a26ec945b1",
            "30c7793f8a38d3354772cc8b9b1ad4024e12fc6b907361cd6c022de0f07ef2ed",
            "46361b5b1a30aeac4800488876875f93d0903bac3abb4bd395218859aae81591",
        ],
    ),
    "glare": (
        5664,
        [
            "2cedf88a74fd4b639237a15bb8199911a769ce9fe7ee8860000c9587028ac448",
            "1d577426f275ad21444f18ab09cd59b4ba76055b4fbd4d220ed3f985e250e582",
            "16b6b975fa2663327e8f43e7833b27330fb6d07d3c8ab4e0b81d325f50860477",
            "521e13274516b150dcd7bfea9115c4620794f96dd9257e72c4c63350d589cb9a",
            "4557324403ac058bbf6e9482948c4f6b6d34dcb96199fcd82b2777bf8e0b8e6a",
            "6a0c8876f0132d923ed9cc442e8e3d6fcd4f68efd941dc7538acef125ecbcfe3",
            "1cef04c88de488fd3aa2a75009985e985528092f2c1ece49dcb42e47c168a767",
            "426d3b500542a05ae6b9b6f2f10cf442308e70059896f75f906d2e95e5b03edf",
            "8f92de75080516b5d27b6061fb73b473f3947d17a71b0fd460bc473f46cca0a2",
            "8a887d3a65b960b947d2ecfee76d0d06d9a1c4af5ace2ba2cac353731032ae59",
            "f4e77131eeeaf5d05f0911911f610b72d8464d4c048ab7ad7524dc1485dbb2ea",
            "efe698805a131aa3771b756af6f6bdc6067f318a28317b0501fbb2aea2b65920",
            "cb81943fd3d5a789cf5031102ce203106cf110fa85b17e207fb386f225369380",
            "4635272b54c9a94fd8dae602d6a158dab74f96cf36ef05341338e69536e0de4e",
            "2a26257e0cf60de3513936f053b72d6ea16d2af92c957705260fae19ad5e4e0b",
            "e25449e9f46f8dc70562eab769ff16137ef9589c5a108f2218b2730d6ab646e9",
            "3ce308051e1a3b1fa2ed319970038bfd76769b97624bad5e025222b7d889d5b4",
            "7d7a3f453ccc085bc2a45901349d504163c61c1b2b2995a0c970f8fbac6bb817",
            "c3d61ea9a1c3f9a6a6ce461492a5a92d7957281d107d534fd337e35e0a696d5f",
            "739230bcf7617e1dedd8ded6e8a89054cf044d416eceb707d1b5863cc0a2c2f5",
            "39e428947e56db75b3cae85335b99cd3224fc2af361a2bd7ca400852ca582a7b",
            "1b446649f7bb5ebd0aedcf17f7108413096d57de5f8d928411cd2d8ae3efbeac",
            "a59dbd0b29c00e60b90f443dbbab5a7e1f3a14618c3f00ab6dfd6e7f2fb7748b",
            "e3d6aab154907b60f532d76ca5985868deaf84a66977222f36456d09de7d99be",
            "86c3768043191e4d679399cad7ffef39ed82fa072dd684458bcf85a0f9d0d3bf",
        ],
    ),
    "squirrel": (
        4488,
        [
            "a7a4dfb547ef7d6f301965dfe0a8b979088ca4d3823a6f824dec984f592c8e6e",
            "9ba617ff4f9392c4381700136b3bfbf79efe5a811a2450f1b257aad6cf055d0e",
            "4a00495d33f386c4f1df1d905aafd8a385d9a82b616f13b78e403a17ab3501fe",
            "d658ce4193add54e6002e0cc61ccec48c12336703f6f8873a13ac98952499a78",
            "2a5feef479d6a7acd1c33bcc9e426e75a98c808176ef0117623329ee24224435",
            "0f8d388bc8ad4e02eadd27b7560a647715bd305f71695d1929b0b64a6e64cf6d",
            "ab9f7ecb5efa88744e9c1fa8447426d8de6df19886c20fa1580e48df7a1f2c31",
            "1b97b88b5c2a4c74906b3fd80f89a890b2753bde811d2260e63ce280800b55b1",
            "32fc981f2cadadc7bcb6926ba844ce488d4ad6a386b9a6da2170139880693100",
            "eb425f478e13e54480c8d9b63c74d6bc7f0d48496ddb12189d113e8f1e875545",
            "d71cb44e3908c195f12a029a293e1a8896aee599330395d601ca9c0fd49d0e52",
            "69b5f51bcb4647d8bde6872193a471714b9c81ab46aa6ca2cfd175198a5b06b1",
            "b668b66b75f254b8299b71411217ceb13748636e79ef3554e00381348f9dcda3",
            "abf1e186fb56b69d233949219d01fff0d41d51a008043e4251b633538521af1d",
            "a6b932d5ca70228ed7e57ca983db798253248bba3584829034d5eb1c2a0f34da",
            "6301751bd985f1378e05560318e8401124fd8a13ad74a9fc837c13a17dfd31d4",
            "9fbc04d5ce019753c151ac8df943ad7615e4d9878240164cb19b970c010f6542",
            "6d5ece4ae9cca46fb7d3c0224bb97e8bbd9f3f351f3784f18ab6f5023d72b03b",
            "4c8c70bf12ad3a75acb802bb494a2fc7af143333fa7b759b4c97866c3df62d5c",
            "ccb6b21d2692c3d3c2002c247d0349d5f9c891da0e4f0cca4f6075bf221641e1",
            "c063c420f60cfa42df7bd18e4dda8db644b9fcd6580f2e42aff1b6aba7487a98",
            "b97b304f6535aacb04f8ef324c6efb550587247db03efac393559f7e177e9efd",
            "a5827b08006a87e731c06bb82a060e64eb15bab3e1b25e138dcf4e73ed7db8ff",
            "6364eadcc6016f1ba4125f926ed7fa793bbd9a1916d1234a01a6025b9084c923",
            "ed284cf9db6a07ed71853f3a68d966db835fd83e56995a7587edd395f5612750",
        ],
    ),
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
    """Downloads the frames that are missing into FOLDER/footage/<shot>/."""
    parser = argparse.ArgumentParser(
        description="Downloads the footage of the GridWarp tutorial."
    )
    parser.add_argument(
        "folder",
        nargs="?",
        default=".",
        help="the folder of gridwarp-tutorial.ntp (default: the current"
        " folder)",
    )
    folder = Path(parser.parse_args().folder)
    total = sum(len(checksums) for _, checksums in SHOTS.values())
    done = 0
    for shot, (first, checksums) in SHOTS.items():
        shot_folder = folder / "footage" / shot
        shot_folder.mkdir(parents=True, exist_ok=True)
        for frame, checksum in enumerate(checksums, first):
            name = "big_buck_bunny_%05d.png" % frame
            done += 1
            get(
                "%s/%s" % (BASE, name),
                shot_folder / name,
                checksum,
                "%d/%d" % (done, total),
            )
    print("the footage is in %s" % (folder / "footage"))


if __name__ == "__main__":
    main()
