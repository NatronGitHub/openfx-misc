# shellcheck shell=bash
# The renders of GenerateLUT, sourced by rendertest.sh (see the format of its test
# list there). The contents of the files are also checked against the reference host by
# tests/nuke/test_generatelut.py.
tests+=(
    # the image passes through
    "GenerateLUT|net.sf.openfx.GenerateLUT|filter|*|identity||-i Source=ramp"
    # Generate writes the LUT of a graded pattern of cube size 3 (0.5 v + 0.1), in both formats
    "GenerateLUT generate cube|net.sf.openfx.GenerateLUT|filter|float|identity+lut=lut.cube:3:0.5,0.1||-i Source=file:cms3.pfm file=lut.cube -s generate --frames 0"
    "GenerateLUT generate csp|net.sf.openfx.GenerateLUT|filter|float|identity+lut=lut.csp:3:0.5,0.1||-i Source=file:cms3.pfm file=lut.csp -s generate --frames 0"
    "GenerateLUT generate, file type|net.sf.openfx.GenerateLUT|filter|float|identity+lut=lut.txt:3:0.5,0.1||-i Source=file:cms3.pfm file=lut.txt fileType=2 -s generate --frames 0"
    # the errors (expected): no file, an unknown extension, an input that is not a pattern
    "GenerateLUT no file|net.sf.openfx.GenerateLUT|filter|float||error:no file~Generate: no Output File|-i Source=file:cms3.pfm -s generate --frames 0"
    "GenerateLUT unknown extension|net.sf.openfx.GenerateLUT|filter|float||error:extension~Generate: the extension of the Output File is not .csp or .cube|-i Source=file:cms3.pfm file=lut.txt -s generate --frames 0"
    "GenerateLUT not a pattern|net.sf.openfx.GenerateLUT|filter|float||error:not a pattern~Generate: the input is not the image of a CMSTestPattern|-i Source=ramp file=lut.cube -s generate --frames 0"
)
