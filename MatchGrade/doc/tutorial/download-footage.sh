#!/bin/sh
# Downloads the Tears of Steel frames of the MatchGrade tutorial (MatchGrade-tutorial.md) from
# their origin, Xiph.org's media server, into the footage/ folder of the tutorial's project.
#
# Tears of Steel, (CC) Blender Foundation | mango.blender.org, licensed under the Creative Commons
# Attribution 3.0 licence (https://creativecommons.org/licenses/by/3.0/; see
# https://media.xiph.org/tearsofsteel/tearsofsteel-footage-exr/README.txt).
#
# Usage: download-footage.sh [FOLDER]
#   FOLDER is the folder that holds matchgrade-tutorial.ntp (default: the current folder). The
#   frames go into FOLDER/footage/2012, FOLDER/footage/2013 and FOLDER/footage/01_2a, about 34 MB
#   in all. A frame that is already there is not downloaded again. Each file is checked against
#   its SHA-256 checksum.
set -eu

folder=${1:-.}
base=https://media.xiph.org/tearsofsteel

# the 2012 release and the 2013 regrade (1920x800, 8-bit PNG), and the ungraded camera footage of
# shot 01_2a (1920x1012, half-float OpenEXR, scene-linear)
FILMFRAMES="03700 03850 03855 04000"
PLATEFRAMES="00100 00300 00500"

sha256() {
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "$1" | cut -d ' ' -f 1
    else
        shasum -a 256 "$1" | cut -d ' ' -f 1
    fi
}

# get URL FILE: downloads URL to FILE unless FILE exists, then checks its checksum
get() {
    if [ ! -f "$2" ]; then
        echo "downloading $1"
        curl -fsSL --retry 3 -o "$2.part" "$1"
        mv "$2.part" "$2"
    fi
    expected=$(sed -n "s/^\([0-9a-f]\{64\}\)  $(basename "$2")\$/\1/p" <<SUMS
a2d96594f3bde692484f16704869551d2f3d5bebbcb3f060e34916f4ff02dc15  graded_edit_final_03700.png
284a005086783225faf8fcb076b11d6d72bae135c7747a42045cb49705330d2b  graded_edit_final_03850.png
1c282aefc8884e64598edbb1c8ead2f7d8ac0208dece713820010fa2363969a7  graded_edit_final_03855.png
535ad4232dbde31193cdaba285539ff56bd61aa1f86f5be2e217b3c0146bfdef  graded_edit_final_04000.png
83db1ac8a6a05964c049bf7160df4b9173316c1b79a71d69c1ff35f5bc0cf56a  03700.png
7537f2ed09d70f94359c601fd97b8ea27e1b26f525a3f4ab13aafa3c51e75f84  03850.png
03b14a2a0b65574cb8d879e21e0eb24b022c78de9b2171d08ddceb695ae7bb9e  03855.png
e0abceab8f033fc4079435d23cb30b14a3d7a0549892c57256e338339f8f6706  04000.png
3dd8f2b7ade0129c4c84ca814c65cd82a0b1a13a2c48320d68670cbfc871eab2  01_2a_00100.exr
ff31ef368dce8945f15a5128c47c117c564a4ec7d0bb8015b146a5f547bc465f  01_2a_00300.exr
4ce3fffbbcdf08e6d858235e67c71f8deca7b414d9e221357fd51b4e22e4cef8  01_2a_00500.exr
SUMS
)
    actual=$(sha256 "$2")
    if [ "$actual" != "$expected" ]; then
        echo "error: $2 has the checksum $actual, expected $expected" >&2
        exit 1
    fi
}

mkdir -p "$folder/footage/2012" "$folder/footage/2013" "$folder/footage/01_2a"
for f in $FILMFRAMES; do
    get "$base/tearsofsteel-1080-png/graded_edit_final_$f.png" "$folder/footage/2012/graded_edit_final_$f.png"
    get "$base/tearsofsteel-1080bis-png/$f.png" "$folder/footage/2013/$f.png"
done
for f in $PLATEFRAMES; do
    get "$base/tearsofsteel-footage-exr/01_2a/linear_hd/01_2a_$f.exr" "$folder/footage/01_2a/01_2a_$f.exr"
done
echo "the frames are in $folder/footage"
