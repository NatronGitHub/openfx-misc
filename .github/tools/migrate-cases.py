#!/usr/bin/env python3
"""Moves the test cases of the old single files to one file per plug-in.

The compatibility cases of tests/nuke were in one file, tests/nuke/cases.py,
with the parameter-order tables of tests/nuke/test_param_order.py, and the
rendertest.sh cases in the test list of .github/tools/rendertest.sh: nearly
every plug-in pull request edited these three files, and conflicted with every
other one. They are now one module per plug-in, tests/nuke/cases/<Plugin>.py
(<Plugin> as in the test ids, e.g. Merge, BlurCImg), with the shared images
and helpers in tests/nuke/cases/common.py, and one file per plug-in,
.github/tools/rendertest.d/<Plugin>.sh.

This script does that move, deterministically, so that a branch written for
the old layout moves to the new one in one step:

  migrate-cases.py split [DIR]
      Converts the old files of the source tree DIR (default: the current
      directory) in place: tests/nuke/cases.py, the tables of
      tests/nuke/test_param_order.py and the test list of
      .github/tools/rendertest.sh. Files already in the new layout are left
      as they are.

  migrate-cases.py rebase BASE BRANCH [-- GIT-COMMIT-ARGS...]
      Replays the commits BASE..BRANCH of a branch in the old layout onto the
      current HEAD, which is in the new layout: for each commit, its changes
      to the old files become the same changes to the new ones (both sides
      are converted with "split", and their difference applied with
      git apply --3way), and its other changes are applied as they are. Each
      new commit keeps the message and the author of the original one;
      GIT-COMMIT-ARGS are passed to git commit (e.g. -S to sign it). BASE is
      the commit of master that the branch starts from (git merge-base).
      Stops at the first commit that does not apply, with the conflicts in
      the work tree: fix them, commit, and run the command again with the
      next commits (BASE: the commit that stopped).

Typical use, for an open pull request on branch pr/x:

  git switch -c pr/x-migrated origin/master     # the new layout
  .github/tools/migrate-cases.py rebase $(git merge-base pr/x origin/master) \
      pr/x -- -S
  git branch -M pr/x-migrated pr/x             # then force-push

The work tree and the index must be clean, and the branch must have no
merge commits ("rebase" refuses to start otherwise). A branch older than
the twins of the known differences (KNOWN entries without a twin) is first
rebased, in the old layout, onto a master commit from before the move that
has them.

The conversion keeps each case, its comments and its known differences
(KNOWN) with its plug-in; the order of the cases of each plug-in stays the
same. Statements shared by several plug-ins go to common.py, and the
post-processing of the cases (the statements after KNOWN) to
cases/__init__.py. In rendertest.sh, the blocks after the test list go to the
file of the plug-in that they add renders of, and their shell functions to
rendertest.sh, before the loop that sources the files.

The pull requests that changed the plug-in counts (BUNDLES in smoketest.sh,
plugins: in nightly.yml) lose those changes, which plugin-table.py now
computes. A README entry, which "rebase" applies as it is, must be in the
alphabetical order of its section (CI checks it).
"""

import ast
import builtins
import os
import re
import subprocess
import sys
import tempfile

CASES_PY = "tests/nuke/cases.py"
CASES_DIR = "tests/nuke/cases"
PARAM_ORDER_PY = "tests/nuke/test_param_order.py"
RENDERTEST_SH = ".github/tools/rendertest.sh"
RENDERTEST_DIR = ".github/tools/rendertest.d"

# The comment lines of section headers ("# ----- Color"), dropped: each
# plug-in module is its own section.
_SECTION = re.compile(r"^# -{8,}.*$|^# .*-{8,}$")


# The public names of the private names of common.py that the plug-in modules
# read, where the name without its underscore is already taken.
_PUBLIC_NAMES = {"_RGB": "RGB_CHANNELS"}


def plugin_name(identifier):
    """The short name of a plug-in (as harness.plugin_name: the test ids)."""
    plugin = identifier.split(".")[-1]
    plugin = re.sub(r"Plugin$", "", plugin)
    if plugin.startswith("CImg"):
        plugin = plugin[len("CImg"):] + "CImg"
    return plugin[0].upper() + plugin[1:]


class _Source:
    """A Python source and its lines (1-based, as ast's line numbers)."""

    def __init__(self, text):
        self.text = text
        self.lines = text.split("\n")
        self.tree = ast.parse(text)

    def span(self, first, last):
        """Lines first to last (1-based, inclusive), as one string."""
        return "\n".join(self.lines[first - 1:last])


def _stored_names(node):
    """The names that node binds (assigned, loop or function names...)."""
    names = set()
    for n in ast.walk(node):
        if isinstance(n, ast.Name) and isinstance(n.ctx, (ast.Store, ast.Del)):
            names.add(n.id)
        elif isinstance(n, (ast.FunctionDef, ast.ClassDef)):
            names.add(n.name)
        elif isinstance(n, ast.arg):
            names.add(n.arg)
        elif isinstance(n, ast.alias):
            names.add((n.asname or n.name).split(".")[0])
    return names


def _loaded_names(node):
    """The names that node reads."""
    return set(n.id for n in ast.walk(node)
               if isinstance(n, ast.Name) and isinstance(n.ctx, ast.Load))


def _defined(stmt):
    """The module-level names that a statement defines or changes."""
    names = set()
    if isinstance(stmt, (ast.FunctionDef, ast.ClassDef)):
        return {stmt.name}
    if isinstance(stmt, (ast.Import, ast.ImportFrom)):
        return _stored_names(stmt)
    targets = []
    if isinstance(stmt, ast.Assign):
        targets = stmt.targets
    elif isinstance(stmt, (ast.AugAssign, ast.AnnAssign)):
        targets = [stmt.target]
    elif isinstance(stmt, ast.For):
        targets = [stmt.target]
        for s in stmt.body:
            names |= _defined(s)
    elif isinstance(stmt, ast.Expr) and isinstance(stmt.value, ast.Call):
        # X.update(...), X.append(...): changes X
        func = stmt.value.func
        if isinstance(func, ast.Attribute) and isinstance(func.value,
                                                          ast.Name):
            names.add(func.value.id)
    for t in targets:
        for n in ast.walk(t):
            if isinstance(n, ast.Name):
                names.add(n.id)
    return names


def _plain_bound(stmt):
    """The names a statement binds as plain names (not X[...] or X.y)."""
    if isinstance(stmt, (ast.FunctionDef, ast.ClassDef)):
        return {stmt.name}
    names = set()
    targets = []
    if isinstance(stmt, ast.Assign):
        targets = stmt.targets
    elif isinstance(stmt, ast.For):
        targets = [stmt.target]
    for t in targets:
        if isinstance(t, (ast.Name, ast.Tuple, ast.List)):
            names |= set(n.id for n in ast.walk(t) if isinstance(n, ast.Name))
    return names


def _used(stmt):
    """The module-level names a statement reads (outside its own locals)."""
    if isinstance(stmt, (ast.FunctionDef, ast.ClassDef)):
        used = set()
        for part in stmt.decorator_list + [stmt.args] if isinstance(
                stmt, ast.FunctionDef) else stmt.decorator_list:
            used |= _loaded_names(part)
        local = set()
        for s in stmt.body:
            local |= _stored_names(s)
        if isinstance(stmt, ast.FunctionDef):
            local |= set(a.arg for a in ast.walk(stmt.args)
                         if isinstance(a, ast.arg))
        for s in stmt.body:
            used |= _loaded_names(s) - local
        return used
    used = _loaded_names(stmt)
    # comprehension variables and the statement's own plain bindings (loop
    # variables) are not reads of an earlier statement
    for n in ast.walk(stmt):
        if isinstance(n, ast.comprehension):
            used -= _stored_names(n.target)
        elif isinstance(n, ast.Lambda):
            used -= set(a.arg for a in ast.walk(n.args)
                        if isinstance(a, ast.arg))
    if isinstance(stmt, ast.For):
        used -= _plain_bound(stmt)
    return used


