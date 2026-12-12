#!/usr/bin/env python3
"""Targeted mutation checks for the roro9stack US915 proof of concept.

Each mutant breaks one guarded condition of the Region logic (the transmit gate, the Region confirmation kept
safe for older firmware, the band check, the presets) in a roro9stack checkout that carries the PoC patches. The
host test suites that cover it are then run, and the mutant must make them fail. The tree is restored with
`git checkout -- .` after each mutant, so the checkout must be clean and disposable: the script refuses otherwise.

Usage: python3 -I mutate_region.py --tree DIR [--pio PATH]

  --tree DIR   a clean git checkout of roro9stack with the PoC patches (and, on macOS, the host-test patch)
  --pio PATH   the PlatformIO executable (default: pio on PATH)

Output: JSON on stdout ({"version": 1, ...}); progress on stderr.
Exit codes: 0 every mutant killed; 1 a mutant survived or did not apply; 2 usage (bad or dirty tree);
3 missing dependency (git or pio).
"""
import argparse
import json
import os
import shutil
import subprocess
import sys

SUITES = ["test_region_plan", "test_settings", "test_setup_wizard", "test_settings_menu", "test_radio_plan"]

# (id, description, file, original text, mutated text): the original must occur exactly once.
MUTANTS = [
    ("M1", "canTransmit ignores regionActive", "lib/services/src/settings.cpp",
     "bool Settings::canTransmit() const { return regionConfirmed() && regionActive(); }",
     "bool Settings::canTransmit() const { return regionConfirmed(); }"),
    ("M2", "canTransmit ignores the confirmation", "lib/services/src/settings.cpp",
     "bool Settings::canTransmit() const { return regionConfirmed() && regionActive(); }",
     "bool Settings::canTransmit() const { return regionActive(); }"),
    ("M3", "any Region string accepted", "lib/services/src/settings.cpp",
     "if (s == Setting::Region) return lora::findRegion(value) != nullptr;",
     "if (s == Setting::Region) return true;"),
    ("M4", "regionActive compares with the default Region", "lib/services/src/settings.cpp",
     "== lora::activeRegion().id; }", "== lora::defaultRegion().id; }"),
    ("M5", "inBand ignores half the bandwidth (low edge)", "lib/lora/src/region_plan.cpp",
     "s.frequencyHz >= region.bandLowHz + half", "s.frequencyHz >= region.bandLowHz"),
    ("M6", "inBand ignores half the bandwidth (high edge)", "lib/lora/src/region_plan.cpp",
     "s.frequencyHz + half <= region.bandHighHz", "s.frequencyHz <= region.bandHighHz"),
    ("M7", "inBand off by one at the high edge", "lib/lora/src/region_plan.cpp",
     "s.frequencyHz + half <= region.bandHighHz", "s.frequencyHz + half <= region.bandHighHz + 1"),
    ("M8", "an unknown Region resets to the default", "lib/lora/src/region_plan.cpp",
     "    if (!r) return false;\n    active.store(", "    if (!r) r = &kRegions[0];\n    active.store("),
    ("M9", "meshSettings ignores the active Region", "lib/lora/src/radio_plan.cpp",
     "RadioSettings meshSettings() { return activeRegion().mesh; }",
     "RadioSettings meshSettings() { return defaultRegion().mesh; }"),
    ("M10", "the Scanner's MeshCore preset stays EU868's", "lib/lora/src/scan_presets.cpp",
     "const RadioSettings& m = activeRegion().mesh;", "const RadioSettings& m = defaultRegion().mesh;"),
    ("M11", "US915 preset at SF8", "lib/meshcore/src/meshcore_packet.h",
     "constexpr uint8_t kUsaSf = 7, kUsaCr = 5;", "constexpr uint8_t kUsaSf = 8, kUsaCr = 5;"),
    ("M12", "US915 preset at 915.0 MHz", "lib/meshcore/src/meshcore_packet.h",
     "constexpr uint32_t kUsaHz = 910525000;", "constexpr uint32_t kUsaHz = 915000000;"),
    ("M13", "EU868 band widened to 863-870 MHz", "lib/lora/src/region_plan.cpp",
     '{"EU868", 869400000, 869650000,', '{"EU868", 863000000, 870000000,'),
    ("M14", "US915 band widened to 900-930 MHz", "lib/lora/src/region_plan.cpp",
     '{"US915", 902000000, 928000000,', '{"US915", 900000000, 930000000,'),
    ("M15", "US915 offered first (the default changes)", "lib/services/src/choices.h",
     '    {"EU868 (Europe, 869.5 MHz)", "EU868"},\n    {"US915 (USA, 910.5 MHz)", "US915"},\n',
     '    {"US915 (USA, 910.5 MHz)", "US915"},\n    {"EU868 (Europe, 869.5 MHz)", "EU868"},\n'),
    ("M16", "the Settings menu always says to confirm", "lib/apps_model/src/settings_menu.cpp",
     "return settings_.regionConfirmed() && !settings_.regionActive()", "return false"),
    ("M17", "Settings' default Region is US915", "lib/services/src/settings.cpp",
     '{Setting::Region, "region", Kind::String, 0, "EU868", 1, 8},',
     '{Setting::Region, "region", Kind::String, 0, "US915", 1, 8},'),
    ("F1", "confirmRegion sets region_ok for every Region", "lib/services/src/settings.cpp",
     "    if (r->legacy) setBool(Setting::RegionConfirmed, true);\n", "    setBool(Setting::RegionConfirmed, true);\n"),
    ("F2", "confirmRegion leaves region_ok as it was until the end", "lib/services/src/settings.cpp",
     "    if (!r) return false;\n    setBool(Setting::RegionConfirmed, false);\n", "    if (!r) return false;\n"),
    ("F3", "confirmRegion sets region_ok before the Region", "lib/services/src/settings.cpp",
     "    setString(Setting::Region, r->id);\n    if (r->legacy) setBool(Setting::RegionConfirmed, true);\n",
     "    if (r->legacy) setBool(Setting::RegionConfirmed, true);\n    setString(Setting::Region, r->id);\n"),
    ("F4", "regionConfirmed takes region_ok for every Region", "lib/services/src/settings.cpp",
     "return r->legacy ? getBool(Setting::RegionConfirmed) : getString(Setting::RegionConfirmedId) == r->id;",
     "return getBool(Setting::RegionConfirmed) || getString(Setting::RegionConfirmedId) == r->id;"),
    ("F5", "regionConfirmed takes any recorded confirmation", "lib/services/src/settings.cpp",
     "return r->legacy ? getBool(Setting::RegionConfirmed) : getString(Setting::RegionConfirmedId) == r->id;",
     "return r->legacy ? getBool(Setting::RegionConfirmed) : !getString(Setting::RegionConfirmedId).empty();"),
    ("F6", "US915 marked legacy", "lib/lora/src/region_plan.cpp",
     "meshcore::kSyncWord, meshcore::kPreambleLength},\n     false},",
     "meshcore::kSyncWord, meshcore::kPreambleLength},\n     true},"),
    ("F7", "region_conf accepts any string", "lib/services/src/settings.cpp",
     "if (s == Setting::RegionConfirmedId) return value.empty() || lora::findRegion(value) != nullptr;",
     "if (s == Setting::RegionConfirmedId) return true;"),
    ("F8", "confirming EU868 leaves a stale region_conf", "lib/services/src/settings.cpp",
     'setString(Setting::RegionConfirmedId, r->legacy ? "" : r->id);',
     'if (!r->legacy) setString(Setting::RegionConfirmedId, r->id);'),
]


