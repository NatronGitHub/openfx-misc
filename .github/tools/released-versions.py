#!/usr/bin/env python3
"""Writes tests/released-versions.txt: plug-in majors of the previous release.

For each plug-in identifier that a release shipped (the bundles of BUNDLES,
which the file lists on its "# bundles" line), the highest major that the
release registered. smoketest.sh checks the plug-ins of those bundles: no major
is more than 1 above the file's, and a plug-in whose identifier is not in the
file (the release did not ship it) is major 1. A saved project needs at most
one new major per release cycle (an incompatible change), and an unreleased
major changes in place. The bundles that a release does not ship (Test) are not
checked.

The sources are read at the release tag (git show), without building them:
- the sources of the bundles: the PLUGINOBJECTS of <bundle>/Makefile where the
  tag has one (the releases built with make), else the ofxmisc_plugin()
  directories of cmake/OFXMiscPlugins.cmake (without DEBUG_ONLY) and
  Shadertoy/;
- in them, each mRegisterPluginFactoryInstance(p) and the declaration of p,
  "Factory p(identifier, major, minor);" or, for a versioned factory
  (mDeclarePluginFactoryVersioned), "Factory<major> p(identifier, minor);",
  whose identifier and major are literals or macros (#define in the source or
  in the headers of the repository that it includes);
- registrations inside "#ifdef DEBUG" blocks (debug builds only) are left out.
It never guesses about the plug-ins: it stops with an error on a declaration it
cannot evaluate, a macro with two different definitions, or a registration
under "#if 0", in the #else of "#ifndef DEBUG", or under a condition on DEBUG
other than "#ifdef DEBUG", "#if defined(DEBUG)" and their negations (and the
#else of "#ifdef DEBUG"). Any other #if condition is taken as compiled.

After each release (the post-release step in the Maintainer Guide's Releases
checklist), regenerate it and commit the result (the release tag must be
fetched):

    .github/tools/released-versions.py > tests/released-versions.txt

Usage: released-versions.py [TAG]
  TAG: the release tag (default: the newest Natron-X.Y.Z tag that is an
       ancestor of HEAD; release candidates and betas, Natron-X.Y.Z-*, are not
       releases).
"""

import os
import re
import subprocess
import sys