def _is_cases_stmt(stmt):
    """Whether a statement adds to CASES (CASES += ..., .append, a loop)."""
    for n in ast.walk(stmt):
        if isinstance(n, ast.Name) and n.id == "CASES":
            return True
    return False


def _operands(node):
    """The operands of a + b + c (list displays, comprehensions...)."""
    if isinstance(node, ast.BinOp) and isinstance(node.op, ast.Add):
        return _operands(node.left) + _operands(node.right)
    return [node]


class _Unit:
    """A part of a CASES statement that belongs to one plug-in module.

    kind "stmt": the whole statement (text: its lines, comments before it
    included); "elt": an element of a list display (text: its lines, with
    the comments before it and a trailing comma); "comp": a comprehension
    or another expression added to CASES (text: its source).
    """

    def __init__(self, kind, text, module, group=None):
        self.kind = kind
        self.text = text
        self.module = module
        self.group = group  # for elt and comp: (statement, operand index)


def _leading(src, first, start):
    """The comment lines from line first up to start (excluded).

    Section headers are dropped, and the blank lines at both ends.
    """
    lines = [l for l in src.lines[first - 1:start - 1]
             if not _SECTION.match(l.strip())]
    while lines and not lines[0].strip():
        lines.pop(0)
    while lines and not lines[-1].strip():
        lines.pop()
    return lines


def _element_text(src, elt, boundary):
    """An element of a display, with its comments and a trailing comma.

    boundary: the last line of what comes before it (the opening bracket
    or the previous element).
    """
    if elt.lineno <= boundary:
        raise ValueError("line %d: an element that does not start a line"
                         % elt.lineno)
    end_line = src.lines[elt.end_lineno - 1]
    rest = end_line[elt.end_col_offset:]
    # (the closing brackets of the display, on the last element's line, are
    # left out: the caller closes it; so is "] + [", the start of the next
    # display joined to it)
    if not re.match(r"^\s*,?\s*([\])}]*\s*,?|\]\s*\+\s*\[)\s*(#.*)?$",
                    rest):
        raise ValueError("line %d: an element followed by %r on its last "
                         "line" % (elt.end_lineno, rest))
    lead = _leading(src, boundary + 1, elt.lineno)
    body = src.span(elt.lineno, elt.end_lineno - 1).split("\n") \
        if elt.end_lineno > elt.lineno else []
    comment = re.search(r"#.*$", rest)
    last = end_line[:elt.end_col_offset] + "," + (
        "  " + comment.group(0) if comment else "")
    return "\n".join(lead + body + [last.rstrip()])


def _close(line, closer):
    """text, whose last line's code ends with a comma, with closer instead
    of that comma."""
    head, _, line = line.rpartition("\n")
    code, sep, comment = line.partition("  # ")
    line = code.rstrip().rstrip(",") + closer + (sep + comment if sep else "")
    return head + "\n" + line if head else line


def _rename(text, renames):
    """text with the names of renames (old -> new) replaced (whole words)."""
    for old, new in renames.items():
        text = re.sub(r"(?<![\w.])%s\b" % re.escape(old), new, text)
    return text


def _blank_lines(text):
    """Two blank lines around the top-level functions and classes (PEP 8),
    before the comment lines just above them."""
    lines = text.split("\n")
    tree = ast.parse(text)
    starts = []
    previous = None
    for stmt in tree.body:
        if previous is not None and (
                isinstance(stmt, (ast.FunctionDef, ast.ClassDef))
                or isinstance(previous, (ast.FunctionDef, ast.ClassDef))):
            first = (stmt.decorator_list[0].lineno if getattr(
                stmt, "decorator_list", None) else stmt.lineno) - 1
            while first > 0 and lines[first - 1].startswith("#"):
                first -= 1
            starts.append(first)
        previous = stmt
    for first in reversed(starts):
        blank = first
        while blank > 0 and not lines[blank - 1].strip():
            blank -= 1
        lines[blank:first] = ["", ""]
    return "\n".join(lines)


