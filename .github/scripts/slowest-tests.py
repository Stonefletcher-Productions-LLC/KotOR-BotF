#!/usr/bin/env python3
"""Print the slowest tests from GoogleTest XML reports.

ctest hides the output of passing tests, so the CI log does not otherwise say
where the test time goes. Run the tests with GTEST_OUTPUT=xml:test-times/ and
pass the build directory here: every test-times/*.xml below it is reported.
Never fails the build: a missing or broken report only prints a note.
"""

import glob
import os
import sys
import xml.etree.ElementTree as ET

TOP = 25


def report(path):
    try:
        root = ET.parse(path).getroot()
    except (ET.ParseError, OSError) as error:
        print(f"{os.path.basename(path)}: unreadable ({error})")
        return
    tests = []
    for suite in root.iter("testsuite"):
        for case in suite.iter("testcase"):
            name = f"{suite.get('name')}.{case.get('name')}"
            tests.append((float(case.get("time") or 0), name))
    tests.sort(reverse=True)
    body = sum(time for time, _ in tests)
    wall = float(root.get("time") or 0)
    print(f"{os.path.basename(path)}: {len(tests)} tests, {wall:.1f} s in total, "
          f"{body:.1f} s inside test bodies")
    shown = tests[:TOP]
    share = 100 * sum(time for time, _ in shown) / body if body else 0
    print(f"Slowest {len(shown)} tests ({share:.0f}% of the time inside test bodies):")
    for time, name in shown:
        print(f"  {time:8.3f} s  {name}")


def main():
    if len(sys.argv) != 2:
        print("usage: slowest-tests.py <build directory>")
        return
    paths = sorted(glob.glob(os.path.join(sys.argv[1], "**", "test-times", "*.xml"), recursive=True))
    if not paths:
        print(f"No GoogleTest XML reports under {sys.argv[1]}")
    for path in paths:
        report(path)


if __name__ == "__main__":
    main()