BUNDLES = ("Misc", "CImg", "Shadertoy")
TOP = os.path.dirname(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def git(*args):
    """Runs git in the repository.

    Args:
        *args: the git command and its arguments.

    Returns:
        The standard output of git.

    Raises:
        subprocess.CalledProcessError: git fails.
    """
    return subprocess.run(("git", "-C", TOP) + args, check=True,
                          capture_output=True, text=True,
                          errors="replace").stdout


def version(tag):
    """Returns the version tuple of a Natron-X.Y.Z tag, for sorting.

    Args:
        tag: a Natron-X.Y.Z tag.

    Returns:
        The tuple (X, Y, Z) of integers.
    """
    return tuple(int(x) for x in tag[len("Natron-"):].split("."))


def default_tag():
    """Returns the newest Natron-X.Y.Z tag that is an ancestor of HEAD.

    Release candidates and betas (Natron-X.Y.Z-*) are not releases. Exits with
    an error if there is no such tag.

    Returns:
        The tag name.
    """
    tags = [t for t in git("tag", "--merged", "HEAD", "--list",
                           "Natron-*").split()
            if re.fullmatch(r"Natron-\d+\.\d+\.\d+", t)]
    if not tags:
        sys.exit("released-versions.py: no Natron-X.Y.Z tag is an ancestor"
                 " of HEAD (git fetch --tags)")
    return max(tags, key=version)


def _keep_literal(m):
    """Returns a literal match unchanged and a comment as its newlines."""
    s = m.group(0)
    return s if s[0] != "/" else "\n" * s.count("\n")


def strip_comments(text):
    """Returns the C++ text without its comments.

    Each comment is replaced by its newlines. String and character literals
    are kept as they are: a "//", "/*" or quote inside one starts no comment
    or string. A quote after a letter, a digit or "_" (a digit separator:
    1'000) starts no character literal, except after a u8, u, U or L prefix.

    Args:
        text: the C++ source text.

    Returns:
        The text without its comments.
    """
    return re.sub(r"(?<!\w)(?:u8|[uUL])?'(?:\\.|[^'\\\n])+'"
                  r"|\"(?:\\.|[^\"\\])*\""
                  r"|//[^\n]*|/\*.*?\*/",
                  _keep_literal, text, flags=re.S)


def makefile_sources(tag, files, bundle):
    """Returns the .cpp files of PLUGINOBJECTS in <bundle>/Makefile.

    Args:
        tag: the release tag.
        files: the .cpp files of the tree at tag.
        bundle: the bundle directory.

    Returns:
        The paths in `files` that PLUGINOBJECTS lists, or None if the tag has no
        <bundle>/Makefile.
    """
    try:
        text = git("show", "%s:%s/Makefile" % (tag, bundle))
    except subprocess.CalledProcessError:
        return None
    text = text.replace("\\\n", " ")
    stems = []
    for m in re.finditer(r"^PLUGINOBJECTS\s*\+?=(.*)$", text, re.M):
        stems += [w[:-2] for w in m.group(1).split() if w.endswith(".o")]
    by_stem = {}
    for f in files:
        by_stem.setdefault(os.path.basename(f)[:-4], []).append(f)
    return [f for s in stems for f in by_stem.get(s, [])]


def cmake_sources(tag, files):
    """Returns the .cpp files of the ofxmisc_plugin() directories and Shadertoy.

    Args:
        tag: the release tag.
        files: the .cpp files of the tree at tag.

    Returns:
        The paths in `files` that are directly in a directory of a
        non-DEBUG_ONLY ofxmisc_plugin() line of cmake/OFXMiscPlugins.cmake (or
        listed in its SOURCES), or in Shadertoy/.
    """
    text = re.sub(r"#[^\n]*", "",
                  git("show", "%s:cmake/OFXMiscPlugins.cmake" % tag))
    dirs = ["Shadertoy/"]  # its own bundle, outside the table
    for m in re.finditer(r"^\s*ofxmisc_plugin\(([^)]*)\)", text, re.M):
        words = m.group(1).split()
        if "DEBUG_ONLY" in words:
            continue
        d = words[words.index("DIR") + 1] if "DIR" in words else words[0]
        dirs.append(d.rstrip("/") + "/")
        if "SOURCES" in words:
            dirs += [w for w in words[words.index("SOURCES") + 1:]
                     if w.endswith(".cpp")]
    return [f for f in files
            if any(f == d or (f.startswith(d) and "/" not in f[len(d):])
                   for d in dirs)]


class Source:
    """A source file at the tag, with its #defines and its includes' #defines.

    Attributes:
        tag: the release tag.
        tree: the files of the tree at tag.
        defines: {macro: set of its definitions} of the file and its includes.
        text: the text of the file without comments.
    """

    def __init__(self, tag, path, tree):
        """Reads path at tag and collects its #defines.

        Args:
            tag: the release tag.
            path: the path of the source file.
            tree: the files of the tree at tag.

        Raises:
            subprocess.CalledProcessError: git fails (a file is missing at
                tag).
        """
        self.tag, self.tree = tag, tree
        self.defines = {}
        self.text = self.read(path, set())

    def read(self, path, seen):
        """Reads a file and collects its and its includes' #defines.

        Args:
            path: the path of the file.
            seen: the paths already read; path is added to it.

        Returns:
            The text of path without comments.

        Raises:
            subprocess.CalledProcessError: git fails (a file is missing at
                tag).
        """
        seen.add(path)
        text = strip_comments(git("show", "%s:%s" % (self.tag, path)))
        for m in re.finditer(r'^\s*#\s*include\s*"([^"]+)"', text, re.M):
            inc = os.path.normpath(os.path.join(os.path.dirname(path),
                                                m.group(1)))
            if inc not in self.tree:
                # found through an include directory (-I): the one file of
                # the tree with that path
                found = [f for f in self.tree
                         if f.endswith("/" + m.group(1))]
                inc = found[0] if len(found) == 1 else None
            if inc and inc not in seen:
                self.read(inc, seen)
        for m in re.finditer(r"^\s*#\s*define\s+(\w+)[ \t]+([^\n]*)", text,
                             re.M):
            self.defines.setdefault(m.group(1), set()).add(m.group(2).strip())
        return text

    def value(self, expr, depth=0):
        """Evaluates a string or integer expression of literals and macros.

        Args:
            expr: the expression.
            depth: the macro expansion depth.

        Returns:
            The str or int value of expr.

        Raises:
            ValueError: a token is not a literal or a macro, a macro has
                several different definitions or loops, or the tokens do not
                make one value.
        """
        if depth > 20:
            raise ValueError("macro loop: " + expr)
        out = []
        for tok in re.findall(r'"(?:\\.|[^"\\])*"|\w+|\S', expr.strip()):
            if tok[0] == '"':
                out.append(tok[1:-1])
            elif tok.isdigit():
                out.append(int(tok))
            elif tok in self.defines:
                if len(self.defines[tok]) > 1:
                    raise ValueError(
                        "several definitions of %s: %s"
                        % (tok, " | ".join(sorted(self.defines[tok]))))
                out.append(self.value(next(iter(self.defines[tok])),
                                      depth + 1))
            elif tok in "()":
                continue
            else:
                raise ValueError("cannot evaluate %r in %r" % (tok, expr))
        if len(out) == 1:
            return out[0]
        if all(isinstance(v, str) for v in out):
            return "".join(out)
        raise ValueError("cannot evaluate " + expr)


def debug_only(text, pos):
    """Returns whether pos is in an #if block that only debug builds compile.

    "#ifdef DEBUG" and "#if defined(DEBUG)" are debug-only, their #else is
    not; the #else of "#ifndef DEBUG" and "#if !defined(DEBUG)" is. Any other
    condition that does not name DEBUG (NDEBUG included) is taken as compiled.

    Args:
        text: the C++ text, without comments.
        pos: an offset in text.

    Returns:
        True if pos is in a debug-only block.

    Raises:
        ValueError: pos is under "#if 0" ("#if (0)", "#if false"), in the #else
            or #elif of "#ifndef DEBUG", or under any other condition that
            names DEBUG (#elif included).
    """
    # one entry per open block: "debug" (debug builds only), "ndebug" (#ifndef
    # DEBUG), "else" (its #else or #elif), "zero" (#if 0), "unknown" (another
    # DEBUG condition), or None (any other condition); "else", "zero" and
    # "unknown" raise
    defined = r"defined\s*(?:\(\s*DEBUG\s*\)|\s+DEBUG)"
    stack = []
    for m in re.finditer(r"^\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b"
                         r"([^\n]*)", text[:pos], re.M):
        kind, cond = m.group(1), m.group(2).strip()
        state = None
        if re.search(r"\bDEBUG\b", cond):
            if (kind == "ifdef" and cond == "DEBUG"
                    or kind == "if" and re.fullmatch(defined, cond)):
                state = "debug"
            elif (kind == "ifndef" and cond == "DEBUG"
                  or kind == "if" and re.fullmatch(r"!\s*" + defined, cond)):
                state = "ndebug"
            else:
                state = "unknown"
        elif (kind in ("if", "elif")
              and re.fullmatch(r"\(?\s*(?:0|false)\s*\)?", cond)):
            state = "zero"
        if kind in ("if", "ifdef", "ifndef"):
            stack.append(state)
        elif kind in ("elif", "else") and stack:
            if stack[-1] in ("ndebug", "else"):
                stack[-1] = "else"
            elif stack[-1] == "unknown" or state == "unknown":
                stack[-1] = "unknown"
            else:
                stack[-1] = state if kind == "elif" else None
        elif kind == "endif" and stack:
            stack.pop()
    for bad, why in (("zero", "#if 0"),
                     ("else", "the #else of #ifndef DEBUG"),
                     ("unknown", "a condition on DEBUG of another form")):
        if bad in stack:
            raise ValueError("registration under " + why)
    return "debug" in stack


def plugins(tag):
    """Returns the plug-ins of the bundles of the release build at tag.

    Args:
        tag: the release tag.

    Returns:
        {identifier: highest major}.
    """
    tree = git("ls-tree", "-r", "--name-only", tag).splitlines()
    cpp = [f for f in tree if f.endswith(".cpp")]
    sources = []
    for bundle in BUNDLES:
        found = makefile_sources(tag, cpp, bundle)
        if found is None:
            # no Makefile: a CMake-only release
            sources = cmake_sources(tag, cpp)
            break
        sources += found
    return scan(tag, tree, sorted(set(sources)))


def scan(tag, tree, sources):
    """Returns the factory registrations in sources, at tag.

    Exits with an error on a registration that it cannot classify (under
    "#if 0", in the #else of "#ifndef DEBUG", or under a condition on DEBUG of
    another form), a declaration that it cannot find or evaluate, or an
    identifier that is not a string or a major that is not an integer.

    Args:
        tag: the release tag.
        tree: the files of the tree at tag.
        sources: the source files to scan.

    Returns:
        {identifier: highest major}.
    """
    majors = {}
    for path in sources:
        src = Source(tag, path, tree)
        for m in re.finditer(
                r"\bmRegisterPluginFactoryInstance\s*\(\s*(\w+)\s*\)",
                src.text):
            name = m.group(1)
            try:
                if debug_only(src.text, m.start()):
                    continue
            except ValueError as e:
                sys.exit("released-versions.py: %s:%s: %s: %s"
                         % (tag, path, name, e))
            # "[static] Factory p(identifier, major, minor);", or a versioned
            # factory (mDeclarePluginFactoryVersioned):
            # "[static] Factory<major> p(identifier, minor);"
            decl = list(re.finditer(
                r"^\s*(?:static\s+)?[\w:]+\s*(?:<([^;(]*)>)?\s*"
                r"\b%s\s*\(([^;]*)\)\s*;" % name,
                src.text[:m.start()], re.M))
            if not decl:
                sys.exit("released-versions.py: %s:%s: no declaration of %s"
                         % (tag, path, name))
            targs, args = decl[-1].group(1), split_args(decl[-1].group(2))
            try:
                pid = src.value(args[0])
                major = src.value(args[1] if len(args) == 3
                                  else split_args(targs or "")[-1])
            except (ValueError, IndexError) as e:
                sys.exit("released-versions.py: %s:%s: %s: %s"
                         % (tag, path, name, e))
            if not isinstance(pid, str) or not isinstance(major, int):
                sys.exit("released-versions.py: %s:%s: %s: bad identifier or"
                         " major %r %r" % (tag, path, name, pid, major))
            majors[pid] = max(major, majors.get(pid, major))
    return majors


def split_args(text):
    """Splits text at its top-level commas.

    Args:
        text: the arguments of a call or template, without the brackets.

    Returns:
        The list of arguments (commas in parentheses or strings are kept).
    """
    args, depth, cur = [], 0, ""
    for tok in re.findall(r'"(?:\\.|[^"\\])*"|[(),]|[^"(),]+', text):
        if tok == "," and depth == 0:
            args.append(cur)
            cur = ""
            continue
        depth += {"(": 1, ")": -1}.get(tok, 0)
        cur += tok
    return args + [cur]


def main():
    """Prints the file for the tag of the command line, or the default tag."""
    if (len(sys.argv) > 2
            or (len(sys.argv) == 2 and sys.argv[1].startswith("-"))):
        sys.exit("usage: released-versions.py [TAG]")
    tag = sys.argv[1] if len(sys.argv) == 2 else default_tag()
    if subprocess.run(("git", "-C", TOP, "rev-parse", "--verify", "--quiet",
                       tag + "^{commit}"),
                      capture_output=True).returncode != 0:
        sys.exit("released-versions.py: no tag %s (git fetch --tags)" % tag)
    majors = plugins(tag)
    date = git("log", "-1", "--format=%cs", tag).strip()
    sys.stdout.reconfigure(newline="\n")
    print("# release %s %s" % (tag, date))
    print("# bundles %s" % " ".join(BUNDLES))
    print("# The highest major of each plug-in identifier in the bundles"
          " that the release shipped,")
    print("# read by smoketest.sh. Generated by"
          " .github/tools/released-versions.py:")
    print("# after each release (the post-release step in the Maintainer"
          " Guide's Releases")
    print("# checklist), regenerate it (.github/tools/released-versions.py >")
    print("# tests/released-versions.txt) and commit it.")
    for pid in sorted(majors):
        print("%s %d" % (pid, majors[pid]))


if __name__ == "__main__":
    main()