class _CasesSplit:
    """The split of an old tests/nuke/cases.py."""

    def __init__(self, text):
        self.src = _Source(text)
        self.ns = {"__name__": "cases_old"}
        body = self.src.tree.body
        self.docstring = None
        if (body and isinstance(body[0], ast.Expr)
                and isinstance(body[0].value, ast.Constant)
                and isinstance(body[0].value.value, str)):
            self.docstring = body[0]
            body = body[1:]
        self.body = body
        self.first_line = {}  # statement -> its first line, comments included
        previous = self.docstring.end_lineno if self.docstring else 0
        for stmt in body:
            self.first_line[id(stmt)] = previous + 1
            previous = stmt.end_lineno
        self.tail_line = previous + 1
        self.modules = {}   # module name -> plug-in identifier
        self.units = []     # (statement index, _Unit), in source order
        self.common = []    # statement indices that go to common.py
        self.owner = {}     # statement index -> module name, or "common"
        self.known = {}     # module -> [(key text, entry text)]
        self.case_module = {}  # id(case) -> the module it goes to
        self._split()

    def _exec(self, stmt):
        exec(compile(ast.Module([stmt], type_ignores=[]), "<cases.py>",
                     "exec"), self.ns)

    def _module_of(self, cases):
        """The module of the cases: that of the plug-in of the first one.

        A loop over the cases of several plug-ins can't be split: it goes to
        the module of the first (with a warning).
        """
        modules = []
        for case in cases:
            plugin = case["ofx"][0]
            module = plugin_name(plugin)
            if self.modules.setdefault(module, plugin) != plugin:
                raise ValueError("plug-ins %s and %s have the same name %s"
                                 % (self.modules[module], plugin, module))
            if module not in modules:
                modules.append(module)
        if not modules:
            raise ValueError("a statement that adds no case to CASES")
        if len(modules) > 1:
            sys.stderr.write(
                "migrate-cases: a loop with the cases of several plug-ins "
                "(%s), in %s.py, with OTHER_PLUGINS: split it by plug-in "
                "to give each its own module\n"
                % (", ".join(modules), modules[0]))
        for case in cases:
            self.case_module[id(case)] = modules[0]
        return modules[0]

    def _eval_cases(self, node):
        """The cases that an expression gives (one case, or a list)."""
        value = eval(compile(ast.Expression(node), "<cases.py>", "eval"),
                     self.ns)
        return [value] if isinstance(value, dict) else list(value)

    def _split(self):
        src = self.src
        start = None   # index of CASES = []
        known = None   # index of KNOWN = {...}
        for i, stmt in enumerate(self.body):
            names = _defined(stmt)
            if (isinstance(stmt, ast.Assign) and names == {"CASES"}
                    and start is None):
                start = i
            elif isinstance(stmt, ast.Assign) and names == {"KNOWN"}:
                known = i
        if start is None or known is None:
            raise ValueError("cases.py: no CASES = [] or no KNOWN = {...}")
        self.start, self.known_index = start, known
        case_units = {}  # statement index -> its units
        self.images_added = {}  # statement index -> the IMAGES it adds
        for i, stmt in enumerate(self.body[:known]):
            before = set(self.ns.get("IMAGES", ()))
            if i == start or i < start or not _is_cases_stmt(stmt):
                self._exec(stmt)
            else:
                case_units[i] = self._case_units(i, stmt)
            self.images_added[i] = set(self.ns.get("IMAGES", ())) - before
        self.case_units = case_units
        self._assign_definitions()
        self._split_known(self.body[known])
        # the statements after KNOWN: DOCUMENTED and ISSUES go to common.py
        # (with the definitions before CASES), the rest is the post-processing
        # of cases/__init__.py
        self.tail = []
        for i in range(known + 1, len(self.body)):
            names = _defined(self.body[i])
            if names & {"ISSUES"}:
                self.tail.append(i)

    def _case_units(self, i, stmt):
        src = self.src
        first = self.first_line[id(stmt)]
        if (isinstance(stmt, ast.AugAssign)
                and isinstance(stmt.target, ast.Name)
                and stmt.target.id == "CASES"):
            units = []
            lead = _leading(src, first, stmt.lineno)
            for k, operand in enumerate(_operands(stmt.value)):
                # a display with an element on its first line (e.g. one
                # case on one line) is one unit, as a comprehension
                if isinstance(operand, (ast.List, ast.Tuple)) and not (
                        operand.elts
                        and operand.elts[0].lineno == operand.lineno):
                    boundary = operand.lineno
                    for elt in operand.elts:
                        node = elt.value if isinstance(elt, ast.Starred) \
                            else elt
                        cases = self._eval_cases(node)
                        self.ns["CASES"].extend(cases)
                        units.append(_Unit("elt", _element_text(
                            src, elt, boundary), self._module_of(cases),
                            (i, k, type(operand).__name__)))
                        units[-1].node = elt
                        boundary = elt.end_lineno
                else:
                    cases = self._eval_cases(operand)
                    self.ns["CASES"].extend(cases)
                    text = ast.get_source_segment(src.text, operand,
                                                  padded=True)
                    units.append(_Unit("comp", text, self._module_of(cases),
                                       (i, k, None)))
                    units[-1].node = operand
            for u in units:
                u.lead = lead
            return units
        before = len(self.ns["CASES"])
        self._exec(stmt)
        cases = self.ns["CASES"][before:]
        text = "\n".join(_leading(src, first, stmt.lineno)
                         + [src.span(stmt.lineno, stmt.end_lineno)])
        if "sorted(IMAGES.items())" in text:
            # the self-tests: the images of common.py only (the images that
            # the plug-in modules add have no self-test)
            text = text.replace("sorted(IMAGES.items())",
                                "sorted(SELF_TEST_IMAGES.items())")
        unit = _Unit("stmt", text, self._module_of(cases))
        unit.lead = []
        unit.node = stmt
        return [unit]

    def _assign_definitions(self):
        """Puts each other statement in a module, or in common.py.

        A statement goes to the module of the cases that read what it
        defines (through other statements too), or to common.py if they are
        cases of several plug-ins. A statement that nothing reads goes with
        the cases that follow it; before CASES = [], with the images (the
        images of the self-tests), to common.py.
        """
        body = self.body[:self.known_index]
        # (the statements that add to IMAGES are found by the images they
        # add, below, not as definitions of IMAGES)
        defs = {}
        for i, stmt in enumerate(body):
            for name in _defined(stmt):
                if name != "IMAGES" or name not in defs:
                    defs.setdefault(name, []).append(i)

        def resolve(i, node):
            """The statements that the names node reads come from: the
            latest one before statement i that defines each (else, in a
            function, the first one after)."""
            found = set()
            for name in _used(node):
                if name not in defs or name == "CASES":
                    continue
                before = [d for d in defs[name] if d < i]
                if before:
                    found.add(before[-1])
                elif isinstance(node, ast.FunctionDef):
                    found.add(defs[name][0])
            found.discard(i)
            return found

        # the readers of each statement: statements, or case units (modules)
        readers = {i: set() for i in range(len(body))}
        for i, stmt in enumerate(body):
            if i in self.case_units:
                for u in self.case_units[i]:
                    for d in resolve(i, u.node):
                        readers[d].add(("module", u.module))
            else:
                for d in resolve(i, stmt):
                    readers[d].add(("stmt", i))
        # the modules whose cases read each image (by name)
        image_users = {}
        for case in self.ns["CASES"]:
            module = self.case_module[id(case)]
            names = [case.get("input")] + list(case.get("nuke_inputs") or [])
            names += list((case.get("clips") or {}).values())
            for name in names:
                if name:
                    image_users.setdefault(name, set()).add(module)
        # the module of the first case unit after each statement
        next_module = {}
        following = "common"
        for i in range(len(body) - 1, -1, -1):
            if i in self.case_units:
                following = self.case_units[i][0].module
            next_module[i] = following
        owner = {}
        for i in range(len(body) - 1, -1, -1):
            if i in self.case_units or i == self.start:
                continue
            mods = set()
            for kind, who in readers[i]:
                mods.add(who if kind == "module" else owner[who])
            for name in self.images_added.get(i, ()):
                mods |= image_users.get(name, set())
            if i < self.start and (self.images_added.get(i)
                                   or "IMAGES" in _defined(body[i])):
                mods = {"common"}
            if not mods:
                mods = {"common" if i < self.start else next_module[i]}
            owner[i] = mods.pop() if len(mods) == 1 else "common"
        self.owner = owner

    def _split_known(self, stmt):
        """Distributes the entries of KNOWN to the modules of their cases."""
        src = self.src
        by_name = {c["name"]: self.case_module[id(c)]
                   for c in self.ns["CASES"]}
        value = stmt.value
        self.known_lead = _leading(src, self.first_line[id(stmt)],
                                   stmt.lineno)
        previous = value.lineno
        self.known_keys = {}  # module -> the keys of its KNOWN entries
        for key, entries in zip(value.keys, value.values):
            key_text = ast.get_source_segment(src.text, key)
            raw_key = key_text
            # the comments before the key: before it in each module
            lead = _leading(src, previous + 1, key.lineno)
            if lead:
                key_text = "\n".join([lead[0].strip()] + lead[1:]
                                     + ["    " + key_text])
            previous = entries.end_lineno
            # a list, or lists joined with +
            for operand in _operands(entries):
                if not isinstance(operand, ast.List) or not all(
                        isinstance(e, ast.Tuple) for e in operand.elts):
                    raise ValueError(
                        "KNOWN, line %d: not a list of (case name, twin): "
                        "a branch older than the twins of the known "
                        "differences must first be rebased on the master "
                        "of just before the move" % operand.lineno)
                boundary = operand.lineno
                for elt in operand.elts:
                    name = ast.literal_eval(elt.elts[0])
                    if name not in by_name:
                        raise ValueError("KNOWN: no case %r" % name)
                    if elt.lineno == operand.lineno:  # [(name, twin)]
                        text = "        %s," % ast.get_source_segment(
                            src.text, elt)
                    else:
                        text = _element_text(src, elt, boundary)
                    self.known.setdefault(by_name[name], []).append(
                        (key_text, text))
                    self.known_keys.setdefault(by_name[name], set()).add(
                        raw_key)
                    boundary = elt.end_lineno

    # ---------------------------------------------------------- output
    def _stmt_text(self, i):
        stmt = self.body[i]
        return "\n".join(_leading(self.src, self.first_line[id(stmt)],
                                  stmt.lineno)
                         + [self.src.span(stmt.lineno, stmt.end_lineno)])

    def module_texts(self, param_tables=None, helpers=()):
        """The texts of the plug-in modules: {module name: text}."""
        param_tables = param_tables or {}
        items = {}  # module -> [(position, text)]
        for i, owner in self.owner.items():
            if owner != "common":
                items.setdefault(owner, []).append(
                    ((i, 0), self._stmt_text(i)))
        for i, units in self.case_units.items():
            by_module = {}
            for u in units:
                by_module.setdefault(u.module, []).append(u)
            for module, mine in by_module.items():
                if mine[0].kind == "stmt":
                    items.setdefault(module, []).append(((i, 0), mine[0].text))
                    continue
                parts = []
                k = None
                for u in mine:
                    if u.kind == "comp":
                        parts.append(u.text)
                        k = None
                    elif u.group[1] != k:
                        k = u.group[1]
                        parts.append(["(" if u.group[2] == "Tuple" else "[",
                                      u.text])
                    else:
                        parts[-1].append(u.text)
                text = " + ".join(
                    p if isinstance(p, str)
                    else "\n".join([p[0]] + p[1:]
                                   + [")" if p[0] == "(" else "]"])
                    for p in parts)
                items.setdefault(module, []).append(
                    ((i, 0), "\n".join(mine[0].lead + ["CASES += " + text])))
        common_names = self.common_names(helpers)
        # the private names of common.py that the modules read lose their
        # underscore (e.g. _sized -> sized)
        # (the identifiers of the old file, that a new name must not take)
        everything = {n.id for n in ast.walk(self.src.tree)
                      if isinstance(n, ast.Name)} | {
            n.name for n in ast.walk(self.src.tree)
            if isinstance(n, (ast.FunctionDef, ast.ClassDef))} | {
            n.arg for n in ast.walk(self.src.tree) if isinstance(n, ast.arg)}
        self.renames = {}
        for module, parts in items.items():
            tree = ast.parse("\n\n".join(t for _, t in parts))
            imported = (_loaded_names(tree) - _stored_names(tree)
                        - {"CASES"}) & common_names
            for name in imported:
                if not name.startswith("_") or name in self.renames:
                    continue
                public = _PUBLIC_NAMES.get(name, name[1:])
                if public in everything:
                    raise ValueError(
                        "%s: a private name of common.py that %s reads, and "
                        "%s is taken: add it to _PUBLIC_NAMES"
                        % (name, module, public))
                self.renames[name] = public
        texts = {}
        for module in sorted(set(items) | set(self.known)):
            if module not in items:
                raise ValueError("KNOWN entries for %s, which has no case"
                                 % module)
            body = [t for _, t in sorted(items[module])]
            known = self.known.get(module)
            if known:
                lines = ["", "", "# Known differences (see common.py and "
                         "README.md): issue -> [(case name, twin)]."]
                lines.append("KNOWN = {")
                key = None
                for key_text, entry in known:
                    if key_text != key:
                        if key is not None:
                            lines[-1] = _close(lines[-1], "],")
                        lines.append("    %s: [" % key_text)
                        key = key_text
                    lines.append(entry)
                lines[-1] = _close(lines[-1], "],")
                lines.append("}")
                body.append("\n".join(lines[2:]))
            others = sorted(set(
                plugin_name(c["ofx"][0]) for c in self.ns["CASES"]
                if self.case_module.get(id(c)) == module) - {module})
            if others:
                body.append(
                    "# The plug-ins of the cases of a loop of this module "
                    "over several plug-ins\n# (see __init__.py).\n"
                    "OTHER_PLUGINS = (%s)" % "".join(
                        '"%s", ' % o for o in others).rstrip(" "))
            if module in param_tables:
                body.append(param_tables[module])
            issues = self.module_issues(param_tables).get(module)
            if issues:
                body.append("# The titles of its issues (xfail reasons).\n"
                            "ISSUES = {\n%s\n}" % "\n".join(issues))
            body = [_rename(t, self.renames) for t in body]
            texts[module] = self._module_file(
                module, body, set(_rename(n, self.renames)
                                  for n in common_names))
        return texts

    def _issues_index(self):
        """The index of the ISSUES statement after KNOWN, or None."""
        return next((i for i in self.tail
                     if _defined(self.body[i]) == {"ISSUES"}), None)

    def module_issues(self, param_tables=None):
        """The entries of ISSUES that one plug-in module alone uses (in its
        KNOWN or PARAM_KNOWN): {module: [entry text]}. The others stay in
        common.py."""
        if getattr(self, "_module_issues", None) is not None:
            return self._module_issues
        self._module_issues, self.moved_issues = {}, set()
        i = self._issues_index()
        if i is None or not isinstance(self.body[i].value, ast.Dict):
            return self._module_issues
        users = {}  # issue -> modules
        for module, keys in self.known_keys.items():
            for key in keys:
                users.setdefault(key, set()).add(module)
        for module, text in (param_tables or {}).items():
            for key in re.findall(r"\((\d+),", text):
                users.setdefault(key, set()).add(module)
        value = self.body[i].value
        boundary = value.lineno
        for key, item in zip(value.keys, value.values):
            key_text = ast.get_source_segment(self.src.text, key)
            lead = _leading(self.src, boundary + 1, key.lineno)
            text = "\n".join(lead + [self.src.span(
                key.lineno, item.end_lineno).rstrip().rstrip(",") + ","])
            boundary = item.end_lineno
            if len(users.get(key_text, ())) == 1:
                module = users[key_text].pop()
                self._module_issues.setdefault(module, []).append(text)
                self.moved_issues.add(key.lineno)
        return self._module_issues

    def _issues_text(self, i):
        """The ISSUES statement of common.py, without the entries that went
        to a module."""
        stmt = self.body[i]
        value = stmt.value
        lines = _leading(self.src, self.first_line[id(stmt)], stmt.lineno)
        lines.append(self.src.lines[stmt.lineno - 1][:value.col_offset + 1])
        boundary = value.lineno
        for key, item in zip(value.keys, value.values):
            if key.lineno not in self.moved_issues:
                lines += _leading(self.src, boundary + 1, key.lineno)
                lines.append(self.src.span(key.lineno, item.end_lineno)
                             .rstrip().rstrip(",") + ",")
            boundary = item.end_lineno
        lines.append("}")
        return "\n".join(lines)

    def init_text(self):
        """The text of cases/__init__.py: INIT_HEAD, then the statements
        after KNOWN that are not in common.py (the known differences and
        their twins)."""
        tail = set(self.tail)
        post = [self._stmt_text(i)
                for i in range(self.known_index + 1, len(self.body))
                if i not in tail]
        return INIT_HEAD + "\n".join(post) + "\n"

    def common_names(self, helpers=()):
        """The module-level names that common.py defines.

        Args:
            helpers: the texts of the parameter-order helpers.
        """
        names = set()
        for i in self._common_indices():
            names |= _defined(self.body[i])
        for text in helpers:
            names |= _stored_names(ast.parse(text))
        return names | {"SELF_TEST_IMAGES"}

    def _common_indices(self):
        return ([i for i, o in sorted(self.owner.items()) if o == "common"]
                + [i for i in self.tail])

    def _module_file(self, module, body, common_names):
        plugin = self.modules[module]
        code = "\n\n".join(body)
        # the names read and not defined here: from common.py
        tree = ast.parse(code)
        local = _stored_names(tree) | {"CASES"}
        used = _loaded_names(tree) - local
        imports = sorted(n for n in used if n in common_names)
        unknown = sorted(n for n in used if n not in common_names
                         and n not in dir(builtins) and n != "math")
        if unknown:
            raise ValueError("%s: names defined in no common statement: %s"
                             % (module, " ".join(unknown)))
        head = ['"""The compatibility cases of %s (%s)."""' % (module, plugin),
                ""]
        if "math" in used:
            head += ["import math", ""]
        if imports:
            line = "from cases.common import " + ", ".join(imports)
            if len(line) <= 79:
                rows = [line]
            else:
                rows = []
                line = "from cases.common import ("
                for name in imports:
                    piece = name + ", "
                    if len(line) + len(piece) > 79:
                        rows.append(line.rstrip())
                        line = "    "
                    line += piece
                rows.append(line.rstrip(", ") + ")")
            head += rows + [""]
        head += ["CASES = []", ""]
        text = "\n".join(head) + "\n" + code + "\n"
        return _blank_lines(re.sub(r"\n{4,}", "\n\n\n", text))

    def common_text(self, extra):
        """The text of common.py."""
        parts = []
        if self.docstring is not None:
            parts.append(self.src.span(
                self.docstring.lineno, self.docstring.end_lineno).replace(
                    '"""The cases and input images of the compatibility tests '
                    '(harness.py).',
                    '"""The images, helpers and constants that the cases of '
                    'several plug-ins\nshare (see __init__.py).').replace(
                    "Cases: CASES is a list of dicts with",
                    "Cases: the CASES of each plug-in module are dicts with"))
        before, after = [], []
        issues = self._issues_index()
        self.module_issues()
        for i in self._common_indices():
            text = self._issues_text(i) if i == issues and \
                self.moved_issues else self._stmt_text(i)
            (before if i < self.start else after).append(text)
        parts += before
        parts.append("# The images of the self-tests (the noop cases): those "
                     "above; the plug-in\n# modules add theirs to IMAGES, "
                     "without a self-test.\nSELF_TEST_IMAGES = dict(IMAGES)")
        parts += after
        parts += extra
        known = ["# The known differences are in the KNOWN of each plug-in "
                 "module."]
        if self.known_lead:
            known = self.known_lead + known
        parts.append("\n".join(known))
        text = _rename("\n\n".join(parts) + "\n", self.renames)
        return _blank_lines(re.sub(r"\n{4,}", "\n\n\n", text))


