#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Sirac Ozmen
"""Refuses a kernel's loop that a driver's compiler may write out into a
kernel it cannot compile.

A compiler may write a loop whose count it knows out, once a turn, with
all the loop calls, and those loops within it too: AMD's Direct3D 12
driver ran out of 8 GB on a kernel with four births in a loop of four.
This reads every WGSL file of rhi/kernels, takes each loop bounded by a
number or a constant of up to WRITTEN_OUT turns, and counts the statements
it comes to written out: its body's, those of every function it calls and
of the known loops in them, once a turn each. More than MOST is refused.

Such a loop takes its count from turns() (sim.wgsl), which no compiler
knows, or says on the line before it why it may stay:

    // written out: <why>

Usage: check_kernel_loops.py [--list] [--self-test]
"""

import re
import sys
from pathlib import Path

KERNELS = Path(__file__).resolve().parent.parent / "rhi" / "kernels"
WRITTEN_OUT = 16
MOST = 16000
HIDDEN = "turns("
REASON = re.compile(r"// written out: \S")


def closing(text, start, pair):
    """Where the bracket opened at start closes."""
    depth = 0
    for at in range(start, len(text)):
        depth += (text[at] == pair[0]) - (text[at] == pair[1])
        if depth == 0:
            return at
    sys.exit("a bracket never closed")


class Kernels:
    """The functions and loops of some WGSL files, by name."""

    def __init__(self, files):
        self.lines = {name: text.split("\n") for name, text in files.items()}
        # Comments blanked, so that places stay.
        self.files = {name: re.sub(r"//[^\n]*", lambda m: " " * len(m.group(0)), text)
                      for name, text in files.items()}
        self.constants = {}
        self.functions = {}
        for name, text in self.files.items():
            for word, value in re.findall(r"const (\w+)(?:: \w+)? = (\d+)u?;", text):
                self.constants.setdefault(word, int(value))
            for found in re.finditer(r"\bfn (\w+)\(", text):
                start = text.index("{", found.end())
                self.functions.setdefault(found.group(1), []).append(
                    (name, start, closing(text, start, "{}")))
        self.weights = {}
        self.loops = set()
        for name in self.functions:
            self.weight(name)

    def weight(self, name):
        """A function's statements with all it calls: the largest of those
        of one name, which kernels apart may have."""
        if name not in self.weights:
            self.weights[name] = 0
            self.weights[name] = max(self.block(name, *place) for place in self.functions[name])
        return self.weights[name]

    def called(self, text, within):
        return sum(self.weight(word) for word in re.findall(r"\b(\w+)\(", text)
                   if word in self.functions and word != within)

    def turns(self, condition):
        """The most turns a loop's condition allows by a known number, or
        None."""
        if HIDDEN in condition:
            return None
        known = []
        for word in re.findall(r"<=?\s*(\w+)", condition):
            if re.fullmatch(r"\d+u?", word):
                known.append(int(word.rstrip("u")))
            elif word in self.constants:
                known.append(self.constants[word])
        return min(known, default=None)

    def block(self, within, file, start, end):
        """A block's statements, each known loop's once a turn."""
        text = self.files[file]
        rest, at, total = [], start + 1, 0
        for found in re.finditer(r"\b(for|while) \(", text):
            if found.start() < at or found.start() > end:
                continue
            close = closing(text, found.end() - 1, "()")
            opened = text.index("{", close)
            closed = closing(text, opened, "{}")
            head = text[found.end():close]
            condition = head.split(";")[1] if found.group(1) == "for" else head
            body = self.block(within, file, opened, closed) + self.called(condition, within)
            count = self.turns(condition)
            if count is not None and 1 < count <= WRITTEN_OUT:
                line = text.count("\n", 0, found.start())
                body *= count
                self.loops.add((body, file, line + 1, within))
            total += body
            rest.append(text[at:found.start()])
            at = closed + 1
        rest = "".join(rest) + text[at:end]
        return total + rest.count(";") + self.called(rest, within)

    def refused(self):
        """The loops past MOST that give no reason."""
        return [(weight, file, line, within)
                for weight, file, line, within in sorted(self.loops, reverse=True)
                if weight > MOST and not REASON.search(self.lines[file][line - 2])]


def self_test():
    """The check finds a loop of much, through calls, and lets the others
    be."""
    many = "x = 1u;" * 3000
    much = f"fn much() {{ {many} }}\nfn more() {{ for (var c = 0u; c < TWO; c++) {{ much(); }} }}\n"
    cases = (("c < 4u", "", 1), ("c < turns(4u)", "", 0), ("c < count", "", 0),
             ("c < 4u && open", "", 1), ("c < 64u", "", 0), ("c < 2u", "", 0),
             ("c < 4u", "// written out: a test\n", 0))
    for condition, before, wanted in cases:
        text = (f"const TWO: u32 = 2u;\n{much}fn all() {{\n{before}"
                f"for (var c = 0u; {condition}; c++) {{ more(); }}\n}}\n")
        found = Kernels({"a.wgsl": text}).refused()
        if len(found) != wanted:
            sys.exit(f"self-test: {condition!r} gave {found}")
    print("kernel loops: the self-test passes")


def main():
    if "--self-test" in sys.argv[1:]:
        self_test()
        return
    kernels = Kernels({path.relative_to(KERNELS).as_posix(): path.read_text(encoding="utf-8")
                       for path in sorted(KERNELS.rglob("*.wgsl"))})
    if "--list" in sys.argv[1:]:
        for weight, file, line, within in sorted(kernels.loops, reverse=True)[:30]:
            print(f"{weight:8} {file}:{line} {within}")
    refused = kernels.refused()
    for weight, file, line, within in refused:
        print(f"rhi/kernels/{file}:{line}: a loop of a known count in {within} comes to {weight} "
              f"statements written out (at most {MOST}): give it turns(count), or say why it may "
              "stay (// written out: <why>)")
    if refused:
        sys.exit(1)
    print(f"kernel loops: {len(kernels.loops)} of known counts, none past {MOST} statements "
          "without a reason")


if __name__ == "__main__":
    main()