def log(msg):
    print(msg, file=sys.stderr, flush=True)


def git(tree, *args):
    return subprocess.run(["git", "-C", tree, *args], capture_output=True, text=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--tree", required=True)
    parser.add_argument("--pio", default="pio")
    if any(a in ("-h", "--help") for a in sys.argv[1:]):
        print(__doc__)
        return 0
    try:
        args = parser.parse_args()
    except SystemExit:
        return 2
    if not shutil.which("git"):
        log("error: git not found")
        return 3
    pio = shutil.which(args.pio) or (args.pio if os.access(args.pio, os.X_OK) else None)
    if not pio:
        log(f"error: PlatformIO not found: {args.pio}")
        return 3
    tree = os.path.abspath(args.tree)
    status = git(tree, "status", "--porcelain")
    if status.returncode != 0:
        log(f"usage: not a git checkout: {tree}")
        return 2
    if status.stdout.strip():
        log("usage: the tree has uncommitted changes; this script restores it with `git checkout -- .`")
        return 2

    results = []
    for mid, desc, path, old, new in MUTANTS:
        full = os.path.join(tree, path)
        text = open(full).read()
        if text.count(old) != 1:
            results.append({"id": mid, "mutant": desc, "file": path, "status": "not-applied",
                            "reason": f"original found {text.count(old)} times"})
            log(f"{mid} not applied: {desc}")
            continue
        open(full, "w").write(text.replace(old, new))
        cmd = [pio, "test", "-e", "native"]
        for s in SUITES:
            cmd += ["-f", s]
        run = subprocess.run(cmd, cwd=tree, capture_output=True, text=True)
        out = run.stdout + run.stderr
        failing = sorted({line.split()[1] for line in out.splitlines()
                          if line.startswith("native ") and ("FAILED" in line or "ERRORED" in line)})
        cases = sorted({line.split(": ")[1].split("\t")[0] for line in out.splitlines()
                        if line.endswith("[FAILED]") and ": " in line})
        status = "killed" if run.returncode != 0 else "survived"
        results.append({"id": mid, "mutant": desc, "file": path, "status": status, "failing_suites": failing,
                        "failing_cases": cases})
        log(f"{mid} {status}: {desc} {failing}")
        git(tree, "checkout", "--", ".")

    clean = git(tree, "status", "--porcelain").stdout.strip() == ""
    head = git(tree, "rev-parse", "HEAD").stdout.strip()
    print(json.dumps({"version": 1, "tree_head": head, "suites": SUITES, "tree_clean_after": clean,
                      "killed": sum(r["status"] == "killed" for r in results), "total": len(results),
                      "results": results}, indent=1))
    return 0 if all(r["status"] == "killed" for r in results) and clean else 1


if __name__ == "__main__":
    sys.exit(main())