# The cases/__init__.py text before the post-processing of the cases (the
# statements after KNOWN in the old cases.py).
INIT_HEAD = '''\
"""The cases and input images of the compatibility tests (harness.py).

One module per plug-in, <Plugin>.py, with the shared images, helpers and
constants in common.py, whose docstring gives the format of IMAGES and of
the cases. <Plugin> is the name of the plug-in in the test ids
(plugin_name): the last part of its identifier, without a final "Plugin",
with a "CImg" prefix moved to the end, and with a capital first letter
(net.sf.openfx.MergePlugin: Merge.py, net.sf.cimg.CImgBlur: BlurCImg.py).
Each plug-in module defines:
- CASES: its cases, in their order (the tests of a plug-in keep it);
- OTHER_PLUGINS (optional): the other plug-ins whose cases it makes, in a
  loop over several plug-ins (each other case belongs in its own module);
- KNOWN (optional): its known differences, issue -> [(case name, twin)]
  (see common.py);
- ISSUES (optional): the titles of the issues that only it uses (those of
  the issues of several plug-ins are in common.py);
- PARAM_EXCLUDED, PARAM_NAMES, PARAM_KNOWN (optional): its entries in the
  tables of test_param_order.py.
A module adds its own images to common.IMAGES (they have no self-test).

This package gathers them: CASES (every case, then the passing twins of the
known differences), ISSUES, and the names of common.py (WIDTH, IMAGES...).
The modules are found by name, and gathered in the C order of their names:
adding a plug-in adds a module and edits no shared file.
"""

import importlib
import math
import pkgutil
import re

from cases import common

# The names of common.py (WIDTH, HEIGHT, PAR, IMAGES, Script, case...).
globals().update((_k, _v) for _k, _v in vars(common).items()
                 if not _k.startswith("_"))


def plugin_name(identifier):
    """The short name of a plug-in, for test ids and module names.

    It is the last part of the OFX identifier, without "Plugin" and with
    "CImg" at the end (e.g. Merge, BlurCImg).
    """
    plugin = identifier.split(".")[-1]
    plugin = re.sub(r"Plugin$", "", plugin)
    if plugin.startswith("CImg"):
        plugin = plugin[len("CImg"):] + "CImg"
    return plugin[0].upper() + plugin[1:]


ISSUES = dict(common.ISSUES)

# The plug-in modules: name -> module (every module but common).
MODULES = {}
for _info in sorted(pkgutil.iter_modules(__path__), key=lambda m: m.name):
    if _info.name == "common":
        continue
    if not _info.name[:1].isupper():
        raise ValueError("cases/%s.py: a module of cases is named as its "
                         "plug-in (<Plugin>.py)" % _info.name)
    MODULES[_info.name] = importlib.import_module("cases." + _info.name)

# The OFX identifier of the plug-in of each module.
PLUGINS = {}
CASES = []
KNOWN = {}
for _name, _module in MODULES.items():
    _others = getattr(_module, "OTHER_PLUGINS", ())
    for _c in _module.CASES:
        _plugin = plugin_name(_c["ofx"][0])
        if _plugin == _name:
            PLUGINS.setdefault(_name, _c["ofx"][0])
        elif _plugin not in _others:
            raise ValueError("cases/%s.py: case %r is of %s (cases/%s.py)"
                             % (_name, _c["name"], _plugin, _plugin))
    if _name not in PLUGINS:
        raise ValueError("cases/%s.py: no case of %s" % (_name, _name))
    CASES += _module.CASES
    for _known, _entries in getattr(_module, "KNOWN", {}).items():
        KNOWN.setdefault(_known, []).extend(_entries)
    for _issue, _title in getattr(_module, "ISSUES", {}).items():
        if ISSUES.setdefault(_issue, _title) != _title:
            raise ValueError("cases/%s.py: issue %d has another title in "
                             "another module" % (_name, _issue))


def table(name):
    """A test_param_order.py table: plug-in identifier -> the value of the
    module-level name (e.g. PARAM_NAMES) of each module that defines it."""
    return {PLUGINS[m]: getattr(module, name)
            for m, module in MODULES.items() if hasattr(module, name)}


# The cases of two modules can't have the same name (the test ids).
_SEEN = set()
for _c in CASES:
    if _c["name"] in _SEEN:
        raise ValueError("two cases named %r" % _c["name"])
    _SEEN.add(_c["name"])
'''


