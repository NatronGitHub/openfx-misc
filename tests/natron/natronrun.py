"""Runs one case of tests/natron inside NatronRenderer (see README.md).

    NATRON_MISC_CASE=<case> NatronRenderer --no-settings --cache-dir DIR -t natronrun.py

NatronRenderer puts the directory of the script on sys.path. The exit status
(natron.quit) is 0 if the case passed, 77 if it was skipped (the message says
why), 78 if it failed as expected (a known bug of this Natron), 1 if it failed
or passed unexpectedly. With NATRON_MISC_NO_SKIP=1 (pytest --no-skip), a skip is
a failure.
"""

import os
import sys
import traceback

from NatronEngine import natron  # pylint: disable=import-error

import natronlib

SKIP = 77
XFAIL = 78


def main():
    """Runs the case named by $NATRON_MISC_CASE and returns the exit status."""
    name = os.environ.get("NATRON_MISC_CASE", "")
    cases = natronlib.all_cases()
    if name not in cases:
        print("FAIL: unknown case %r (NATRON_MISC_CASE)" % name)
        return 1
    function, args = cases[name]
    try:
        function(natron.getInstance(0), *args)
    except natronlib.Skipped as e:
        if os.environ.get("NATRON_MISC_NO_SKIP") == "1":
            print("FAIL: %s: skipped, and skips are failures here (--no-skip): %s" % (name, e))
            return 1
        print("SKIP: %s" % e)
        return SKIP
    except natronlib.ExpectedFailure as e:
        print("XFAIL: %s" % e)
        return XFAIL
    except natronlib.UnexpectedPass as e:
        print("FAIL: %s: passed, but expected to fail (strict): %s" % (name, e))
        return 1
    except Exception:  # pylint: disable=broad-except
        traceback.print_exc(file=sys.stdout)
        print("FAIL: %s" % name)
        return 1
    print("PASS: %s" % name)
    return 0


status = main()
sys.stdout.flush()
natron.quit(status)
