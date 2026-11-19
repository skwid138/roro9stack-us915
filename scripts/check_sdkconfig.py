# The framework is what platformio.ini says (ADR 0006, ADR 0012): every setting custom_sdkconfig asks for
# must be in the sdkconfig the framework's libraries were built from, with that value. Kconfig drops a
# setting whose dependencies aren't met, or that can't be set at all, without a word. A setting that
# differs fails the build, unless KNOWN gives the value the framework resolves instead and why.
#
# The sdkconfig read is the framework-arduinoespressif32-libs package's own copy: pioarduino's rebuild
# ("hybrid compile") writes it there once the libraries are built, it describes the libraries this build
# links (also when another checkout sharing the package rebuilt them), and it is there in every checkout,
# CI's included, unlike the project's sdkconfig.<env>, which only a rebuild in that checkout writes and a
# reinstall deletes. A fresh package has none: the build fails, its libraries are Arduino's own.
#
# Kconfig leaves out a setting whose dependencies are unmet: no line, not even "is not set". Asked =n, the
# setting is in effect off, but it fails here as missing like any other: such a setting needs a KNOWN entry
# (value "(missing)"), or to leave custom_sdkconfig.
#
# Run when the script is loaded, in the Arduino pass: the rebuild's own pass ("Build") links ESP-IDF's
# dummy app before the package's sdkconfig is written, and starts the Arduino pass once it is.
import os
import sys

Import("env")  # noqa: F821  (provided by PlatformIO)

# Settings asked for that Kconfig is known to resolve otherwise: the value it resolves, and why (ESP-IDF
# 5.5.5's Kconfig files). A KNOWN setting that resolves to anything else fails, the value asked included:
# the entry is then out of date.
KNOWN = {
    "CONFIG_ESP_TIMER_IN_IRAM": (
        "y", "settable only with CONFIG_SPI_FLASH_AUTO_SUSPEND, which is off (esp_timer/Kconfig, ADR 0012)"),
    "CONFIG_LIBC_MISC_IN_IRAM": (
        "y", "settable only with CONFIG_SPI_FLASH_AUTO_SUSPEND, which is off (newlib/Kconfig)"),
}
MISSING = "(missing)"


def setting(line):
    """(key, value) of an sdkconfig line, "# CONFIG_X is not set" as n, double quotes dropped; else None."""
    line = line.strip()
    if line.startswith("# CONFIG_") and line.endswith(" is not set"):
        key = line[2:-len(" is not set")]
        if " " not in key:
            return key, "n"
    elif line.startswith("CONFIG_") and "=" in line:
        key, value = line.split("=", 1)
        if " " not in key.strip():
            return key.strip(), value.strip().strip('"')
    return None


def asked_settings(option):
    """{key: value} custom_sdkconfig asks for, the last one winning as in pioarduino (espidf.py).

    PlatformIO's parser has already dropped the comments. pioarduino drops single quotes, which keep a
    "# CONFIG_X is not set" from being read as a comment; written without them, the line is a comment to
    PlatformIO, so neither the build nor this check sees it: quote it. Any other line (a file:// or URL
    include, a typo) would be applied unchecked: the build fails on it."""
    asked = {}
    unknown = []
    for line in option.splitlines():
        line = line.replace("'", "").strip()
        if not line:
            continue
        found = setting(line)
        if found is None:
            unknown.append(line)
        else:
            asked[found[0]] = found[1]
    return asked, unknown


def check(env):
    libs = env.PioPlatform().get_package_dir("framework-arduinoespressif32-libs")
    path = os.path.join(libs, "sdkconfig")
    if not os.path.isfile(path):
        print("check_sdkconfig: %s is missing: the framework's libraries weren't rebuilt from custom_sdkconfig"
              % path)
        return False
    asked, unknown = asked_settings(env.GetProjectOption("custom_sdkconfig", ""))
    for line in unknown:
        print("check_sdkconfig: custom_sdkconfig line not checked: %s" % line)
    with open(path) as f:
        resolved = dict(s for s in map(setting, f) if s)

    wrong = []
    overridden = 0
    for key in sorted(asked):
        got = resolved.get(key, MISSING)
        if key in KNOWN:
            expected, why = KNOWN[key]
            if got == expected and got != asked[key]:
                overridden += 1
                print("check_sdkconfig: %s=%s asked, %s resolved: %s" % (key, asked[key], got, why))
                continue
            print("check_sdkconfig: %s=%s asked, %s resolved: KNOWN says %s, out of date"
                  % (key, asked[key], got, expected))
            wrong.append(key)
        elif got != asked[key]:
            print("check_sdkconfig: %s=%s asked, %s resolved: NOT EXPECTED" % (key, asked[key], got))
            wrong.append(key)
    for key in sorted(set(KNOWN) - set(asked)):  # no longer asked for: the entry is out of date
        print("check_sdkconfig: %s is in KNOWN but custom_sdkconfig no longer asks for it" % key)
        wrong.append(key)
    if unknown or wrong:
        print("check_sdkconfig: %d of custom_sdkconfig's settings aren't as %s says, %d line(s) not understood: %s"
              % (len(wrong), path, len(unknown), " ".join(wrong)))
        return False
    print("check_sdkconfig: %d settings as custom_sdkconfig asks, %d the framework overrides as KNOWN says (%s)"
          % (len(asked) - overridden, overridden, path))
    return True


# An IDE's metadata dump (pio project metadata) reports, without failing: no firmware is being made.
if env.subst("$ARDUINO_LIB_COMPILE_FLAG") != "Build" and not check(env) and not env.IsIntegrationDump():  # noqa: F821
    sys.exit(1)