# ------------------------------------------------------ test_param_order.py
_PARAM_TABLES = ("EXCLUDED", "NAMES", "KNOWN")
PARAM_TABLES_BLOCK = '''\
# The plug-ins that are not compared, with the reason; our param name -> Nuke
# knob name, by plug-in (before COMMON_NAMES); the known differences:
# plug-in -> (the GitHub issue that records it, the params common with the
# Nuke node, as Nuke knob names, in our order). The test is an expected
# failure only while the common params keep exactly this order, so a new
# misorder fails; a fixed order passes (a strict XPASS). Each is in the
# module of its plug-in (cases/<Plugin>.py: PARAM_EXCLUDED, PARAM_NAMES,
# PARAM_KNOWN).
EXCLUDED = cases.table("PARAM_EXCLUDED")
NAMES = cases.table("PARAM_NAMES")
KNOWN = cases.table("PARAM_KNOWN")

# The short titles of the issues (xfail reasons).
ISSUES = cases.ISSUES
'''


def _param_helpers(tree):
    """The private helpers that the tables use: {_NAME: PARAM_NAME}.

    They are the top-level assignments of a private name (_AREA,
    _DIRBLUR2_NAMES) that a value of EXCLUDED, NAMES or KNOWN reads; they
    go to common.py, renamed PARAM_<NAME>.
    """
    private = set()
    used = set()
    for stmt in tree.body:
        if not isinstance(stmt, ast.Assign):
            continue
        names = _defined(stmt)
        if names & set(_PARAM_TABLES) and isinstance(stmt.value, ast.Dict):
            used |= {n.id for v in stmt.value.values for n in ast.walk(v)
                     if isinstance(n, ast.Name)}
        elif len(names) == 1 and next(iter(names)).startswith("_"):
            private |= names
    return {n: "PARAM_" + n.lstrip("_") for n in sorted(private & used)}


def _rename_helpers(text, helpers):
    """_AREA -> PARAM_AREA, etc."""
    for old, new in helpers.items():
        text = re.sub(r"\b%s\b" % old, new, text)
    return text


