#!/usr/bin/env python3
"""Compiler launcher: `python sccache_wrap.py <sccache> <compiler> <args...>`.

sccache keeps the original compile's /showIncludes output and replays it on a cache hit. Because the cache is shared
by all worktrees, ninja's dependency log (.ninja_deps) would then record headers of ANOTHER worktree, and editing a
header here would not rebuild those objects. This wrapper rewrites the "Note: including file:" lines so any path under
a sibling worktree (E:/kotor-coop/wt/<name>) or engine checkout (E:/kotor-coop/engines/<name>) points at this
worktree instead. The cached object is correct either way; only the dependency tracking needed fixing.
"""
import os
import re
import subprocess
import sys

repo = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
parent = os.path.dirname(repo)                                  # ...\wt
roots = [parent, os.path.join(os.path.dirname(parent), "engines")]
alt = "|".join(re.escape(r) for r in roots)
# "Note: including file:   <ws>E:\kotor-coop\wt\<name>\rest"
pat = re.compile(rb"^(Note: including file:\s*)(?:" + alt.encode("latin-1") + rb")\x5c[^\x5c\r\n]+(?=\x5c)", re.I)


def fix(line):
    if line.startswith(b"Note: including file:"):
        line = line.replace(b"/", b"\x5c")  # a /FI force-include is printed with forward slashes
    m = pat.match(line)
    if not m:
        return line
    # keep this tree's own paths untouched
    if line[m.end(1):].lower().startswith(repo.lower().encode("latin-1") + b"\\"):
        return line
    return m.group(1) + repo.encode("latin-1") + line[m.end():]


p = subprocess.run(sys.argv[1:], stdout=subprocess.PIPE)
out = p.stdout
if b"Note: including file:" in out:
    out = b"".join(fix(l) for l in out.splitlines(True))
sys.stdout.buffer.write(out)
sys.stdout.buffer.flush()
sys.exit(p.returncode)
