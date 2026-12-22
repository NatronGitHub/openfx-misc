# shellcheck shell=bash
# The renders of Exposure, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Exposure (mode: 0 Stops, 1 Lights, 2 Densities, 3 Cineon; colorspace: 0 Linear, 1 Cineon). The
    # default is an identity; +1 stop doubles R, G and B (with Gang on, Green and Blue change by as
    # much as Red), and so do 7.2 printer lights, 0.18 density and 90 Cineon code values; alpha is unchanged
    "Exposure default|net.sf.openfx.ExposurePlugin|filter|*|identity+mean=0.25,0.5,0.125,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none"
    "Exposure +1 stop, ganged|net.sf.openfx.ExposurePlugin|filter|*|notidentity+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=0 red=1"
    "Exposure +1 stop, ganged from Green|net.sf.openfx.ExposurePlugin|filter|*|notidentity+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=0 green=1"

    # Gang with an animated channel: the other two get keys too (Red keyed at t=1 then t=0: at t=1, Green
    # and Blue are +1 stop like Red, not the constant 0 of the last edit)
    "Exposure ganged keys|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-6+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=0 red@1=1 red@0=0 --frames 1"

    # Gang adds the change, not the value: Red 1, Green 0, Blue 0, then Red 1.5 gives 1.5, 0.5, 0.5
    "Exposure ganged change|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.7071068,0.7071068,0.1767767,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none mode=0 gang=0 red=1 gang=1 red=1.5"

    # setting the old value back (as an undo does) takes the change back from the other two: Red 0, Green 0.5
    "Exposure ganged change back|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.25,0.7071068,0.125,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none mode=0 gang=0 green=0.5 gang=1 red=1 red=0"

    # a new key between two keys (linear in hostDemo: Red was 1 at t=1): the change is 0.5, not 1.5
    "Exposure ganged new key|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.7071068,0.7071068,0.1767767,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none mode=0 gang=0 red@0=0 red@2=2 gang=1 red@1=1.5 --frames 1"

    # Adjust In converts Red, Green and Blue (and their keys) into the new unit: +1 stop stays +1 stop as 7.2
    # lights, and back (as an undo does); keyed +1 stop at t=1 stays +1 stop as 90 code values
    "Exposure Adjust In converts|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=0 red=1 mode=1"
    "Exposure Adjust In converts back|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=0 red=1 mode=1 mode=0"
    "Exposure Adjust In converts keys|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=0 red@1=1 red@0=0 mode=3 --frames 1"

    # Gang is off by default: Red alone changes only red
    "Exposure gang off by default|net.sf.openfx.ExposurePlugin|filter|*|notidentity+mean=0.5,0.5,0.125,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none mode=0 red=1"
    "Exposure gang off|net.sf.openfx.ExposurePlugin|filter|*|notidentity+mean=0.5,0.25,0.125,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none mode=0 gang=0 red=1 green=-1"
    "Exposure 7.2 lights|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=1 red=7.2"
    "Exposure 0.18 density|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=2 red=0.18"
    "Exposure 90 code values|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=3 red=90"
    "Exposure alpha unchanged|net.sf.openfx.ExposurePlugin|filter|*|mean=0.5,1,0.25,0.5||-i Source=solid:0.25,0.5,0.125,0.5 -i Mask=none gang=1 mode=0 red=1"
    "Exposure ramp masked|net.sf.openfx.ExposurePlugin|filter|*|nonconst+changed:Source||-i Source=ramp -i Mask=checker:32 gang=1 mode=0 red=1"

    # the Cineon colorspace adds the code values / 1023 (90 / 1023 = 0.0879765)
    "Exposure Cineon colorspace|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-6+mean=0.3379765,0.5879765,0.2129765,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 colorspace=1 mode=3 red=90"

    # Black Point b: output = 2 x + (2 - 1) b / (1 - b) for +1 stop (b = 0.2: + 0.25); with b = 1 and no
    # exposure change, still an identity (b / (1 - b) is infinite)
    "Exposure black point|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-6+mean=0.75,1.25,0.5,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=0 red=1 blackPoint=0.2,0.2,0.2"
    "Exposure black point 1, no change|net.sf.openfx.ExposurePlugin|filter|float|identity+mean=0.25,0.5,0.125,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none blackPoint=1,1,1"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 applies the effect
    # fully, a mask of -0.5 leaves the source; the obsolete version extrapolates (source + 1.5 (effect - source))
    "Exposure +1 stop, mask 1.5|net.sf.openfx.ExposurePlugin|filter|float|mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:1.5,1.5,1.5,1.5 gang=1 mode=0 red=1"
    "Exposure +1 stop, mask -0.5|net.sf.openfx.ExposurePlugin|filter|float|mean=0.25,0.5,0.125,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:-0.5,-0.5,-0.5,-0.5 gang=1 mode=0 red=1"
)