def split_param_order(text):
    """Splits the tables of an old test_param_order.py.

    Returns:
        (the new text of test_param_order.py, {module: table text},
        the helper definitions for common.py).
    """
    src = _Source(text)
    names_map = _param_helpers(src.tree)
    tables = {}
    helpers = []
    remove = []
    previous = 0
    for stmt in src.tree.body:
        first = previous + 1
        previous = stmt.end_lineno
        names = _defined(stmt)
        if isinstance(stmt, ast.Assign) and names & set(names_map):
            name = names.pop()
            lead = _leading(src, first, stmt.lineno)
            body = src.span(stmt.lineno, stmt.end_lineno)
            helpers.append("\n".join(
                lead + [_rename_helpers(body, names_map)]))
            remove.append((first, stmt.end_lineno))
        elif isinstance(stmt, ast.Assign) and names in (
                {"EXCLUDED"}, {"NAMES"}, {"KNOWN"}, {"ISSUES"}):
            name = names.pop()
            remove.append((first, stmt.end_lineno))
            if name == "ISSUES":
                if stmt.value.keys:
                    raise ValueError("test_param_order.py: ISSUES entries: "
                                     "move them to cases/common.py ISSUES")
                continue
            boundary = stmt.value.lineno
            for key, value in zip(stmt.value.keys, stmt.value.values):
                plugin = ast.literal_eval(key)
                lead = _leading(src, boundary + 1, key.lineno)
                boundary = value.end_lineno
                # the value's lines, 4 spaces less indented (at the top
                # level); a value that starts on the next line in parentheses
                lines = ast.get_source_segment(src.text, value).split("\n")
                lines = [lines[0]] + [l[4:] if l.startswith("    ") else l
                                      for l in lines[1:]]
                if value.lineno != key.lineno:
                    lines = ["(", "    " + lines[0]] + lines[1:]
                    lines[-1] += ")"
                comment = re.search(r"#.*$", src.lines[value.end_lineno - 1][
                    value.end_col_offset:])
                if comment:
                    lines[-1] += "  " + comment.group(0)
                table = "PARAM_" + name
                tables.setdefault(plugin_name(plugin), []).append(
                    "\n".join(lead + ["%s = %s" % (
                        table, _rename_helpers("\n".join(lines), names_map))]))

    if not remove:
        return text, {}, []
    lines = src.lines
    first = min(r[0] for r in remove)
    keep = [l for n, l in enumerate(lines, 1)
            if not any(a <= n <= b for a, b in remove)]
    insert = len([n for n in range(1, first)
                  if not any(a <= n <= b for a, b in remove)])
    while insert and not keep[insert - 1].strip():
        insert -= 1
    new = keep[:insert] + ["", ""] \
        + PARAM_TABLES_BLOCK.rstrip("\n").split("\n") + ["", ""] \
        + keep[insert:]
    out = re.sub(r"\n{4,}", "\n\n\n", "\n".join(new))
    out = out.replace("compatibility cases (cases.py)",
                      "compatibility cases (cases/)")
    texts = {m: "# Parameter order (test_param_order.py).\n" + "\n".join(t)
             for m, t in tables.items()}
    return out, texts, helpers


# ------------------------------------------------------------ rendertest.sh
RENDERTEST_LOOP = '''\

# The test list is in rendertest.d, one file per plug-in, sourced in the C
# locale order of their names: each adds its renders to tests (tests+=(...)),
# in the format above. The file of a plug-in is <Plugin>.sh: the last part of
# its identifier, without a final "Plugin", with a "CImg" prefix moved to the
# end, and with a capital first letter (net.sf.openfx.MergePlugin: Merge.sh,
# net.sf.cimg.CImgBlur: BlurCImg.sh; the names of the tests/nuke modules).
tests=()
while IFS= read -r _f; do
    [ -f "$_f" ] || continue  # (no file: the pattern itself)
    # shellcheck source=/dev/null
    . "$_f"
done < <(printf '%s\\n' "$tools"/rendertest.d/*.sh | LC_ALL=C sort)
unset _f
[ ${#tests[@]} -gt 0 ] ||
    { echo "rendertest: no test in $tools/rendertest.d"; exit 1; }
'''

# The comments and messages of rendertest.sh that name its test list.
_RENDERTEST_TEXT = (
    ("(the first field of the test\n# list below) matches",
     "(the first field of the test\n# list, rendertest.d/*.sh) matches"),
    ('Update the test list of $0."',
     'Update its entry in $tools/rendertest.d."'),
    # the directory of the script, before rendertest.sh changes directory
    # (rendertest.d is read after that)
    ('. "$(dirname "$0")/lib.sh"\n',
     '# the directory of this script (rendertest.d, lib.sh), before the cd to '
     'the work\n# directory\ntools=$(CDPATH=\'\' cd -- "$(dirname -- "$0")" && '
     'pwd)\n. "$tools/lib.sh"\n'),
)

# The blocks after the test list that add to it, and their plug-in file.
_RENDERTEST_BLOCKS = (
    ("for _p in \"Transform|", "Transform"),
    ("_merge_a=", "Merge"),
    ("if [ -n \"$shadertoy_bundle\" ]", "Shadertoy"),
)


# The tile loop of the old rendertest.sh: for each transform plug-in, its tile
# renders and those of its masked version. It becomes a function of
# rendertest.sh, _tile_renders, called from the file of each plug-in.
# pylint: disable=line-too-long
_TILE_LOOP_BODY = """\
    IFS='|' read -r _name _plain _masked _params _tiles _masked_tiles <<< "$_p"
    for _bo in 0 1; do
        for _tile in $_tiles; do
            _where=${_tile%%=*}
            _where=${_where//_/ }
            _args="-i Source=checker:3 $_params filter=Lanczos6 downscaleFiltering=Exact black_outside=$_bo --frames 0 --window ${_tile#*=}"
            _expect=nonconst+tile
            [ $_bo = 0 ] || _expect=tile
            tests+=("$_name black outside $_bo $_where tile|net.sf.openfx.$_plain|filter|float|$_expect||$_args")
            case " $_masked_tiles " in
                *" ${_tile%%=*} "*)
                    tests+=("$_name masked mix 0.5 black outside $_bo $_where tile|net.sf.openfx.$_masked|general|float|nonconst+tile||-i Mask=ramp mix=0.5 $_args") ;;
            esac
        done
    done"""
_TILE_FUNCTION = """\
# _tile_renders NAME ID PARAMS TILES [masked]: the tile renders of the transform plug-in ID (NAME in
# their labels) with PARAMS, Black Outside off and on, on checker:3 with Lanczos6, one for each
# TILE (WHERE=x1,y1,x2,y2); with "masked", those of its masked version (general context, Mask ramp,
# Mix 0.5).
# shellcheck disable=SC2329  # called in rendertest.d
_tile_renders() {
    local _name=$1 _id=$2 _params=$3 _tiles=$4 _masked=${5:-} _bo _tile _where _args _expect
    for _bo in 0 1; do
        for _tile in $_tiles; do
            _where=${_tile%%=*}
            _where=${_where//_/ }
            _args="-i Source=checker:3 $_params filter=Lanczos6 downscaleFiltering=Exact black_outside=$_bo --frames 0 --window ${_tile#*=}"
            if [ -z "$_masked" ]; then
                _expect=nonconst+tile
                [ "$_bo" = 0 ] || _expect=tile
                tests+=("$_name black outside $_bo $_where tile|net.sf.openfx.$_id|filter|float|$_expect||$_args")
            else
                tests+=("$_name masked mix 0.5 black outside $_bo $_where tile|net.sf.openfx.$_id|general|float|nonconst+tile||-i Mask=ramp mix=0.5 $_args")
            fi
        done
    done
}"""
# pylint: enable=line-too-long


