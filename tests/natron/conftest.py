"""pytest configuration of the Natron-driven tests (see README.md)."""

import os
import shlex
import subprocess

import pytest

# seconds per case (one NatronRenderer run; a case takes 2 to 4 s), $NATRON_MISC_CASE_TIMEOUT
CASE_TIMEOUT = int(os.environ.get("NATRON_MISC_CASE_TIMEOUT", "60"))
STOP_TIMEOUT = 30  # seconds to wait for the exit after SIGTERM
SKIP = 77  # natronrun.py's exit status for a skipped case
XFAIL = 78  # natronrun.py's exit status for an expected failure (a known Natron bug)
HERE = os.path.dirname(os.path.abspath(__file__))


def pytest_addoption(parser):
    """Adds --natron, --ofx-prefix and --no-skip."""
    group = parser.getgroup("natron", "Natron-driven tests (tests/natron)")
    group.addoption("--natron", default=os.environ.get("NATRON_RENDERER"),
                    help="the NatronRenderer executable (default: $NATRON_RENDERER)")
    group.addoption("--ofx-prefix", default=os.environ.get("OFX_PREFIX"),
                    help="openfx-misc install prefix, whose OFX/Plugins is "
                    "Natron's OFX_PLUGIN_PATH (default: $OFX_PREFIX)")
    group.addoption("--no-skip", action="store_true",
                    help="a skip is a failure: no NatronRenderer or install, or a plug-in "
                    "that Natron does not load (CI, where everything is built)")


def run(command, env, timeout):
    """Runs a command, stopped with SIGTERM after a timeout.

    SIGTERM, never SIGKILL: a wrapper such as natron-lldb.sh must be able to
    clean up. A process that does not exit STOP_TIMEOUT seconds after SIGTERM
    is left running, and reported.

    Args:
        command: the command, a list of arguments.
        env: its environment.
        timeout: seconds.

    Returns:
        (exit status, output): the status is None after a timeout.
    """
    proc = subprocess.Popen(command, env=env, stdin=subprocess.DEVNULL,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, errors="replace")
    try:
        out, _ = proc.communicate(timeout=timeout)
        return proc.returncode, out
    except subprocess.TimeoutExpired:
        proc.terminate()
        try:
            out, _ = proc.communicate(timeout=STOP_TIMEOUT)
            return None, out + "\n(stopped with SIGTERM after %d s)" % timeout
        except subprocess.TimeoutExpired:
            return None, ("(timeout after %d s; process %d did not stop %d s after SIGTERM)"
                          % (timeout, proc.pid, STOP_TIMEOUT))


class Natron:
    """Runs the cases of tests/natron, one NatronRenderer process each."""

    def __init__(self, renderer, prefix, cache, no_skip):
        # $NATRON_WRAPPER: a command that runs NatronRenderer, e.g. a debugger
        # script ("natron-lldb.sh"); split as a shell would
        wrapper = shlex.split(os.environ.get("NATRON_WRAPPER", ""))
        # --cache-dir (the OFX plug-in cache and the images of this session) is newer than some
        # RB-2.6 builds, e.g. the natron_testing package of 2026-11-29; without it, Natron uses
        # its default cache directory
        status, usage = run(wrapper + [renderer, "-h"], os.environ, CASE_TIMEOUT)
        cache_dir = ["--cache-dir", cache] if status == 0 and "--cache-dir" in usage else []
        self.command = wrapper + [renderer, "--no-settings"] + cache_dir + [
            "-t", os.path.join(HERE, "natronrun.py")]
        # (no __pycache__ in the source tree: Natron imports the case modules from it)
        self.env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1",
                        OFX_PLUGIN_PATH=os.path.join(prefix, "OFX", "Plugins"),
                        NATRON_MISC_NO_SKIP="1" if no_skip else "0")

    def check(self, name):
        """Runs case name; fails or skips as the case did."""
        status, out = run(self.command, dict(self.env, NATRON_MISC_CASE=name),
                          CASE_TIMEOUT)
        lines = out.splitlines()
        if status == SKIP:
            reason = next((line[6:] for line in lines if line.startswith("SKIP: ")), out)
            pytest.skip(reason)
        if status == XFAIL:
            pytest.xfail(next((line[7:] for line in lines if line.startswith("XFAIL: ")), out))
        assert status == 0 and "PASS: " + name in lines, (
            "NatronRenderer exit status %s\n%s" % (status, out))


@pytest.fixture(scope="session")
def natron(request, tmp_path_factory):
    """The session's Natron; skips every test if it cannot run (fails with --no-skip)."""
    config = request.config
    no_skip = config.getoption("--no-skip")
    unavailable = pytest.fail if no_skip else pytest.skip
    prefix = config.getoption("--ofx-prefix")
    if not prefix:
        unavailable("no openfx-misc install: use --ofx-prefix or $OFX_PREFIX")
    if not os.path.isdir(os.path.join(prefix, "OFX", "Plugins")):
        unavailable("%s/OFX/Plugins does not exist" % prefix)
    renderer = config.getoption("--natron")
    if not renderer:
        unavailable("no NatronRenderer: use --natron or $NATRON_RENDERER")
    if not os.access(renderer, os.X_OK):
        unavailable("%s is not an executable" % renderer)
    # one cache directory (OFX plug-in cache, images) per session or xdist worker
    return Natron(renderer, os.path.abspath(prefix),
                  str(tmp_path_factory.mktemp("natron-cache")), no_skip)
