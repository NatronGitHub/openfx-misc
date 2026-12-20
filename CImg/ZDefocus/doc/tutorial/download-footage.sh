#!/bin/sh
# Downloads the plates of the ZDefocusCImg tutorial (ZDefocus-tutorial.md) into the footage/
# folder of the tutorial's project, from the tutorial-assets release of openfx-misc.
#
# The plates are single frames, with their depth, of two public datasets: Spring (the files
# sp_*, CC BY 4.0, https://spring-benchmark.org/) and Hypersim (the files hs_*, CC BY-SA 3.0,
# https://github.com/apple/ml-hypersim). zdefocus-credits-v1.txt, downloaded next to them, gives
# their sources, authors, licences and the changes made.
#
# Usage: download-footage.sh [FOLDER]
#   FOLDER is the folder that holds zdefocus-tutorial.ntp (default: the current folder). The
#   plates go into FOLDER/footage/<shot>/, about 46 MB. A file that is already there is not
#   downloaded again. Each file is checked against its SHA-256 checksum.
set -eu

folder=${1:-.}
base=https://github.com/NatronGitHub/openfx-misc/releases/download/tutorial-assets
ZIP=zdefocus-plates-v1.zip
CREDITS=zdefocus-credits-v1.txt

sha256() {
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "$1" | cut -d ' ' -f 1
    else
        shasum -a 256 "$1" | cut -d ' ' -f 1
    fi
}

# get NAME SUM: downloads NAME to FOLDER/NAME unless it exists, then checks its checksum; a file
# with the wrong checksum is deleted, so that the next run downloads it again
get() {
    if [ ! -f "$folder/$1" ]; then
        echo "downloading $base/$1"
        curl -fsSL --retry 3 -o "$folder/$1.part" "$base/$1"
        mv "$folder/$1.part" "$folder/$1"
    fi
    actual=$(sha256 "$folder/$1")
    if [ "$actual" != "$2" ]; then
        rm -f "$folder/$1"
        echo "error: $folder/$1 had the checksum $actual, expected $2;" \
            "it was deleted: run the script again" >&2
        exit 1
    fi
}

mkdir -p "$folder"
get $ZIP 847e4473be10c86d4c94838ded661b9f75b87364c5beb18bc045908867fd1fad
get $CREDITS 1b080b6c7848bc5fb2b1257792e95c4311c72839df927b0011fb5255d5984660
# unzip, or Python's zipfile module where unzip is missing (Git Bash on Windows)
if command -v unzip >/dev/null 2>&1; then
    unzip -q -o "$folder/$ZIP" -d "$folder"
elif command -v python3 >/dev/null 2>&1; then
    python3 -m zipfile -e "$folder/$ZIP" "$folder"
else
    echo "error: extract $folder/$ZIP into $folder with any zip tool" >&2
    exit 1
fi
echo "the plates are in $folder/footage"