def _tile_loop(block):
    """The tile loop block, as (the lines of the function and its comments
    for rendertest.sh, {plug-in name: the text of its call}), or None if
    the block is not that loop (then it stays as it is)."""
    lines = block.split("\n")
    head = next((n for n, l in enumerate(lines)
                 if l.startswith("for _p in ")), None)
    if head is None:
        return None
    end = head
    while not lines[end].rstrip().endswith("; do"):
        end += 1
    done = lines.index("done", end)
    if "\n".join(lines[end + 1:done]) != _TILE_LOOP_BODY or \
            not all(l.startswith("unset _p ") for l in lines[done + 1:]):
        sys.stderr.write("migrate-cases: the tile loop of rendertest.sh is "
                         "not the expected one: kept as it is\n")
        return None
    comment = [l for l in lines[:head] if l.startswith("#")]
    comment = "\n".join(comment).replace(
        "next\n# to the Lanczos6 prefilter tiles above:",
        "next\n# to the Lanczos6 prefilter tiles of Transform.sh:").split("\n")
    calls = {}
    for item in re.findall(r'"([^"]*)"', "\n".join(lines[head:end + 1])):
        name, plain, masked, params, tiles, masked_tiles = item.split("|")
        mine = [t for t in tiles.split()
                if t.split("=")[0] in masked_tiles.split()]
        for ident, spec, extra in ((plain, tiles, ""),
                                   (masked, " ".join(mine), " masked")):
            module = plugin_name("net.sf.openfx." + ident)
            calls[module] = (
                "# The tile renders of %s (see _tile_renders in "
                "rendertest.sh).\n_tile_renders \"%s\" %s \"%s\" \\\n"
                "    \"%s\"%s" % (module, name, ident, params, spec, extra))
    return comment + _TILE_FUNCTION.split("\n"), calls



def _take_functions(block, functions, unset_functions):
    """Moves the shell functions of a block, their comments (from the line
    "# NAME ...") and their unset -f lines to functions and unset_functions.

    Returns:
        The rest of the block.
    """
    rest = []
    inside = False
    for line in block:
        if inside:
            functions.append(line)
            inside = line != "}"
        elif re.match(r"^[A-Za-z_][A-Za-z0-9_]*\(\) *\{$", line):
            fname = line.split("(")[0]
            n = len(rest)
            while n and rest[n - 1].startswith("#") and \
                    not rest[n - 1].startswith("# " + fname + " "):
                n -= 1
            if not (n and rest[n - 1].startswith("# " + fname + " ")):
                n = len(rest) + 1  # no comment of its own
            lead, rest = rest[n - 1:], rest[:n - 1]
            functions.extend(lead + [
                "# shellcheck disable=SC2329  # called in rendertest.d",
                line])
            inside = True
        elif line.startswith("unset -f "):
            unset_functions.append(line)
        else:
            rest.append(line)
    return rest


def _split_unsets(blocks):
    """Splits the unset lines of the blocks: each file unsets the variables
    that it assigns."""
    texts = {n: "\n".join(b) for n, b in blocks.items()}

    def assigned(text, var):
        return re.search(r"(^|[\s;(])%s=|read\b[^\n]*\s%s([\s;]|$)"
                         % (var, var), text, re.M)
    unset = {n: set(" ".join(re.findall(r"^unset ([^-].*)$", t, re.M))
                    .split()) for n, t in texts.items()}
    moved = {}
    for name, block_list in blocks.items():
        for k, b in enumerate(block_list):
            out = []
            for line in b.split("\n"):
                if not line.startswith("unset ") or line.startswith("unset -"):
                    out.append(line)
                    continue
                keep = []
                for var in line.split()[1:]:
                    owners = [n for n, t in texts.items() if assigned(t, var)]
                    for owner in owners:
                        if owner != name and var not in unset[owner]:
                            unset[owner].add(var)
                            moved.setdefault(owner, []).append(var)
                    if name in owners or not owners:
                        keep.append(var)
                if keep:
                    out.append("unset " + " ".join(keep))
            block_list[k] = "\n".join(out)
    for name, var_list in moved.items():
        blocks[name][-1] += "\nunset " + " ".join(var_list)


def split_rendertest(text):
    """Splits the test list of an old rendertest.sh.

    Returns:
        (the new text of rendertest.sh, {plug-in name: file text}).
    """
    lines = text.split("\n")
    try:
        start = lines.index("tests=(")
    except ValueError:
        return text, {}
    end = lines.index(")", start)
    # the variables of the ContactSheet renders, just before the list: in the
    # ContactSheetOFX file
    prefix = {}
    first = start
    for n in range(start - 1, 0, -1):
        if lines[n].startswith("# ContactSheet (filter context)"):
            first = n
            break
    if first < start:
        prefix["ContactSheetOFX"] = [l for l in lines[first:start]
                                     if l.strip()]
    # the blocks after the list, up to the first function (keep_render)
    stop = next(n for n in range(end + 1, len(lines))
                if lines[n].startswith("# RENDERTEST_KEEP: keep the status"))
    files = {}
    group_comment = []
    group_has_entries = False
    seen = set()  # (file, comment group): each comment once per file
    for line in lines[start + 1:end]:
        stripped = line.strip()
        if not stripped:
            group_comment, group_has_entries = [], False
            continue
        if stripped.startswith("#"):
            if group_has_entries:
                group_comment, group_has_entries = [], False
            group_comment.append(line)
            continue
        m = re.match(r'^    "([^"|]*)\|([^|]*)\|', line)
        if not m:
            raise ValueError("rendertest.sh: not an entry: %r" % line)
        name = plugin_name(m.group(2))
        entries = files.setdefault(name, [])
        key = (name, id(group_comment))
        if group_comment and key not in seen:
            seen.add(key)
            if entries:
                entries.append("")
            entries.extend(group_comment)
        elif not group_comment and entries and entries[-1] != "" and \
                not group_has_entries:
            entries.append("")
        entries.append(line)
        group_has_entries = True
    # the blocks after the list: comments, then code, up to a blank line or
    # the next comment after the code
    blocks = {}
    block = []
    current = None
    functions = []  # the shell functions of the blocks: in rendertest.sh
    unset_functions = []
    for line in lines[end + 1:stop] + [""]:
        starts = line.startswith("#") and block and \
            not block[-1].startswith("#")
        if line.strip() and not starts:
            block.append(line)
            continue
        if block:
            block = _take_functions(block, functions, unset_functions)
            code = [l for l in block if not l.startswith("#")]
            name = next((n for marker, n in _RENDERTEST_BLOCKS
                         if code and code[0].startswith(marker)), None)
            if name is None:
                # the first plug-in that the block adds renders of
                m = re.search(r'tests\+=\("[^"|]*\|([^|$]+)\|',
                              "\n".join(code))
                name = m and plugin_name(m.group(1))
            if name is not None:
                blocks.setdefault(name, []).append("\n".join(block))
                current = name
            elif current is None:
                raise ValueError("rendertest.sh: a block after the test "
                                 "list that is not known: %r" % block[0])
            elif block:
                # the rest of the block before
                blocks[current][-1] += "\n" + "\n".join(block)
        block = [line] if line.strip() else []
    for name in list(blocks):
        for k, b in enumerate(blocks[name]):
            tile = _tile_loop(b)
            if tile is None:
                continue
            functions[:0] = tile[0]
            unset_functions.append("unset -f _tile_renders")
            del blocks[name][k]
            for module, call in tile[1].items():
                blocks.setdefault(module, []).append(call)
            break
    blocks = {n: b for n, b in blocks.items() if b}
    _split_unsets(blocks)
    texts = {}
    for name in sorted(set(files) | set(blocks)):
        out = ["# shellcheck shell=bash",
               "# The renders of %s, sourced by rendertest.sh (see the format "
               "of its test" % name,
               "# list there)."] + prefix.get(name, [])
        if name in files:
            out += ["tests+=("] + files[name] + [")"]
        for b in blocks.get(name, []):
            out += [b]
        variables = [m.group(1) for l in prefix.get(name, [])
                     for m in [re.match(r"^(\w+)=", l)] if m]
        if variables:
            out.append("unset " + " ".join(variables))
        texts[name] = "\n".join(out) + "\n"
    loop = RENDERTEST_LOOP.rstrip("\n").split("\n")
    if functions:
        loop = ["", "# The functions that the files of rendertest.d use."] \
            + functions + loop + unset_functions
    new = lines[:first] + loop \
        + lines[stop - 1 if not lines[stop - 1].strip() else stop:]
    new = "\n".join(new)
    for old, replacement in _RENDERTEST_TEXT:
        new = new.replace(old, replacement)
    return new, texts


