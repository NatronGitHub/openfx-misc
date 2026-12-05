"""One test per case of regression/ and functional/, each run by NatronRenderer."""

import pytest

import natronlib


@pytest.mark.parametrize("name", sorted(natronlib.all_cases()))
def test_case(name, natron):
    """Runs the case in NatronRenderer: it must pass (or skip, saying why)."""
    natron.check(name)
