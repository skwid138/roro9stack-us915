#!/usr/bin/env python3
"""Every setting idf/sdkconfig.defaults asks for holds in the resolved sdkconfig, or the build stops.

Kconfig drops a setting whose dependencies aren't met, or that doesn't exist (any more), without a word:
a setting asked for and silently not applied would build a firmware other than the one described. Run by
idf/CMakeLists.txt each time the configuration is resolved.

A setting asked =n holds when it is "not set", or absent: Kconfig leaves out an option whose dependencies
are unmet, and such an option is off.
Usage: check_sdkconfig.py <sdkconfig.defaults> <sdkconfig>
"""
import re
import sys


def settings(path):
    out = {}
    for line in open(path):
        line = line.strip()
        m = re.fullmatch(r"(CONFIG_\w+)=(.*)", line)
        if m:
            out[m.group(1)] = m.group(2)
            continue
        m = re.fullmatch(r"# (CONFIG_\w+) is not set", line)
        if m:
            out[m.group(1)] = "n"
    return out


def main(defaults_path, sdkconfig_path):
    asked = settings(defaults_path)
    resolved = settings(sdkconfig_path)
    wrong = []
    for name, value in asked.items():
        got = resolved.get(name)
        if value == "n" and got in (None, "n"):
            continue
        if got != value:
            wrong.append(f"  {name}: asked {value}, resolved {got if got is not None else '(missing)'}")
    if wrong:
        print(f"{defaults_path}: settings that don't hold:", *wrong, sep="\n", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:3]))