# -------------------------------------------------------------------- split
def split_tree(root):
    """Converts the old files of the tree root (see the module docstring)."""
    changed = False
    path = os.path.join(root, PARAM_ORDER_PY)
    param_tables, helpers = {}, []
    if os.path.exists(os.path.join(root, CASES_PY)):
        with open(path) as f:
            new, param_tables, helpers = split_param_order(f.read())
        with open(path, "w") as f:
            f.write(new)
        with open(os.path.join(root, CASES_PY)) as f:
            old = f.read()
        split = _CasesSplit(old)
        outdir = os.path.join(root, CASES_DIR)
        os.makedirs(outdir, exist_ok=True)
        for name in os.listdir(outdir):
            if name[:1].isupper() and name.endswith(".py"):
                os.remove(os.path.join(outdir, name))
        for module, text in split.module_texts(param_tables,
                                                helpers).items():
            with open(os.path.join(outdir, module + ".py"), "w") as f:
                f.write(text)
        with open(os.path.join(outdir, "common.py"), "w") as f:
            f.write(split.common_text(helpers))
        with open(os.path.join(outdir, "__init__.py"), "w") as f:
            f.write(split.init_text())
        missing = set(param_tables) - set(split.modules)
        if missing:
            raise ValueError("test_param_order.py: tables for plug-ins "
                             "without cases: %s" % " ".join(sorted(missing)))
        os.remove(os.path.join(root, CASES_PY))
        changed = True
    path = os.path.join(root, RENDERTEST_SH)
    with open(path) as f:
        old = f.read()
    new, texts = split_rendertest(old)
    if texts:
        outdir = os.path.join(root, RENDERTEST_DIR)
        os.makedirs(outdir, exist_ok=True)
        for name in os.listdir(outdir):
            if name.endswith(".sh"):
                os.remove(os.path.join(outdir, name))
        for name, text in texts.items():
            with open(os.path.join(outdir, name + ".sh"), "w") as f:
                f.write(text)
        with open(path, "w") as f:
            f.write(new)
        changed = True
    return changed


# ------------------------------------------------------------------- rebase
_OLD_FILES = (CASES_PY, PARAM_ORDER_PY, RENDERTEST_SH)


def _git(*args, **kwargs):
    return subprocess.run(("git",) + args, check=True, text=True,
                          stdout=subprocess.PIPE, **kwargs).stdout


def _converted(commit, work):
    """The old files of commit, converted, in the directory work."""
    for path in _OLD_FILES:
        try:
            text = _git("show", "%s:%s" % (commit, path))
        except subprocess.CalledProcessError:
            continue
        os.makedirs(os.path.join(work, os.path.dirname(path)), exist_ok=True)
        with open(os.path.join(work, path), "w") as f:
            f.write(text)
    if os.path.exists(os.path.join(work, RENDERTEST_SH)):
        split_tree(work)
        # (its mode in the repository, for git apply)
        os.chmod(os.path.join(work, RENDERTEST_SH), 0o755)
    # the blobs, for git apply --3way
    for top, _, names in os.walk(work):
        for name in names:
            _git("hash-object", "-w", os.path.join(top, name))


def _converted_diff(parent, commit):
    """The changes of commit to the old files, as a patch of the new ones."""
    with tempfile.TemporaryDirectory() as tmp:
        a, b = os.path.join(tmp, "a"), os.path.join(tmp, "b")
        os.makedirs(a)
        os.makedirs(b)
        _converted(parent, a)
        _converted(commit, b)
        diff = subprocess.run(
            ["git", "diff", "--no-index", "--full-index", "--binary",
             "--no-renames", "--no-prefix", "a", "b"], cwd=tmp, text=True,
            stdout=subprocess.PIPE).stdout
    return diff


# The lines that the pull requests adding a plug-in changed and that are now
# computed (plugin-table.py counts): their hunks are left out.
_COUNTS = {".github/tools/smoketest.sh": re.compile(r"^BUNDLES=\(.*\)$"),
           ".github/workflows/nightly.yml": re.compile(r"^\s*plugins: \d+$")}


def _without_counts(patch):
    """A patch without its hunks that only change the old plug-in counts."""
    files = []  # [header, hunks, hunks left out]
    for part in re.split(r"(?m)^(?=diff --git |@@ )", patch):
        if part.startswith("diff --git ") or not files:
            files.append([part, [], 0])
            continue
        m = re.match(r"diff --git a/(\S+) ", files[-1][0])
        path = m.group(1) if m else None
        if part.startswith("@@ ") and path in _COUNTS:
            changed = [l[1:] for l in part.split("\n")[1:]
                       if l[:1] in "+-" and l[1:].strip()]
            if changed and all(_COUNTS[path].match(l) for l in changed):
                files[-1][2] += 1
                continue
        files[-1][1].append(part)
    # a file whose hunks are all left out: drop its header too (a file
    # without hunks, binary or renamed, stays)
    return "".join(header + "".join(hunks) for header, hunks, dropped in files
                   if hunks or not dropped)


def rebase(base, branch, commit_args):
    """Replays base..branch, in the new layout, onto HEAD."""
    if _git("status", "--porcelain", "--untracked-files=no").strip():
        print("migrate-cases: the work tree or the index has changes: "
              "commit or stash them first")
        return 1
    merges = _git("rev-list", "--merges", "%s..%s" % (base, branch)).split()
    if merges:
        print("migrate-cases: %s..%s has merge commits (%s): rebase it "
              "first, in the old layout, so that it has none"
              % (base, branch, " ".join(m[:10] for m in merges)))
        return 1
    commits = _git("rev-list", "--reverse", "%s..%s" % (base, branch)).split()
    top = _git("rev-parse", "--show-toplevel").strip()
    for commit in commits:
        subject = _git("log", "-1", "--format=%s", commit).strip()
        print("migrate-cases: %s %s" % (commit[:10], subject))
        parent = commit + "^"
        other = _without_counts(_git(
            "diff", "--binary", "--full-index", parent, commit, "--", ".",
            *(":!" + p for p in _OLD_FILES)))
        moved = _converted_diff(parent, commit)
        failed = False
        for patch in (other, moved):
            if patch.strip() and subprocess.run(
                    ["git", "apply", "--3way", "--index"], input=patch,
                    text=True, cwd=top).returncode:
                failed = True
        if failed:
            print("migrate-cases: %s does not apply: fix the conflicts, "
                  "commit (git commit -C %s), then run: %s rebase %s %s"
                  % (commit[:10], commit, sys.argv[0], commit, branch))
            return 1
        if not _git("diff", "--cached", "--name-only").strip():
            print("migrate-cases: %s: no change left, skipped" % commit[:10])
            continue
        subprocess.run(["git", "commit", "-q", "-C", commit] + commit_args,
                       check=True, cwd=top)
    return 0


def main(argv):
    if len(argv) >= 1 and argv[0] == "split" and len(argv) <= 2:
        if not split_tree(argv[1] if len(argv) == 2 else "."):
            print("migrate-cases: nothing to convert")
        return 0
    if len(argv) >= 2 and argv[0] == "rebase":
        args = argv[1:]
        commit_args = []
        if "--" in args:
            commit_args = args[args.index("--") + 1:]
            args = args[:args.index("--")]
        if len(args) == 2:
            return rebase(args[0], args[1], commit_args)
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
